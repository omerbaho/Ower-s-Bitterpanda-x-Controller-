/*
 * An Xbox pad's headphone jack (see gip_sound.h).
 */
#include "../../include/controllers/gip_sound.h"
#include "../bluetooth/log.h"

#include <string.h>

enum { S_NONE, S_ASKED, S_FORMAT, S_WAKING, S_READY, S_GIVEN_UP };
enum { ACK = 0x01, ANNOUNCE = 0x02, STATUS = 0x03, IDENTIFY = 0x04, POWER = 0x05, AUDIO = 0x08, SAMPLES = 0x60 };
enum { WANTS_ACK = 0x10, INTERNAL = 0x20, FIRST = 0x40, CHUNK = 0x80 };

#define T_ANSWER    800
#define T_WAKE      500
#define ASKED_MOST  6
#define WAKE_MOST   7
#define STEREO_48   0x10

static void step(GipSound *g, int s, long now) { g->step = s; g->tries = 0; g->t_step = now; }

static void say(GipSound *g, uint8_t cmd, const uint8_t *data, int len)
{
    uint8_t m[24];

    if (!++g->seq)
        ++g->seq;                               /* never 0 */
    m[0] = cmd;
    m[1] = (uint8_t)(INTERNAL | g->client);
    m[2] = g->seq;
    m[3] = (uint8_t)len;
    if (len)
        memcpy(m + 4, data, (size_t)len);
    g->send(g->ud, m, 4 + len);
}

/* How much of it is here, and what is still to come: sent again from there. */
static void acknowledge(GipSound *g, const uint8_t *r, unsigned have, unsigned left)
{
    uint8_t m[13] = { ACK, r[1] & 0x0F, r[2], 9, 0, r[0], r[1] & 0x0F, (uint8_t)have, (uint8_t)(have >> 8), 0, 0,
                      (uint8_t)left, (uint8_t)(left >> 8) };

    m[1] |= INTERNAL;
    m[6] |= INTERNAL;
    g->send(g->ud, m, sizeof(m));
}

static int varint(const uint8_t *p, int len, unsigned *v)
{
    int i = 0;

    *v = 0;
    while (i < len && i < 4) {
        *v |= (unsigned)(p[i] & 0x7F) << 7 * i;
        if (!(p[i++] & 0x80))
            break;
    }
    return i;
}

static void suggest(GipSound *g)
{
    const uint8_t rest = 0x01, format[3] = { 0x02, g->in, g->out };

    say(g, POWER, &rest, 1);
    say(g, AUDIO, format, 3);
}

/* What it plays: pairs of formats, microphone and headphones. The best with two channels. */
static void identified(GipSound *g, const uint8_t *d, unsigned len, long now)
{
    unsigned at, n;

    if (g->step != S_ASKED || len < 32)
        return;
    at = 16u + d[20] + ((unsigned)d[21] << 8);
    if (at == 16 || at >= len || !(n = d[at])) {
        log_line("xbox headset %d: it has no sound", g->client);
        step(g, S_GIVEN_UP, now);
        return;
    }
    g->in = g->out = 0;
    for (unsigned i = 0; i < n && at + 3 + 2 * i <= len; i++) {
        uint8_t in = d[at + 1 + 2 * i], out = d[at + 2 + 2 * i];
        if (out <= 0x10 && out > g->out && (out % 2 == 0 || !g->out)) {
            g->in = in;
            g->out = out;
        }
    }
    if (g->out != STEREO_48) {                  /* chat headsets with one ear, and none that we know */
        log_line("xbox headset %d: format %02x is not for us", g->client, g->out);
        step(g, S_GIVEN_UP, now);
        return;
    }
    step(g, S_FORMAT, now);
    if (g->way)
        g->way(g->ud);
    suggest(g);
}

static void whole(GipSound *g, uint8_t cmd, const uint8_t *d, unsigned len, long now)
{
    if (cmd == ANNOUNCE || (cmd == STATUS && len && d[0] & 0x80 && g->step == S_NONE)) {
        step(g, S_ASKED, now);
        say(g, IDENTIFY, NULL, 0);
    } else if (cmd == STATUS && len && !(d[0] & 0x80)) {
        log_line("xbox headset %d: unplugged", g->client);
        g->client = 0;
        step(g, S_NONE, now);
    } else if (cmd == IDENTIFY) {
        identified(g, d, len, now);
    } else if (cmd == AUDIO && len >= 3 && d[0] == 0x02 && g->step == S_FORMAT) {
        if (d[2] != g->out) {                   /* it would rather have another */
            if (d[2] == STEREO_48 || g->tries++ > 3)
                g->out = d[2];
            g->in = d[1];
            if (g->out != STEREO_48) { step(g, S_GIVEN_UP, now); return; }
            suggest(g);
            return;
        }
        step(g, S_WAKING, now - T_WAKE);
    } else if ((cmd == AUDIO && len && d[0] == 0x03) || cmd == SAMPLES) {
        if (g->step == S_WAKING) {
            const uint8_t volume[8] = { 0x03, 0x04, 100, 50, 100, 0, 0, 0 };
            say(g, AUDIO, volume, sizeof(volume));
            g->rate = 48000;
            step(g, S_READY, now);
            log_line("xbox headset %d: ready", g->client);
        }
    }
}

bool gip_sound_message(GipSound *g, const uint8_t *r, int len, long now)
{
    unsigned n, at = 0;
    int h = 3;

    if (len < 4 || !(r[1] & 0x0F))
        return false;
    if (g->client != (r[1] & 0x0F)) {
        g->client = r[1] & 0x0F;
        g->total = 0;
        step(g, S_NONE, now);
    }
    h += varint(r + h, len - h, &n);
    if (r[1] & CHUNK)
        h += varint(r + h, len - h, &at);
    if (h + (int)n > len)
        return true;
    if (!(r[1] & CHUNK)) {
        if (r[1] & WANTS_ACK)
            acknowledge(g, r, n, 0);
        whole(g, r[0], r + h, n, now);
        return true;
    }
    if (r[0] != IDENTIFY)                       /* nothing else that is long matters */
        return true;
    if (r[1] & FIRST) {
        if (at > sizeof(g->about)) {
            step(g, S_GIVEN_UP, now);
            return true;
        }
        g->total = (uint16_t)at;
        g->got = 0;
        at = 0;
    }
    if (!g->total)
        return true;
    if (n) {
        if (at == g->got && at + n <= g->total) {
            memcpy(g->about + at, r + h, n);
            g->got = (uint16_t)(at + n);
        }
        if (r[1] & WANTS_ACK || g->got == g->total || at > g->got)
            acknowledge(g, r, g->got, (unsigned)g->total - g->got);
        if (g->step == S_ASKED)
            g->t_step = now;
    } else if (g->got == g->total) {
        g->total = 0;
        whole(g, IDENTIFY, g->about, g->got, now);
    } else {
        acknowledge(g, r, g->got, (unsigned)g->total - g->got);
    }
    return true;
}

int gip_sound_ready(GipSound *g, long now)
{
    if (!g->client)
        return 0;
    if (g->step == S_READY)
        return g->client;
    if (g->step == S_WAKING && now - g->t_step >= T_WAKE) {
        const uint8_t on = 0x00;
        const uint8_t volume[8] = { 0x03, 0x04, 100, 50, 100, 0, 0, 0 };
        g->t_step = now;
        if (g->tries++ < WAKE_MOST) {
            say(g, POWER, &on, 1);
        } else {                                /* some never say so, and play all the same */
            say(g, AUDIO, volume, sizeof(volume));
            g->rate = 48000;
            step(g, S_READY, now);
            log_line("xbox headset %d: silent, played to all the same", g->client);
        }
    } else if ((g->step == S_ASKED || g->step == S_FORMAT || g->step == S_NONE) && now - g->t_step >= T_ANSWER) {
        g->t_step = now;
        if (g->tries++ >= ASKED_MOST) {
            log_line("xbox headset %d: no answer at step %d", g->client, g->step);
            step(g, S_GIVEN_UP, now);
        } else if (g->step == S_FORMAT) {
            suggest(g);
        } else {
            g->step = S_ASKED;
            /* the whole of it may be here, and only the end of it lost */
            if (g->total && g->got == g->total) {
                g->total = 0;
                whole(g, IDENTIFY, g->about, g->got, now);
            } else {
                g->total = 0;
                say(g, IDENTIFY, NULL, 0);
            }
        }
    }
    return 0;
}
