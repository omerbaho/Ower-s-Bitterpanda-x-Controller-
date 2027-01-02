/*
 * Vibration in PS5 games. They play it as sound, for the DualSense's two voice
 * coils, and never tell it to a virtual one. But the PS5's audio daemon renders
 * it for each virtual pad just the same; it is read from there and turned into
 * what two motors can do.
 *
 * All of this was found out by octet (sub0x00001, with 77x7's change #15) on
 * firmware 14.40, after cemitoc's OmniPad CE fork had the idea; GPL-3.0. That
 * daemon's memory is only ever read. Where it looks different, nothing is found.
 */
#ifndef HAPTICS_H
#define HAPTICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- the signal (haptic_map.c, needs no console) ---- */

#define HAPTICS_RING   0x20000      /* bytes; also the ring's first word, the second is the write position */
#define HAPTICS_BLOCK  528          /* four device ids, then 32 floats for each, every 5.33 ms */
#define HAPTICS_N      16           /* of which the first 16 are samples, at 6 kHz */
#define HAPTICS_KEEP   6            /* blocks looked at in one go */
#define HAPTICS_TAIL   (HAPTICS_KEEP * HAPTICS_BLOCK)
#define HAPTICS_NONE   0xFFFFFFFFu  /* no device */

typedef struct {
    float body, rough;              /* the effect now: its swing, and what is finer than it */
    float x2, d2;                   /* smoothed squares of signal and slope: their ratio is the pitch */
    float peak;                     /* the last beat's height, fading */
    float slow;                     /* follows body slowly: what rises above it is a hit */
    float large, small;             /* how fast the motors turn by now, 0..1 */
    float tap_left, tap_wait;       /* ms */
} HapticsFeel;

/* The samples of the newest blocks, at most `max`, in the bytes that end at the
 * write position, oldest first. How many, -1 if this is no haptic ring. `lane`:
 * which of a block's four pads. ids: the newest block's. */
int  haptics_blocks(const uint8_t *tail, int len, float *out, int max, int lane, uint32_t ids[4]);
void haptics_feed(HapticsFeel *e, const float s[HAPTICS_N]);
float haptics_pitch(const HapticsFeel *e);      /* Hz, 0 when still */
/* The motors now, `dt` ms after the last time. live: the signal goes on. */
void haptics_drive(HapticsFeel *e, int gain_percent, float dt, bool live, uint8_t *large, uint8_t *small);

/* ---- a game's sound, where it sends no vibration (sound_map.c, needs no console) ---- */

#define SOUND_HIT  0.5f             /* 0..1: how much of the loudest rise lately a hit has to be */

typedef struct {
    float low[2], hp, top;          /* filters */
    float sum[2];                   /* the block being measured: lows, above */
    int   n;
    float base[2], peak[2], held[2];
    float hit, edge;                /* what is felt now, 0..1 */
} SoundFeel;

void sound_feed(SoundFeel *e, const float *stereo, int frames);     /* 48 kHz */
void sound_drive(SoundFeel *e, int gain_percent, float dt, uint8_t *large, uint8_t *small);

/* ---- the console side (haptics.c), for the main loop only ---- */

enum { HAPTICS_OFF, HAPTICS_LIGHT, HAPTICS_NORMAL, HAPTICS_STRONG };

/* A motor's value as the chosen strength has it. */
uint8_t haptics_scale(uint8_t v);

void haptics_load(const char *path);
void haptics_set(int level);
int  haptics_level(void);
/* wanted: there is a pad that vibrates. touched: when one was last used. */
void haptics_poll(long now, bool wanted, long touched);
/* The motors of a virtual pad, 0 and 0 while there is nothing. */
void haptics_get(int slot, uint32_t device, long now, uint8_t *large, uint8_t *small);
/* The game made a pad vibrate the old way: it does send vibration. */
void haptics_own(long now);

/* Where a game sends none, hits are taken from its sound: never, by itself once
 * it has been played for a while without any, or always. */
enum { SOUND_OFF, SOUND_AUTO, SOUND_ALWAYS };
void haptics_set_sound(int mode);
int  haptics_sound_mode(void);
/* What the sound gives now, for pads in use. */
void haptics_sound(long now, uint8_t *large, uint8_t *small);
/* "off", "blocked", "own" (the game sends vibration itself), "learn" (not known
 * yet), "on" (hits come from the sound), "none" (its sound was not found). */
const char *haptics_sound_status(void);
/* ---- what a game plays on the controller's speaker ----
 * The daemon has an output for it as well, among others. choice: as SPEAKER_* in
 * sound_out.h. The speaker's output is silent most of the time while the game itself is
 * not. What it plays goes to sound_speaker_put(). */
void haptics_speaker(long now, bool wanted, int choice, uint32_t device);
size_t haptics_speaker_state(char *out, size_t max);
void haptics_close(void);
/* For the panel: "off", "blocked" (it did not end well last time), "wait" (no
 * signal found yet), "found", "felt" (a game has sent some). */
const char *haptics_status(void);

#endif
