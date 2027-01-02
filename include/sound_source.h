/*
 * The console's sound, for headphones: what Remote Play hears, that is the game and
 * the system's own sounds, 48 kHz stereo. Asked of the PS5's capture service, as
 * FGG-PlayPods, BlueV and HearBridge do it (GPL-3.0). It is read on a thread of its
 * own into a ring; each pair of headphones reads that ring at its own pace.
 */
#ifndef SOUND_SOURCE_H
#define SOUND_SOURCE_H

#include <stdbool.h>
#include <stdint.h>

#define SOUND_RATE 48000

/* From the main loop. wanted: somebody listens. */
void sound_source_poll(long now, bool wanted);
void sound_source_stop(void);
/* "off", "none" (this console has no such service), "wait" (nothing to hear yet:
 * no game or menu gives any), "on". */
const char *sound_source_status(void);

/* ---- for tests, and what the thread does with the samples ---- */
void sound_ring_put(const float *stereo, int frames);

/* What a game plays on the controller's own speaker, found by haptics.c. */
void sound_speaker_put(const float *stereo, int frames, long now);
/* Something could be heard there within the last moments. */
bool sound_speaker_heard(long now);
/* Headphones share the air: what can hardly be heard is left out. */
void sound_speaker_shared(bool on);

/* ---- one listener ---- */

typedef struct {
    uint32_t at;                /* the next frame of the ring */
    uint32_t frac;              /* ... and how far beyond it, of 2^32 */
    uint64_t step;              /* frames of the ring to one of its own, 32.32 */
    int      rate;
    const float *fir;
    uint32_t seen;              /* the ring's end when it last grew, */
    long     seen_ms;           /* ... and when that was */
    unsigned skipped;           /* times it was too far behind */
    const struct SoundRing *from;
} SoundTap;

/* rate: what the headphones play at. Begins with what comes now. */
void sound_tap_open(SoundTap *t, int rate);
/* The same for the speaker's sound, beginning with what came just now. */
void sound_tap_speaker(SoundTap *t, int rate);
/* Frames at its own rate that can be read. */
int  sound_tap_ready(SoundTap *t);
/* More than most_ms behind: goes on keep_ms behind. */
void sound_tap_hurry(SoundTap *t, int most_ms, int keep_ms);
/* Whether the source has given nothing for that long. */
bool sound_tap_idle(SoundTap *t, long now, int ms);
/* `frames` pairs, silence where there are none, `gain` applied, never beyond -1..1.
 * How many were there. */
int  sound_tap_read(SoundTap *t, float *stereo, int frames, float gain);

#endif
