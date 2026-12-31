/*
 * DualSense haptics as two motors feel them (see haptics.h). From octet's
 * src/hapticmap.c (sub0x00001 and 77x7, GPL-3.0), which was tuned against
 * recordings from a console; its settings are fixed here, apart from the gain.
 */

#include "../include/haptics.h"

#include <string.h>

#define RATE       6000.0f
#define STEP       0.092f       /* radians a sample at the usual ~90 Hz */
#define GATE       0.006f       /* weaker effects are left out */
#define PULSE      0.7f         /* how deep the dips between beats are cut */
#define PUNCH      0.8f         /* how far the motors are driven ahead of their inertia */
#define MIN_DRIVE  35.0f        /* 0..255: where a motor just begins to turn */

static float root(float v) { return v > 0 ? __builtin_sqrtf(v) : 0; }

/* Four ids, then for each 16 samples, one value more, zeros. That and the ids
 * tell a haptic ring from the others. */
static bool is_block(const uint8_t *p, uint32_t ids[4])
{
    static const uint8_t zero[15 * 4];
    bool any = false;

    memcpy(ids, p, 16);
    for (int k = 0; k < 4; k++) {
        const uint8_t *q = p + 16 + k * 128;
        float s[HAPTICS_N];

        if (ids[k] == HAPTICS_NONE)
            continue;
        if (!ids[k] || ids[k] >= 0x01000000u || memcmp(q + 17 * 4, zero, sizeof(zero)) != 0)
            return false;
        memcpy(s, q, sizeof(s));
        for (int i = 0; i < HAPTICS_N; i++)
            if (!(s[i] > -8.0f && s[i] < 8.0f))
                return false;
        any = true;
    }
    return any;
}

int haptics_blocks(const uint8_t *tail, int len, float *out, int max, int lane, uint32_t ids[4])
{
    uint32_t id[4];
    int n = 0;

    /* The newest block ends at the write position. */
    for (int at = len - HAPTICS_BLOCK; at >= 0 && n < max && is_block(tail + at, id); at -= HAPTICS_BLOCK) {
        if (!n)
            memcpy(ids, id, sizeof(id));
        if (id[lane] != ids[lane])
            break;
        memcpy(out + (max - 1 - n) * HAPTICS_N, tail + at + 16 + lane * 128, HAPTICS_N * sizeof(*out));
        n++;
    }
    if (!n)
        return -1;
    memmove(out, out + (max - n) * HAPTICS_N, (size_t)(n * HAPTICS_N) * sizeof(*out));
    return n;
}

/* A block holds only about half of its 5.33 ms, so blocks do not join up: each
 * is measured by itself. */
void haptics_feed(HapticsFeel *e, const float s[HAPTICS_N])
{
    /* As a parabola m + b x + c x2, x = -7.5..7.5; what it misses is texture. */
    float m = 0, b = 0, c = 0, body = 0, rest = 0, x2 = 0, d2 = 0;

    for (int i = 0; i < HAPTICS_N; i++)
        m += s[i] / HAPTICS_N;
    for (int i = 0; i < HAPTICS_N; i++) {
        float x = (float)i - 7.5f;
        b += s[i] * x / 340.0f;
        c += s[i] * (x * x - 21.25f) / 5712.0f;
    }
    for (int i = 0; i < HAPTICS_N; i++) {
        float x = (float)i - 7.5f, fit = m + b * x + c * (x * x - 21.25f), d = (b + 2 * c * x) / STEP;
        body += (fit * fit + d * d) / HAPTICS_N;    /* the swing's full height, wherever in it the block falls */
        rest += (s[i] - fit) * (s[i] - fit) / HAPTICS_N;
        x2 += s[i] * s[i] / HAPTICS_N;
        if (i)
            d2 += (s[i] - s[i - 1]) * (s[i] - s[i - 1]) / (HAPTICS_N - 1);
    }
    e->x2 += 0.25f * (x2 - e->x2);
    e->d2 += 0.25f * (d2 - e->d2);
    body = root(body);
    rest = 1.41f * root(rest);
    e->body = body > e->body ? body : e->body + 0.35f * (body - e->body);
    e->rough = rest > e->rough ? rest : e->rough + 0.45f * (rest - e->rough);
    e->slow += 0.06f * (e->body - e->slow);
    e->peak = e->body > e->peak ? e->body : e->peak * 0.96f;    /* halves in 90 ms */
}

float haptics_pitch(const HapticsFeel *e)
{
    return e->x2 > 1e-7f ? root(e->d2 / e->x2) * RATE / 6.2832f : 0;
}

/* The small motor's share: none up to 70 Hz, most from 190 Hz. Never all: a sharp
 * hit still needs the large one's weight. */
static float small_share(float hz)
{
    float k = (hz - 70.0f) / 120.0f;

    return k < 0 ? 0 : 0.8f * (k > 1 ? 1 : k * k * (3 - 2 * k));
}

/* A motor's force grows with the square of its speed, the DualSense's with the
 * signal; and its soft effects are felt better than a slow motor's: lifted. */
static float speed_for(float a, float gain)
{
    float v = root(a * 1.2f * gain);

    v = v * (1.35f - 0.35f * v);
    return v > 1 ? 1 : v;
}

static uint8_t motor(float *speed, float want, float up, float down, float dt)
{
    float tau = want > *speed ? up : down, u;

    /* What brings it to that speed by the next time: more than asked at first,
     * nothing while it is still too fast. */
    u = *speed + (want - *speed) * tau / dt;
    u = want + (u - want) * PUNCH;
    if (want > 0.75f * *speed && u < 0.6f * want)
        u = 0.6f * want;            /* the power is cut for a real end, not for a ripple */
    u = want <= 0 || u < 0 ? 0 : u > 1 ? 1 : u;
    *speed += (u - *speed) * (dt / (tau + dt));
    return u < 0.02f ? 0 : (uint8_t)(MIN_DRIVE + (255.0f - MIN_DRIVE) * u + 0.5f);
}

/* Soft texture: short taps of the small motor, too short to spin it up, each a
 * small kick; the stronger and higher the effect, the closer together. */
static bool tap(HapticsFeel *e, float dt)
{
    float hz = haptics_pitch(e), every;

    e->tap_left -= dt;
    e->tap_wait -= dt;
    if (e->tap_left > 0)
        return true;
    if (e->tap_wait > 0)
        return false;
    every = 2500.0f / (hz < 60 ? 60 : hz > 250 ? 250 : hz);
    every *= 1.6f - 6.0f * (e->body > 0.1f ? 0.1f : e->body);
    e->tap_left = 8;
    e->tap_wait = every < 2 * dt ? 2 * dt : every < 20 ? 20 : every;
    return true;
}

void haptics_drive(HapticsFeel *e, int gain_percent, float dt, bool live, uint8_t *large, uint8_t *small)
{
    float l = 0, s = 0, gain = (float)gain_percent / 100.0f, hit = e->body - 1.5f * e->slow;

    dt = dt < 1 ? 1 : dt > 30 ? 30 : dt;
    if (e->body < 0.2f * e->peak)
        live = false;               /* the tail of a hit: let it end */
    if (live) {
        float a = e->body - GATE * 0.5f, k = small_share(haptics_pitch(e)), v;
        /* A motor blurs quick beats together: what lies under the last one is pushed down. */
        a *= 1 - PULSE * (1 - (e->peak > 0 ? e->body / e->peak : 1));
        if (e->body > GATE) {
            l = speed_for(a * (1 - k), gain);
            s = speed_for(a * k, gain);
        }
        if (e->rough * 2 > GATE && (v = speed_for(e->rough * 2, gain)) > s)
            s = v;
        if (hit > GATE && (v = speed_for(hit * 0.6f, gain)) > s)
            s = v;                  /* the edge of a hit */
    }
    *large = motor(&e->large, l, 45, 70, dt);
    *small = motor(&e->small, s, 25, 40, dt);
    if (live && e->body > GATE && e->peak < 0.12f && hit <= GATE) {
        float v = 110 + 140 * (0.3f + 7 * e->body) * (gain < 1 ? gain : 1);
        *small = tap(e, dt) ? (uint8_t)(v > 255 ? 255 : v) : 0;
    } else {
        e->tap_left = 0;
    }
}
