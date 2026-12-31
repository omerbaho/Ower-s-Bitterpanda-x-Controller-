/*
 * Hits, taken from a game's sound: for games that send no vibration of their own.
 * Needs no console. A hit is a sudden rise in the lows (the weight of it) and
 * above them (its crack) at once, measured against how loud this game's rises
 * have been lately: that way the volume does not matter, and the beat of the
 * music stays below the hits that are played over it.
 */

#include "../include/haptics.h"

#define BLOCK     240           /* frames measured in one go: 5 ms at 48 kHz */
#define K_LOW     0.0157f       /* one pole at 120 Hz */
#define K_HP      0.0994f       /* ... at 800 Hz: a drum has less above it than a blow */
#define K_TOP     0.2800f       /* ... at 2.5 kHz */
#define QUIETEST  0.012f        /* a rise smaller than this is none, however quiet the game */

static float root(float v) { return v > 0 ? __builtin_sqrtf(v) : 0; }

static float rise(float now, float *base, float *peak)
{
    float up = now - 1.5f * *base;

    /* The base follows in half a second, down faster than up. */
    *base += (now > *base ? 0.010f : 0.025f) * (now - *base);
    if (up > *peak)
        *peak += 0.5f * (up - *peak);
    else
        *peak *= 0.99977f;      /* halves in 15 s */
    if (*peak < QUIETEST)
        *peak = QUIETEST;
    up /= *peak;
    return up < 0 ? 0 : up > 1 ? 1 : up;
}

void sound_feed(SoundFeel *e, const float *stereo, int frames)
{
    for (int i = 0; i < frames; i++) {
        float x = (stereo[2 * i] + stereo[2 * i + 1]) * 0.5f, mid;

        if (!(x > -4 && x < 4))
            x = 0;
        e->low[0] += K_LOW * (x - e->low[0]);
        e->low[1] += K_LOW * (e->low[0] - e->low[1]);
        e->hp += K_HP * (x - e->hp);
        e->top += K_TOP * (x - e->hp - e->top);
        mid = e->top;
        e->sum[0] += e->low[1] * e->low[1];
        e->sum[1] += mid * mid;
        if (++e->n < BLOCK)
            continue;
        float l = rise(root(e->sum[0] / BLOCK), &e->base[0], &e->peak[0]);
        float m = rise(root(e->sum[1] / BLOCK), &e->base[1], &e->peak[1]);
        float both;

        e->sum[0] = e->sum[1] = 0;
        e->n = 0;
        /* The lows come a little after the crack: each is remembered for some 25 ms. */
        e->held[0] = l > e->held[0] * 0.82f ? l : e->held[0] * 0.82f;
        e->held[1] = m > e->held[1] * 0.82f ? m : e->held[1] * 0.82f;
        both = root(e->held[0] * e->held[1]);
        if (both > SOUND_HIT && both > e->hit)
            e->hit = both;
        if (e->held[1] > SOUND_HIT && e->held[0] > 0.25f && e->held[1] > e->edge)
            e->edge = e->held[1];
    }
}

void sound_drive(SoundFeel *e, int gain_percent, float dt, uint8_t *large, uint8_t *small)
{
    float gain = (float)gain_percent / 100.0f, l, s;

    dt = dt < 1 ? 1 : dt > 50 ? 50 : dt;
    l = e->hit > SOUND_HIT * 0.5f ? (90 + 165 * (e->hit - SOUND_HIT * 0.5f) / (1 - SOUND_HIT * 0.5f)) * gain : 0;
    s = e->edge > SOUND_HIT * 0.5f ? (70 + 185 * (e->edge - SOUND_HIT * 0.5f) / (1 - SOUND_HIT * 0.5f)) * gain : 0;
    *large = (uint8_t)(l > 255 ? 255 : l);
    *small = (uint8_t)(s > 255 ? 255 : s);
    e->hit *= 1 - dt / (110 + dt);
    e->edge *= 1 - dt / (60 + dt);
}
