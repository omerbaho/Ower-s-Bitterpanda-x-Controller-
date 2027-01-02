/* How full the headphones' battery is.
 *
 * Sound over A2DP does not tell. Headsets say it to telephones, over the Hands-Free
 * Profile: so once the sound plays we are one for them, with no calls, ever. Their
 * service record names a serial port (RFCOMM, of which this is the little that one
 * talk needs); there they send AT commands, and with one of these the level:
 *   AT+BIEV=2,n             the standard's own (HFP 1.7), per cent
 *   AT+IPHONEACCEV=..1,n    Apple's, 0 to 9
 *   AT+XEVENT=BATTERY,n,m   Plantronics', n of m-1
 * Without any of this the headphones play as before. What they send can be read by the
 * system's driver instead, so it is tried a few times. */
#include "host_int.h"
#include "log.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define PSM_RFCOMM  0x0003
#define T_BEGIN     1800        /* after the sound began */
#define T_STEP      3500        /* without an answer: once more */
#define T_AGAIN     900         /* a question whose answer was lost is asked again */
#define T_NUDGE     700         /* it waits for an answer to what we did not get to read */
#define NUDGES      6
#define T_TOLD      3000        /* it talked, but no level came */
#define T_LISTENS    9000        /* so long everything is read, also what is the PS5's: not longer */
#define TRIES       3
#define FRAME       120         /* text in one frame */

enum { B_WAIT, B_FIND, B_MUX, B_PARAM, B_PORT, B_TALK, B_KNOWN, B_NONE };

#define SABM 0x3F
#define UA   0x73
#define DM   0x1F
#define DISC 0x53
#define UIH  0xEF
#define UIH_CREDIT 0xFF

static unsigned char fcs(const unsigned char *p, int n)
{
    unsigned char c = 0xFF;

    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (unsigned char)(c & 1 ? c >> 1 ^ 0xE0 : c >> 1);
    }
    return (unsigned char)(0xFF - c);
}

static void step_to(hfp_link *b, int step)
{
    b->step = step;
    b->t_step = b->t_again = now_ms();
}

/* Kept until the chip takes it: nothing here is sent again. */
static void put_out(hfp_link *b, const unsigned char *d, int n)
{
    if (b->n_out + 1 + n > (int)sizeof b->out || n > 255) return;
    b->out[b->n_out++] = (unsigned char)n;
    memcpy(b->out + b->n_out, d, (size_t)n);
    b->n_out += n;
}

static void flush(host_t *h, link_t *l)
{
    hfp_link *b = &l->hfp;

    while (b->n_out && b->port.st == CH_OPEN) {
        int n = b->out[0];
        if (h->br.credits < 1 || !l2_send(h, l, b->port.dcid, b->out + 1, n)) return;
        memmove(b->out, b->out + 1 + n, (size_t)(b->n_out -= 1 + n));
    }
}

/* One frame. credit >= 0: that many more may be sent to us. */
static void frame(hfp_link *b, int dlci, int ctrl, const void *d, int n, int credit)
{
    unsigned char p[160];
    int k = 0;

    if (n > FRAME) return;
    p[k++] = (unsigned char)(dlci << 2 | (ctrl == UA || ctrl == DM ? 0 : 2) | 1);
    p[k++] = (unsigned char)ctrl;
    p[k++] = (unsigned char)(n << 1 | 1);
    if (credit >= 0) p[k++] = (unsigned char)credit;
    if (n) memcpy(p + k, d, (size_t)n);
    k += n;
    p[k] = fcs(p, (ctrl | 0x10) == 0xFF ? 2 : 3);
    put_out(b, p, k + 1);
}

/* Text waits for the other side's leave to send. */
static void talk(hfp_link *b)
{
    while (b->n_text && b->may > 0) {
        int most = b->mtu < FRAME ? b->mtu : FRAME, n = b->n_text < most ? b->n_text : most;
        if (b->n_out + n + 8 > (int)sizeof b->out) return;
        frame(b, b->dlci, UIH, b->text, n, -1);
        b->may--;
        memmove(b->text, b->text + n, (size_t)(b->n_text -= n));
    }
}

static void say(hfp_link *b, const char *s)
{
    size_t n = strlen(s);

    if (b->n_text + (int)n + 4 > (int)sizeof b->text) return;
    memcpy(b->text + b->n_text, "\r\n", 2);
    memcpy(b->text + b->n_text + 2, s, n);
    memcpy(b->text + b->n_text + 2 + n, "\r\n", 2);
    b->n_text += (int)n + 4;
}

static void level(link_t *l, int pct)
{
    hfp_link *b = &l->hfp;

    if (pct < 0 || pct > 100) return;
    if (b->battery != pct) log_line("%s: battery %d%%", pad_label(l), pct);
    b->battery = pct;
    if (b->step == B_TALK) step_to(b, B_KNOWN);
}

static int starts(const char *s, const char *with) { return strncmp(s, with, strlen(with)) == 0; }

/* A number, *s goes to what follows it. */
static int number(const char **s)
{
    int n = 0, any = 0;

    while (**s == ' ') ++*s;
    for (; **s >= '0' && **s <= '9'; ++*s, any = 1) n = n < 100000 ? n * 10 + (**s - '0') : n;
    return any ? n : -1;
}

/* One command of the headset's. */
static void command(link_t *l, const char *s)
{
    static const char *const fine[] = { "AT+CMER=", "AT+BIND=", "AT+BIA=", "AT+CLIP=", "AT+CCWA=", "AT+CMEE=", "AT+NREC=",
        "AT+VGS=", "AT+VGM=", "AT+CSRF=", "AT+BAC=", "AT+COPS=", "AT+CNUM", "AT+CLCC", "AT+CSCS=", "AT+CGMI", "AT+CGMM" };
    hfp_link *b = &l->hfp;
    const char *v;

    b->t_step = now_ms();
    b->last = starts(s, "AT+BIND=") ? s[8] == '?' ? 2 : 1 : starts(s, "AT+BIND?") ? 3 : b->last;
    if (b->n_said++ < 24) log_line("%s: asks %.40s", pad_label(l), s);
    if (starts(s, "AT+BRSF=")) {
        say(b, "+BRSF: 1024");                          /* we take such levels, no more */
    } else if (starts(s, "AT+CIND=?")) {
        say(b, "+CIND: (\"service\",(0,1)),(\"call\",(0,1)),(\"callsetup\",(0-3)),(\"callheld\",(0-2)),(\"signal\",(0-5)),(\"roam\",(0,1)),(\"battchg\",(0-5))");
    } else if (starts(s, "AT+CIND?")) {
        say(b, "+CIND: 0,0,0,0,0,0,5");
    } else if (starts(s, "AT+CHLD=?")) {
        say(b, "+CHLD: 0");
    } else if (starts(s, "AT+BIND=?")) {
        say(b, "+BIND: (2)");
    } else if (starts(s, "AT+BIND?")) {
        say(b, "+BIND: 2,1");
    } else if (starts(s, "AT+COPS?")) {
        say(b, "+COPS: 0");
    } else if (starts(s, "AT+XAPL=")) {
        say(b, "+XAPL=iPhone,2");                       /* 2: takes levels */
    } else if (starts(s, "AT+BIEV=")) {
        v = s + 8;
        if (number(&v) == 2 && *v++ == ',') level(l, number(&v));
    } else if (starts(s, "AT+IPHONEACCEV=")) {
        int n;
        v = s + 15;
        for (n = number(&v); n > 0 && *v == ','; n--) {
            int key, val;
            v++;
            key = number(&v);
            if (*v++ != ',') break;
            val = number(&v);
            if (key == 1 && val >= 0 && val <= 9) level(l, (val + 1) * 10);
        }
    } else if (starts(s, "AT+XEVENT=BATTERY,")) {
        int n, of = 0;
        v = s + 18;
        n = number(&v);
        if (*v++ == ',') of = number(&v);
        if (of > 1 && of < 1000 && n >= 0 && n < of) level(l, n * 100 / (of - 1));
    } else if (!starts(s, "AT+XEVENT=")) {
        size_t i = 0, n = sizeof fine / sizeof fine[0];
        while (i < n && !starts(s, fine[i])) i++;
        if (i == n && strcmp(s, "AT") != 0) { say(b, "ERROR"); return; }
    }
    say(b, "OK");
}

static void on_text(link_t *l, const unsigned char *d, int n)
{
    hfp_link *b = &l->hfp;

    for (; n > 0; n--, d++) {
        if (*d == '\r' || *d == '\n') {
            b->line[b->n_line] = 0;
            if (b->n_line) command(l, b->line);
            b->n_line = 0;
        } else if (b->n_line < (int)sizeof b->line - 1 && *d >= 32 && *d < 127) {
            b->line[b->n_line++] = (char)*d;
        }
    }
}

/* The port's own commands, on channel 0. */
static void on_control(hfp_link *b, const unsigned char *d, int n)
{
    unsigned char r[24];
    int type, len;

    if (n < 2 || !(d[1] & 1) || (len = d[1] >> 1) > n - 2) return;
    type = d[0] & ~2;
    if (type == 0x81 && !(d[0] & 2) && len >= 8) {      /* what the port's numbers are, agreed */
        if (b->step != B_PARAM || (d[2] & 0x3F) != b->dlci) return;
        b->flow = (d[3] & 0xF0) == 0xE0;
        b->mtu = (int)le16(d + 6);
        if (b->mtu < 16) b->mtu = 16;
        b->may = b->flow ? d[9] & 7 : 1000;
        frame(b, b->dlci, SABM, NULL, 0, -1);
        step_to(b, B_PORT);
    } else if ((d[0] & 2) && len <= 18) {               /* a question: agreed to as it is */
        memcpy(r, d, (size_t)(2 + len));
        r[0] = (unsigned char)type;
        frame(b, 0, UIH, r, 2 + len, -1);
    }
}

static void parameters(hfp_link *b)
{
    unsigned char p[10] = { 0x83, 8 << 1 | 1, (unsigned char)b->dlci, 0xF0, 7, 0, FRAME, 0, 0, 7 };

    frame(b, 0, UIH, p, 10, -1);
}

static void on_port(link_t *l, const unsigned char *d, int n)
{
    hfp_link *b = &l->hfp;
    int dlci, ctrl, len, at = 3;

    if (n < 4) return;
    dlci = d[0] >> 2;
    ctrl = d[1];
    len = d[2] >> 1;
    if (!(d[2] & 1)) { len |= d[3] << 7; at = 4; }
    if (ctrl == UA) {
        if (b->step == B_MUX && dlci == 0) {
            parameters(b);
            step_to(b, B_PARAM);
        } else if (b->step == B_PORT && dlci == b->dlci) {
            unsigned char p[4] = { 0xE3, 2 << 1 | 1, (unsigned char)(b->dlci << 2 | 3), 0x8D };     /* ready */
            frame(b, 0, UIH, p, 4, -1);
            b->given = 7;
            step_to(b, B_TALK);
        }
        return;
    }
    if (ctrl == DM) { b->t_step = 0; return; }          /* refused: the next try */
    if (ctrl == DISC) {
        frame(b, dlci, UA, NULL, 0, -1);
        if (b->step < B_KNOWN) b->t_step = 0;
        return;
    }
    if ((ctrl | 0x10) != 0xFF) return;
    if (ctrl == UIH_CREDIT && dlci == b->dlci && dlci) {
        if (at >= n) return;
        if (b->may < 1000) b->may += d[at];
        at++;
    }
    if (at + len + 1 > n) return;
    if (!dlci) { on_control(b, d + at, len); return; }
    if (dlci != b->dlci || b->step < B_PORT) return;
    if (len) {
        on_text(l, d + at, len);
        if (b->flow && --b->given <= 3) {
            frame(b, b->dlci, UIH_CREDIT, NULL, 0, 7 - b->given);
            b->given = 7;
        }
    }
}

/* Where its hands-free service listens: RFCOMM's number, then the channel's. */
static void on_record(hfp_link *b, const unsigned char *d, int n)
{
    if (b->step != B_FIND || b->dlci || n < 7 || d[0] != 0x07 || d[2] != 0x5A) return;
    for (int i = 7; i + 5 <= n && !b->dlci; i++)
        if (d[i] == 0x19 && d[i + 1] == 0 && d[i + 2] == 3 && d[i + 3] == 0x08 && d[i + 4] >= 1 && d[i + 4] <= 30)
            b->dlci = d[i + 4] << 1;
    b->asked = 2;
}

void hfp_begin(link_t *l)
{
    memset(&l->hfp, 0, sizeof l->hfp);
    chan_init(&l->hfp.find, PSM_SDP, CID_FIND);
    chan_init(&l->hfp.port, PSM_RFCOMM, CID_PORT);
    l->hfp.battery = -1;
}

chan *hfp_channel(link_t *l, unsigned cid)
{
    if (!l->audio) return NULL;
    if (l->hfp.find.st != CH_CLOSED && cid == CID_FIND) return &l->hfp.find;
    if (l->hfp.port.st != CH_CLOSED && cid == CID_PORT) return &l->hfp.port;
    return NULL;
}

int hfp_data(link_t *l, const chan *c, const unsigned char *d, int n)
{
    if (c == &l->hfp.find) on_record(&l->hfp, d, n);
    else if (c == &l->hfp.port) on_port(l, d, n);
    else return 0;
    return 1;
}

/* Its answers are wanted now: see data_reads() in host.c. */
int hfp_listens(const link_t *l, long now)
{
    const hfp_link *b = &l->hfp;

    return l->audio && l->ready && !l->disconnecting && b->step > B_WAIT && b->step < B_KNOWN && now - b->t_first < T_LISTENS;
}

/* The link is over. If that came of the questions, they are not asked again. */
void hfp_over(host_t *h, const link_t *l)
{
    const hfp_link *b = &l->hfp;

    if (l->audio && b->step > B_WAIT && b->step < B_KNOWN) {
        memcpy(h->hfp_bad, l->addr, 6);
        if (h->hp_on && !h->hp_call_at) {               /* back at once, without the questions */
            memcpy(h->hp_call, l->addr, 6);
            h->hp_call_at = now_ms() + 1500;
            h->hp_left = HP_TRIES - 1;
        }
        log_line("%s: gone while its battery was asked for: not again", pad_label(l));
    }
}

void hfp_step(host_t *h, link_t *l, long now)
{
    static const unsigned char find[] = { 0x06, 0, 0x5A, 0, 13, 0x35, 3, 0x19, 0x11, 0x1E, 0x02, 0x00, 0x35, 3, 0x09, 0, 4, 0 };
    hfp_link *b = &l->hfp;
    long waits = now - b->t_step;
    chan *c;

    if (!l->ready || l->disconnecting || b->step == B_NONE) return;
    chan_tick(h, l, &b->find, now);
    chan_tick(h, l, &b->port, now);
    if (b->step == B_WAIT) {
        if (now - l->hp.t_play < T_BEGIN) return;
        if (memcmp(h->hfp_bad, l->addr, 6) == 0) { step_to(b, B_NONE); return; }
        if (!b->t_first) b->t_first = now;
        step_to(b, b->dlci ? B_MUX : B_FIND);
        return;
    }
    c = b->step == B_FIND ? &b->find : &b->port;
    if (c->st == CH_CLOSED && b->step <= B_MUX) {
        pool_expire(&h->br);
        if (h->br.credits >= 2) chan_connect(h, l, c);
    }
    if (b->step == B_FIND) {
        if (b->find.st == CH_OPEN && (!b->asked || (b->asked == 1 && now - b->t_again >= T_AGAIN)) &&
            l2_send(h, l, b->find.dcid, find, sizeof find)) {
            b->asked = 1;
            b->t_again = now;
        }
        if (b->asked == 2) {
            chan_close(h, l, &b->find);
            if (!b->dlci) {
                log_line("%s: does not tell its battery's level", pad_label(l));
                step_to(b, B_NONE);
                return;
            }
            step_to(b, B_MUX);
            b->asked = 0;
            return;
        }
    }
    if (b->step == B_MUX && b->port.st == CH_OPEN && !b->asked) {
        b->asked = 1;
        b->t_again = now;
        frame(b, 0, SABM, NULL, 0, -1);
    } else if (b->asked && b->port.st == CH_OPEN && now - b->t_again >= T_AGAIN && !b->n_out) {
        b->t_again = now;
        if (b->step == B_MUX) frame(b, 0, SABM, NULL, 0, -1);
        else if (b->step == B_PARAM) parameters(b);
        else if (b->step == B_PORT) frame(b, b->dlci, SABM, NULL, 0, -1);
    }
    if (b->step == B_TALK && b->n_said && waits > T_NUDGE && b->nudges < NUDGES && !b->n_text) {
        /* Its next question went to the system's driver. Answered all the same: after the
         * levels it can tell come those that we take, then whether they are wanted. */
        b->nudges++;
        if (b->last == 1) say(b, "+BIND: (2)");
        else if (b->last >= 2) { if (b->last > 2) say(b, "+BIND: 2,0"); say(b, "+BIND: 2,1"); }
        say(b, "OK");
        if (b->last) b->last++;
        b->t_step = now;
    }
    if (b->step >= B_TALK) talk(b);
    flush(h, l);
    if (b->step < B_KNOWN && waits > (b->step == B_TALK ? T_TOLD : T_STEP)) {
        long first = b->t_first;
        int dlci = b->dlci, tries = b->tries + 1, said = b->n_said;
        if (b->step == B_TALK && said && tries > 1) {                /* it talks and may still tell */
            log_line("%s: has not told its battery's level", pad_label(l));
            step_to(b, B_KNOWN);
            return;
        }
        log_line("%s: battery: no answer (step %d)", pad_label(l), b->step);
        chan_close(h, l, &b->find);
        chan_close(h, l, &b->port);
        hfp_begin(l);
        b->dlci = dlci;
        b->tries = tries;
        b->t_first = first;
        step_to(b, tries < TRIES ? B_WAIT : B_NONE);
    }
}
