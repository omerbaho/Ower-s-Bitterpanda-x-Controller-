/* Headphones: sound out over A2DP, which PS5s do not know.
 *
 * The link itself (search, pairing, encryption, L2CAP) is host.c's, as for a pad.
 * Here is what comes after it: our service record, the talk over which codec and
 * when to begin (AVDTP), and the packets of sound.
 *
 * Worked out on real consoles by FGG-PlayPods and BlueV (GPL-3.0), whose notes this
 * follows where the PS5's chip has ways of its own:
 *   - an answer can be read by the system's driver instead, so questions are asked
 *     again, and if a channel does not come up the link is made anew;
 *   - a headset that has just been paired may stay silent on that very link;
 *   - headsets that connect by themselves often want to do the asking;
 *   - a packet not reported as sent after 60 ms has been sent.
 * What they could not do, a DualSense that connects while sound goes on, rests on
 * reading nothing at all then: sound only goes out. See data_reads() in host.c. */
#include "host_int.h"
#include "log.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define PSM_AVDTP      0x0019
#define OUR_SEID       1

#define AV_DISCOVER    0x01
#define AV_GET_CAPS    0x02
#define AV_SET_CONFIG  0x03
#define AV_GET_CONFIG  0x04
#define AV_OPEN        0x06
#define AV_START       0x07
#define AV_CLOSE       0x08
#define AV_SUSPEND     0x09
#define AV_ABORT       0x0A
#define AV_GET_ALL     0x0C
#define AV_DELAY       0x0D

#define ERR_LENGTH     0x11
#define ERR_SEID       0x12
#define ERR_IN_USE     0x13
#define ERR_CONFIG     0x29
#define ERR_UNKNOWN    0x19
#define ERR_STATE      0x31

#define T_OURS_FIRST   1000     /* we made the link: it may open its channel first */
#define T_THEIRS_FIRST 4000     /* it made the link: it does, usually */
#define T_THEIRS_QUIET 1500     /* it began to ask, and stopped */
#define T_ASK          2000     /* between two tries of a question */
#define ASK_TRIES      3
#define T_MEDIA_THEIRS 2500     /* it opened the stream, so the channel is its to open */
#define T_START_THEIRS 400
#define T_CHANNEL      5000     /* a channel not up by then: the link is made anew */
#define T_STILL_THERE  8000     /* between two looks whether the link is up */
#define T_PAUSED       6000     /* it paused the stream: we begin again after that */
#define T_HP_INFLIGHT  60
#define HP_INFLIGHT    5        /* packets on their way at most; the chip has 8 for everybody */
#define HP_INFLIGHT_PADS 3      /* ... and while controllers are connected */
#define HP_LEAD        5        /* packets of silence first: what the headphones have in hand when one is late */
#define HP_BITPOOL_PADS 34      /* more would take air that they need */
#define T_HP_GAP       90       /* nothing to play for this long: silence is sent */
#define T_HP_STALL     120      /* the chip takes no packet: out of range */
#define T_HP_REST      700
#define HP_PACKET      675      /* 2-DH5 holds 679 bytes, with L2CAP's 4 */
#define RTP_HEADER     13

enum { A_WAIT, A_CHANNEL, A_ASK, A_MEDIA, A_START, A_PLAY, A_PAUSED };

int class_is_headset(uint32_t cod)
{
    unsigned minor = cod >> 2 & 0x3F;

    if ((cod >> 8 & 0x1F) != 4) return 0;
    /* headset, hands-free, loudspeaker, headphones, portable, hi-fi. No televisions,
     * set-top boxes or cars: they are in range all the time. */
    return minor == 1 || minor == 2 || minor == 5 || minor == 6 || minor == 7 || minor == 10;
}

/* ---- our service records --------------------------------------------------- */

/* Attributes in their encoded form: id, length, value. */
static const unsigned char k_source[] = {
    0x00, 0x00, 5,  0x0A, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x01, 5,  0x35, 0x03, 0x19, 0x11, 0x0A,                       /* Audio Source */
    0x00, 0x04, 18, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19,
                    0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03,     /* L2CAP 25, AVDTP 1.3 */
    0x00, 0x05, 5,  0x35, 0x03, 0x19, 0x10, 0x02,
    0x00, 0x09, 10, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03,
    0x03, 0x11, 3,  0x09, 0x00, 0x01,                                   /* a player */
};
static const unsigned char k_pnp[] = {
    0x00, 0x00, 5,  0x0A, 0x00, 0x01, 0x00, 0x02,
    0x00, 0x01, 5,  0x35, 0x03, 0x19, 0x12, 0x00,                       /* PnP Information */
    0x00, 0x05, 5,  0x35, 0x03, 0x19, 0x10, 0x02,
    0x02, 0x00, 3,  0x09, 0x01, 0x03,
    0x02, 0x01, 3,  0x09, 0x1D, 0x6B,                                   /* Linux Foundation, as others do */
    0x02, 0x02, 3,  0x09, 0x02, 0x46,
    0x02, 0x03, 3,  0x09, 0x05, 0x00,
    0x02, 0x04, 2,  0x28, 0x01,
    0x02, 0x05, 3,  0x09, 0x00, 0x02,
};
static const struct {
    const unsigned char *at;
    int len;
    uint16_t uuid[6];
} k_records[] = {
    { k_source, sizeof k_source, { 0x110A, 0x110D, 0x0019, 0x0100, 0x1002 } },
    { k_pnp,    sizeof k_pnp,    { 0x1200, 0x1002 } },
};
#define N_RECORDS 2

/* One data element: its type and length. Returns the header's length, 0: broken. */
static int element(const unsigned char *p, int avail, int *type, int *len)
{
    static const int fixed[5] = { 1, 2, 4, 8, 16 };
    int size, h;

    if (avail < 1) return 0;
    *type = p[0] >> 3;
    size = p[0] & 7;
    if (!*type) { *len = 0; return 1; }
    if (size < 5) { *len = fixed[size]; h = 1; }
    else if (size == 5) { if (avail < 2) return 0; *len = p[1]; h = 2; }
    else if (size == 6) { if (avail < 3) return 0; *len = (int)be16(p + 1); h = 3; }
    else return 0;
    return h + *len <= avail ? h : 0;
}

/* The records a search pattern finds, by bit; -1: broken. */
static int sdp_match(const unsigned char *p, int avail, int *used)
{
    int type, len, h = element(p, avail, &type, &len), found = 0;

    if (!h || type != 6) return -1;
    *used = h + len;
    for (int i = h; i < h + len;) {
        int t, n, k = element(p + i, h + len - i, &t, &n);
        uint32_t u;
        if (!k || t != 3 || n < 2) return -1;
        u = n == 2 ? be16(p + i + k) : be32(p + i + k);
        for (int r = 0; r < N_RECORDS; r++)
            for (int j = 0; j < 6; j++)
                if (k_records[r].uuid[j] && k_records[r].uuid[j] == u) found |= 1 << r;
        i += k + n;
    }
    return found;
}

/* The attributes asked for of one record, as a sequence. Returns its length, 0: broken. */
static int sdp_attributes(int r, const unsigned char *ids, int avail, int *used, unsigned char *out, int max)
{
    int type, len, h = element(ids, avail, &type, &len), n = 3;

    if (!h || type != 6) return 0;
    *used = h + len;
    for (const unsigned char *a = k_records[r].at; a < k_records[r].at + k_records[r].len; a += 3 + a[2]) {
        unsigned id = be16(a);
        int want = 0;
        for (int i = h; i < h + len;) {
            int t, l, k = element(ids + i, h + len - i, &t, &l);
            if (!k || t != 1) return 0;
            if (l == 2) want |= be16(ids + i + k) == id;
            else if (l == 4) want |= id >= be16(ids + i + k) && id <= be16(ids + i + k + 2);
            i += k + l;
        }
        if (!want || n + 3 + a[2] > max) continue;
        out[n++] = 0x09;
        out[n++] = a[0];
        out[n++] = a[1];
        memcpy(out + n, a + 3, a[2]);
        n += a[2];
    }
    out[0] = 0x36;
    out[1] = (unsigned char)((n - 3) >> 8);
    out[2] = (unsigned char)(n - 3);
    return n;
}

void a2dp_sdp(host_t *h, link_t *l, const unsigned char *d, int len)
{
    unsigned char all[400], out[330];
    int total = 0, at = 0, most = 0, used = 0, used2 = 0, error = 0x03, from, n, room;
    const unsigned char *p = d + 5;
    int left = len - 5;

    if (len < 5 || (int)be16(d + 3) != left) return;
    if (d[0] == 0x02) {                                 /* which records */
        int found = sdp_match(p, left, &used);
        if (found >= 0 && left >= used + 3) {
            error = 0;
            at = used + 2;
            most = 4 * N_RECORDS;
            for (int r = 0; r < N_RECORDS; r++)
                if (found >> r & 1) {
                    all[total++] = 0; all[total++] = 1; all[total++] = 0; all[total++] = (unsigned char)(r + 1);
                }
        }
    } else if (d[0] == 0x04 && left >= 7) {             /* one record's attributes */
        int r = (int)p[3] - 1;
        if (be16(p) != 1 || p[2] || r < 0 || r >= N_RECORDS) {
            error = 0x02;
        } else if ((total = sdp_attributes(r, p + 6, left - 6, &used, all, (int)sizeof all)) > 0 && left >= 7 + used) {
            error = 0;
            most = (int)be16(p + 4);
            at = 6 + used;
        }
    } else if (d[0] == 0x06) {                          /* both at once */
        int found = sdp_match(p, left, &used);
        if (found >= 0 && left >= used + 3) {
            error = 0;
            most = (int)be16(p + used);
            total = 3;
            for (int r = 0; r < N_RECORDS && !error; r++) {
                int k = sdp_attributes(r, p + used + 2, left - used - 2, &used2, all + total, (int)sizeof all - total);
                if (!k) error = 0x03;
                else if (found >> r & 1) total += k;
            }
            at = used + 2 + used2;
            if (at >= left) error = 0x03;
            all[0] = 0x36;
            all[1] = (unsigned char)((total - 3) >> 8);
            all[2] = (unsigned char)(total - 3);
        }
    }
    out[1] = d[1];
    out[2] = d[2];
    if (error) {
        out[0] = 0x01;
        out[3] = 0;
        out[4] = 2;
        out[5] = 0;
        out[6] = (unsigned char)error;
        l2_send(h, l, l->sdp.dcid, out, 7);
        return;
    }
    from = p[at] == 2 && left >= at + 3 ? (int)be16(p + at + 1) : 0;
    if (from > total) from = total;
    room = l->sdp.mtu - 5 - 2 - 3 - 4;
    if (room > (int)sizeof out - 16) room = (int)sizeof out - 16;
    if (most >= 7 && room > most) room = most;
    n = total - from < room ? total - from : room;
    out[0] = (unsigned char)(d[0] + 1);
    at = 5;
    if (d[0] == 0x02) {
        out[at++] = 0; out[at++] = (unsigned char)(total / 4);
        out[at++] = 0; out[at++] = (unsigned char)(n / 4);
    } else {
        out[at++] = (unsigned char)(n >> 8); out[at++] = (unsigned char)n;
    }
    memcpy(out + at, all + from, (size_t)n);
    at += n;
    if (from + n < total) {
        out[at++] = 2;
        out[at++] = (unsigned char)((from + n) >> 8);
        out[at++] = (unsigned char)(from + n);
    } else {
        out[at++] = 0;
    }
    out[3] = (unsigned char)((at - 5) >> 8);
    out[4] = (unsigned char)(at - 5);
    l2_send(h, l, l->sdp.dcid, out, at);
}

/* ---- AVDTP ---------------------------------------------------------------- */

static void stage(link_t *l, int to)
{
    l->hp.stage = to;
    l->hp.t_stage = now_ms();
    l->hp.waiting = 0;
}

static void question(host_t *h, link_t *l, int signal, const unsigned char *p, int n)
{
    a2dp_link *a = &l->hp;

    a->waiting = (uint8_t)signal;
    a->tries = 1;
    a->label = (uint8_t)((a->label + 1) & 15);
    a->cmd[0] = (unsigned char)(a->label << 4);
    a->cmd[1] = (unsigned char)signal;
    if (n) memcpy(a->cmd + 2, p, (size_t)n);
    a->cmd_len = 2 + n;
    a->t_cmd = now_ms();
    l2_send(h, l, l->ctrl.dcid, a->cmd, a->cmd_len);
}

static void next_question(host_t *h, link_t *l)
{
    a2dp_link *a = &l->hp;
    unsigned char p[12];

    if (a->cfg_ok) {
        p[0] = (unsigned char)(a->seid << 2);
        question(h, l, AV_OPEN, p, 1);
    } else if (a->have_caps) {
        p[0] = (unsigned char)(a->seid << 2);
        p[1] = OUR_SEID << 2;
        p[2] = 0x01; p[3] = 0;
        p[4] = 0x07; p[5] = 6; p[6] = 0; p[7] = 0;
        memcpy(p + 8, a->cfg, 4);
        question(h, l, AV_SET_CONFIG, p, 12);
    } else if (a->n_seps < 0) {
        question(h, l, AV_DISCOVER, NULL, 0);
    } else if (a->i_sep < a->n_seps) {
        p[0] = (unsigned char)(a->seps[a->i_sep] << 2);
        question(h, l, AV_GET_CAPS, p, 1);
    } else {
        a2dp_failed(h, l, "it takes no sound of ours", 1);
    }
}

/* Our choice out of what it can do. Every sink has to take this one. */
static int choose(host_t *h, a2dp_link *a, const unsigned char *c)
{
    int want = h->hp_high ? 53 : 34;            /* 34: eight frames in a packet, 20 ms */

    if (!(c[0] & 0x30) || !(c[0] & 0x01) || !(c[1] & 0x10) || !(c[1] & 0x04) || !(c[1] & 0x01)) return 0;
    a->rate = c[0] & 0x10 ? 48000 : 44100;
    a->cfg[0] = (unsigned char)((c[0] & 0x10 ? 0x10 : 0x20) | 0x01);
    a->cfg[1] = 0x10 | 0x04 | 0x01;
    a->cfg[2] = c[2] < 2 ? 2 : c[2];
    if (want > c[3]) want = c[3];
    if (want < a->cfg[2]) want = a->cfg[2];
    if (want < 8 || want > 75) return 0;
    a->cfg[3] = (unsigned char)want;
    a->bitpool = want;
    return 1;
}

/* The SBC part of a list of capabilities, NULL: none. */
static const unsigned char *find_sbc(const unsigned char *p, int n)
{
    for (int i = 0; i + 2 <= n && i + 2 + p[i + 1] <= n; i += 2 + p[i + 1])
        if (p[i] == 0x07 && p[i + 1] >= 6 && p[i + 2] >> 4 == 0 && p[i + 3] == 0) return p + i + 4;
    return NULL;
}

static void on_answer(host_t *h, link_t *l, const unsigned char *d, int len)
{
    a2dp_link *a = &l->hp;
    int signal = d[1] & 0x3F, ok = (d[0] & 3) == 2, was = a->waiting;
    int error = len > 2 ? d[len - 1] : 0;

    if (!was || signal != was || d[0] >> 4 != a->label) return;
    a->waiting = 0;
    /* Asked twice because the first answer was lost: "bad state" is a yes. */
    if (!ok && a->tries > 1 && (was == AV_OPEN || was == AV_START || was == AV_SET_CONFIG) &&
        (error == ERR_STATE || error == ERR_IN_USE)) ok = 1;
    if (!ok) log_line("%s: refused step %d (error %#x)", pad_label(l), was, error);
    switch (was) {
    case AV_DISCOVER:
        a->n_seps = a->i_sep = 0;
        for (int i = 2; ok && i + 1 < len && a->n_seps < (int)sizeof a->seps; i += 2)
            if (d[i + 1] >> 4 == 0 && d[i + 1] >> 3 & 1 && !(d[i] & 2)) a->seps[a->n_seps++] = d[i] >> 2;
        break;
    case AV_GET_CAPS: {
        const unsigned char *c = ok ? find_sbc(d + 2, len - 2) : NULL;
        if (c && choose(h, a, c)) {
            a->seid = a->seps[a->i_sep];
            a->have_caps = 1;
        } else {
            a->i_sep++;
        }
        break;
    }
    case AV_SET_CONFIG:
        if (!ok) { a2dp_failed(h, l, "it refused the sound's format", 0); return; }
        a->cfg_ok = 1;
        break;
    case AV_OPEN:
        if (!ok) { a2dp_failed(h, l, "it does not open the stream", 0); return; }
        stage(l, A_MEDIA);
        return;
    case AV_START:
        if (!ok) { a2dp_failed(h, l, "it does not begin", 0); return; }
        a2dp_play(h, l);
        return;
    default:
        return;
    }
    next_question(h, l);
}

static void on_question(host_t *h, link_t *l, const unsigned char *d, int len)
{
    static const unsigned char caps[] = { 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x11, 0x15, 2, 53 };
    a2dp_link *a = &l->hp;
    unsigned char r[24];
    int n = 2, error = 0, signal = d[1] & 0x3F, open_media = 0, play = 0;

    a->t_theirs = now_ms();
    r[0] = (unsigned char)((d[0] & 0xF0) | 2);
    r[1] = (unsigned char)signal;
    if (signal != AV_DISCOVER && (len < 3 || d[2] >> 2 != OUR_SEID)) error = len < 3 ? ERR_LENGTH : ERR_SEID;
    else switch (signal) {
    case AV_DISCOVER:
        r[n++] = (unsigned char)(OUR_SEID << 2 | (a->cfg_ok ? 2 : 0));
        r[n++] = 0x00;                          /* sound, and we are where it comes from */
        break;
    case AV_GET_CAPS:
    case AV_GET_ALL:
        memcpy(r + n, caps, sizeof caps);
        n += (int)sizeof caps;
        break;
    case AV_SET_CONFIG: {
        const unsigned char *c = len >= 4 ? find_sbc(d + 4, len - 4) : NULL;
        if (a->cfg_ok && !a->theirs) { error = ERR_IN_USE; break; }
        /* exactly one choice of each, and ours */
        if (!c || (c[0] != 0x11 && c[0] != 0x21) || c[1] != 0x15 || !choose(h, a, c)) { error = ERR_CONFIG; break; }
        a->seid = d[3] >> 2;
        a->theirs = a->cfg_ok = a->have_caps = 1;
        a->waiting = 0;                         /* what we had asked is of no interest now */
        if (a->stage < A_ASK) stage(l, A_ASK);
        break;
    }
    case AV_GET_CONFIG:
        if (!a->cfg_ok) { error = ERR_STATE; break; }
        r[n++] = 0x01; r[n++] = 0; r[n++] = 0x07; r[n++] = 6; r[n++] = 0; r[n++] = 0;
        memcpy(r + n, a->cfg, 4);
        n += 4;
        break;
    case AV_OPEN:
        if (!a->cfg_ok) error = ERR_STATE;
        else open_media = a->stage < A_MEDIA;
        break;
    case AV_START:
        if (a->stage < A_MEDIA || l->intr.st != CH_OPEN) error = ERR_STATE;
        else play = a->stage != A_PLAY;
        break;
    case AV_SUSPEND:
        break;
    case AV_CLOSE:
    case AV_ABORT:
    case AV_DELAY:
        break;
    default:
        error = ERR_UNKNOWN;
        break;
    }
    if (error) {
        r[0] = (unsigned char)((d[0] & 0xF0) | 3);
        n = 2;
        if (signal == AV_SET_CONFIG) r[n++] = 0x07;
        if (signal == AV_START || signal == AV_SUSPEND) r[n++] = len > 2 ? d[2] : 0;
        r[n++] = (unsigned char)error;
    }
    l2_send(h, l, l->ctrl.dcid, r, n);
    if (open_media) stage(l, A_MEDIA);
    if (play) a2dp_play(h, l);
    if (signal == AV_SUSPEND && a->stage == A_PLAY) {
        log_line("%s: paused by the headset", pad_label(l));
        stage(l, A_PAUSED);
    }
    if ((signal == AV_CLOSE || signal == AV_ABORT) && !error && a->stage >= A_MEDIA) {
        log_line("%s: the headset closed the stream", pad_label(l));
        a->n_seps = -1;
        a->cfg_ok = a->have_caps = a->theirs = a->i_sep = 0;
        stage(l, A_PAUSED);
    }
}

void a2dp_signal(host_t *h, link_t *l, const unsigned char *d, int len)
{
    if (len < 2 || (d[0] >> 2 & 3)) return;     /* nothing here is long enough to come in pieces */
    if (d[0] & 3) on_answer(h, l, d, len);
    else on_question(h, l, d, len);
}

/* ---- the steps ------------------------------------------------------------- */

void a2dp_begin(link_t *l)
{
    memset(&l->hp, 0, sizeof l->hp);
    l->hp.n_seps = -1;
    hfp_begin(l);
    l->ctrl.psm = l->intr.psm = PSM_AVDTP;
}

/* The channel a request of the headset's is for: first the talk, then the sound. */
chan *a2dp_channel(link_t *l, unsigned psm)
{
    if (psm == PSM_SDP) return &l->sdp;
    if (psm != PSM_AVDTP) return NULL;
    if (l->ctrl.st != CH_OPEN) return l->ctrl.st == CH_CONFIG ? NULL : &l->ctrl;
    return l->hp.cfg_ok && l->intr.st != CH_OPEN ? &l->intr : NULL;
}

/* final: another try would end the same way. */
void a2dp_failed(host_t *h, link_t *l, const char *why, int final)
{
    if (final) {
        snprintf(h->hp_why, sizeof h->hp_why, "%s", "format");
        h->hp_left = 0;
    } else if (h->hp_left > 0) {
        h->hp_left--;
        memcpy(h->hp_call, l->addr, 6);
        h->hp_call_at = now_ms() + 1500;
    } else {
        snprintf(h->hp_why, sizeof h->hp_why, "%s", "setup");
    }
    link_disconnect(h, l, why);
}

void a2dp_play(host_t *h, link_t *l)
{
    a2dp_link *a = &l->hp;
    int most = l->intr.mtu < HP_PACKET ? l->intr.mtu : HP_PACKET;
    unsigned char p[4];

    if ((int)h->acl_mtu - 4 < most) most = (int)h->acl_mtu - 4;
    a->frames = (most - RTP_HEADER) / sbc_frame_bytes(a->bitpool);
    if (a->frames > 15) a->frames = 15;
    if (a->frames < 1) { a2dp_failed(h, l, "its packets are too small", 1); return; }
    sbc_start(&a->sbc, a->rate, a->bitpool);
    a->n_in = 0;
    if (!l->ready) { a->pads = -1; a->quiet = 0; a->quiet_from = a->calm_until = 0; }
    a->t_sent = a->t_there = now_ms();
    if (!l->ready) a->t_play = a->t_sent;
    a->lead = HP_LEAD;
    if (!l->ready) {
        /* A link that is gone may hold the chip's buffers until the chip gives it up,
         * which it does after 20 s: nobody's controller could be sent anything. */
        put16(p, l->handle);
        put16(p + 2, 4000 * 8 / 5);             /* in slots */
        send_cmd(h, OP_WRITE_LINK_TIMEOUT, p, 4);
        log_line("%s: plays, %d Hz, bitpool %d, %d frames of %d bytes in a packet", pad_label(l), a->rate, a->bitpool,
                 a->frames, sbc_frame_bytes(a->bitpool));
    }
    l->ready = 1;
    l->ssp_stage = 0;
    h->hp_left = HP_TRIES;
    h->hp_why[0] = 0;
    {
        db_rec *d = db_find(h, l->addr);
        if (d) d->seen = 1;
    }
    stage(l, A_PLAY);
    if (h->ev.on_headset) h->ev.on_headset(h->ev.ud, a->rate);
}

void a2dp_step(host_t *h, link_t *l, long now)
{
    a2dp_link *a = &l->hp;

    chan_tick(h, l, &l->ctrl, now);
    chan_tick(h, l, &l->intr, now);
    if (!l->used || l->disconnecting) return;
    if (l->ready && l->ctrl.st != CH_OPEN) { link_disconnect(h, l, "the headset let go"); return; }
    if (a->waiting && now - a->t_cmd >= T_ASK) {
        if (a->tries >= ASK_TRIES) { a2dp_failed(h, l, "no answer from the headset", 0); return; }
        a->tries++;
        a->t_cmd = now;
        l2_send(h, l, l->ctrl.dcid, a->cmd, a->cmd_len);
    }
    switch (a->stage) {
    case A_WAIT:
        if (l->ctrl.st != CH_CLOSED) stage(l, A_CHANNEL);
        else if (now - l->t_secure >= (l->called ? T_OURS_FIRST : T_THEIRS_FIRST)) {
            chan_connect(h, l, &l->ctrl);
            stage(l, A_CHANNEL);
        }
        break;
    case A_CHANNEL:
        if (l->ctrl.st == CH_OPEN) {
            stage(l, A_ASK);
            a->t_theirs = now;
            headset_name(h, l);
        } else if (l->ctrl.st == CH_CLOSED && l->ctrl.refused && now - a->t_stage <= (l->t_key ? T_CHANNEL / 2 : T_CHANNEL)) {
            /* "No resources": it is about to open one itself. Ours again after a while. */
            if (now - l->ctrl.retry_at > 1500) chan_connect(h, l, &l->ctrl);
        } else if (now - a->t_stage > (l->t_key ? T_CHANNEL / 2 : T_CHANNEL) || l->ctrl.st == CH_CLOSED) {
            a2dp_failed(h, l, "its channel did not open", 0);
        }
        break;
    case A_ASK:
        /* It may want to do the asking: only one of us can. */
        if (!a->waiting && now - a->t_theirs >= (a->theirs ? 2 * T_THEIRS_QUIET : l->ctrl.theirs ? T_THEIRS_QUIET : 0))
            next_question(h, l);
        break;
    case A_MEDIA:
        if (l->intr.st == CH_OPEN) stage(l, A_START);
        else if (l->intr.st == CH_CLOSED && (!a->theirs || now - a->t_stage >= T_MEDIA_THEIRS) && !a->asked_media) {
            a->asked_media = 1;
            chan_connect(h, l, &l->intr);
        } else if (l->intr.st == CH_CLOSED && l->intr.refused && l->intr.refused < 5) {
            chan_connect(h, l, &l->intr);
        } else if (now - a->t_stage > (a->theirs ? T_MEDIA_THEIRS : 0) + 3500) {
            a2dp_failed(h, l, "the sound's channel did not open", 0);
        }
        break;
    case A_START:
        if (!a->waiting && now - a->t_stage >= (a->theirs ? T_START_THEIRS : 0)) {
            unsigned char p = (unsigned char)(a->seid << 2);
            question(h, l, AV_START, &p, 1);
        }
        break;
    case A_PAUSED:
        if (now - a->t_stage < T_PAUSED) break;
        if (!a->cfg_ok) a2dp_failed(h, l, "closed by the headset", 0);
        else if (!a->waiting) {
            unsigned char p = (unsigned char)(a->seid << 2);
            question(h, l, AV_START, &p, 1);
        }
        break;
    case A_PLAY:
        /* With the door open to the system it is mind_the_door() that asks. */
        if (now - a->t_there >= T_STILL_THERE && h->door == DOOR_SHUT && now >= h->quiet_until && now >= h->yield_until)
            headset_there(h, l);
        break;
    }
}

/* ---- the sound ------------------------------------------------------------- */

void a2dp_sent(link_t *l, int n)
{
    l->hp.n_in = l->hp.n_in > n ? l->hp.n_in - n : 0;
}

/* While its battery is asked for, two of the chip's buffers are left for that. */
static int room(host_t *h, link_t *l, long now)
{
    a2dp_link *a = &l->hp;
    int asks = hfp_listens(l, now);
    /* With the speaker's sound in the air too (see host_sound_report()), packets the
     * chip never says are through count as sent sooner, as in pool_expire(). Otherwise
     * the headphones run behind, and the sound skips to catch up. */
    long gone = h->br.quick ? T_HP_INFLIGHT / 2 : T_HP_INFLIGHT;

    while (a->n_in && now - a->t_in[(a->in_at + HP_RING - a->n_in) % HP_RING] >= gone) a->n_in--;
    if (now < a->rest_until) return 0;
    if (h->hci.ops->acl_ready && !h->hci.ops->acl_ready(h->hci.ctx)) {
        if (!a->t_stuck) a->t_stuck = now;
        else if (now - a->t_stuck > T_HP_STALL) {       /* everybody waits behind our packets */
            a->rest_until = now + T_HP_REST;
            a->t_stuck = 0;
            if (a->stalls++ < 5) log_line("the headset is out of range or the air is full: its sound pauses");
        }
        return 0;
    }
    a->t_stuck = 0;
    return a->n_in < (asks ? 4 : a->pads > 0 ? HP_INFLIGHT_PADS : HP_INFLIGHT) && h->br.credits >= (asks ? 3 : 2);
}

/* Controllers that are connected, the PS5's own and ours. */
static int controllers(const host_t *h)
{
    int i, n = h->system_pads;

    for (i = 0; i < HOST_MAX_PADS; i++)
        n += h->links[i].used && !h->links[i].audio && h->links[i].ready && !h->links[i].disconnecting;
    return n;
}

/* Whether the sound waits. While packets of sound go out all the time, a controller
 * that calls gets too little of the air and of the chip's buffers, and its link comes
 * to nothing (seen on a real PS5: DualSense and DualShock 4). One of the PS5's own is
 * not heard of before it is there, so its chance comes when no controller is left. */
static int sound_waits(host_t *h, link_t *l, long now)
{
    a2dp_link *a = &l->hp;
    int i, busy, n = controllers(h);

    if (n != a->pads) {
        if (n > a->pads && a->pads >= 0) a->calm_until = 0;     /* it is there */
        else if (n == 0) {
            a->calm_until = now + T_CALM;
            log_line("no controller is connected: the sound waits for one");
        }
        a->pads = n;
        /* Less for the sound while there are any. */
        if (a->cfg[3] > HP_BITPOOL_PADS) {
            int most = l->intr.mtu < HP_PACKET ? l->intr.mtu : HP_PACKET, bp = a->cfg[3];

            if (n && bp > HP_BITPOOL_PADS) bp = a->cfg[2] > HP_BITPOOL_PADS ? a->cfg[2] : HP_BITPOOL_PADS;
            if ((int)h->acl_mtu - 4 < most) most = (int)h->acl_mtu - 4;
            if (bp != a->bitpool) {
                a->bitpool = bp;
                a->frames = (most - RTP_HEADER) / sbc_frame_bytes(bp);
                if (a->frames > 15) a->frames = 15;
                if (a->frames < 1) a->frames = 1;
                sbc_start(&a->sbc, a->rate, bp);
            }
        }
    }
    if (now < a->calm_until) return 1;
    /* ... the PS5 is left alone on purpose, or its new controller is being checked */
    busy = h->call_held || h->call_until || now < h->yield_until;
    for (i = 0; i < HOST_MAX_PADS; i++)
        busy |= h->links[i].used && !h->links[i].audio && !h->links[i].ready && !h->links[i].disconnecting;
    if (!busy) {
        if (a->quiet_from && now - a->quiet_from >= T_MUTE_MOST + T_MUTE_AGAIN) a->quiet_from = 0;
        else if (a->quiet_from && now - a->quiet_from < T_MUTE_MOST) a->quiet_from = 0;
        return 0;
    }
    if (!a->quiet_from || now - a->quiet_from >= T_MUTE_MOST + T_MUTE_AGAIN) a->quiet_from = now;
    return now - a->quiet_from < T_MUTE_MOST;
}

/* Called whenever the host has a moment, from within its waits too. */
void a2dp_pump(host_t *h, link_t *l, long now)
{
    a2dp_link *a = &l->hp;
    int need;

    if (a->stage != A_PLAY || l->intr.st != CH_OPEN || !h->ev.sound || l->disconnecting) return;
    pool_expire(&h->br);
    a->quiet = sound_waits(h, l, now);
    need = a->frames * SBC_FRAMES;
    if (a->quiet) {                             /* what the game plays meanwhile is not heard later */
        float pcm[2 * SBC_FRAMES];

        while (h->ev.sound(h->ev.ud, NULL, 0) >= SBC_FRAMES && h->ev.sound(h->ev.ud, pcm, SBC_FRAMES) > 0) {}
        a->t_sent = now;
        a->lead = HP_LEAD;
        return;
    }
    while (room(h, l, now)) {
        float pcm[2 * SBC_FRAMES];
        unsigned char p[HP_PACKET + 8];
        int at = RTP_HEADER, real = !a->lead && h->ev.sound(h->ev.ud, NULL, 0) >= need;

        if (a->lead) a->lead--;
        else if (!real && now - a->t_sent < T_HP_GAP) return;
        p[0] = 0x80;
        p[1] = 0x60;
        p[2] = (unsigned char)(a->seq >> 8);
        p[3] = (unsigned char)a->seq;
        p[4] = (unsigned char)(a->stamp >> 24);
        p[5] = (unsigned char)(a->stamp >> 16);
        p[6] = (unsigned char)(a->stamp >> 8);
        p[7] = (unsigned char)a->stamp;
        memset(p + 8, 0, 4);
        p[11] = 1;
        p[12] = (unsigned char)a->frames;
        for (int i = 0; i < a->frames; i++) {
            if (real) h->ev.sound(h->ev.ud, pcm, SBC_FRAMES);
            else memset(pcm, 0, sizeof pcm);
            at += sbc_encode(&a->sbc, pcm, p + at);
        }
        a->seq++;
        a->stamp += (uint32_t)need;
        /* Silence keeps the pace of what would be played. */
        a->t_sent = real || a->lead || !a->packets ? now : a->t_sent + need * 1000L / a->rate;
        a->silent += !real;
        a->packets++;
        if (!l2_send(h, l, l->intr.dcid, p, at)) { a->lost++; continue; }
        a->t_in[a->in_at] = now;
        a->in_at = (a->in_at + 1) % HP_RING;
        if (a->n_in < HP_RING) a->n_in++;
    }
}

/* ---- for the program -------------------------------------------------------- */

static link_t *headset(const host_t *h)
{
    for (int i = 0; h && i < HOST_MAX_PADS; i++)
        if (h->links[i].used && h->links[i].audio) return (link_t *)&h->links[i];
    return NULL;
}

void host_headset_allow(host_t *h, int on, int high)
{
    link_t *l = headset(h);

    h->hp_high = high;
    if (h->hp_on && !on) {
        h->hp_call_at = 0;
        h->hp_left = 0;
        if (h->search_audio) h->pair_until = h->search_at = 0;
        if (l && !l->disconnecting) { hfp_begin(l); link_disconnect(h, l, "headphones switched off"); }
    }
    h->hp_on = on;
}

int host_headset_search(host_t *h, int ms)
{
    if (headset(h) || !host_search(h, ms)) return 0;
    h->search_audio = 1;
    h->hp_left = HP_TRIES;
    h->hp_why[0] = 0;
    return 1;
}

void host_headset_call(host_t *h, const unsigned char addr[6])
{
    if (!h || headset(h) || !db_find(h, addr)) return;
    memcpy(h->hp_call, addr, 6);
    h->hp_call_at = now_ms();
    h->hp_left = HP_TRIES - 1;
    h->hp_why[0] = 0;
}

void host_headset_end(host_t *h)
{
    link_t *l = headset(h);

    h->hp_call_at = 0;
    h->hp_left = 0;
    if (l && !l->disconnecting) { hfp_begin(l); link_disconnect(h, l, "headphones let go"); }
}

void host_headset_get(const host_t *h, host_headset *out)
{
    const link_t *l = headset(h);

    memset(out, 0, sizeof *out);
    out->battery = -1;
    if (!h) return;
    out->why = h->hp_why;
    if (!l || l->disconnecting) {
        out->stage = h->hp_call_at ? HEADSET_CALLING : HEADSET_NONE;
        memcpy(out->addr, h->hp_call, 6);
        return;
    }
    memcpy(out->addr, l->addr, 6);
    out->name = l->name;
    out->stage = l->ready ? HEADSET_PLAYS : !l->connected ? HEADSET_CALLING : l->enc_on ? HEADSET_SETUP : HEADSET_PAIRING;
    out->packets = l->hp.packets;
    out->silent = l->hp.silent;
    out->lost = l->hp.lost;
    out->stalls = l->hp.stalls;
    out->bitpool = l->hp.bitpool;
    if (l->ready) out->battery = l->hfp.battery;
    out->calm = l->ready && l->hp.calm_until > now_ms() ? (int)((l->hp.calm_until - now_ms() + 999) / 1000) : 0;
}
