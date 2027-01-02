/*
 * Games that ask the DualSense's triggers what state they are in. For Astro Bot's frog
 * gloves it is not enough that L2 is pulled: they strike when the trigger reports that
 * its effect went off. Only a DualSense reports that, a virtual one never does. So in
 * those games the answer is worked out from the effect the game chose and from how far
 * the trigger of the connected controller is pulled.
 *
 * Changes the running game's memory (never its files), in the games listed in
 * trigger_fx.c only. From the main loop.
 */
#ifndef TRIGGER_FX_H
#define TRIGGER_FX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* wanted: a controller of ours is in use. */
void trigger_fx_poll(long now, bool wanted, uint8_t l2, uint8_t r2);
void trigger_fx_load(const char *path); /* the choice, and whether it went well the last time */
void trigger_fx_allow(bool on);
bool trigger_fx_allowed(void);
void trigger_fx_stop(void);
const char *trigger_fx_status(void);    /* "off", "none", "wait", "on", "used", "failed", "blocked" (it or
                                         * the console went down just after it was put in) */
const char *trigger_fx_why(void);

/* In the same games: what they play on the controller's speaker, to sound_speaker_put(). */
void pad_sound_want(bool on);
bool pad_sound_has(void);
void pad_sound_all(bool on);            /* in every game, not only in those the triggers are for */

/* For tests. */
void   trigger_fx_build(uint8_t *out, uint64_t shared, uint64_t set, uint64_t get);
size_t trigger_fx_size(void);
size_t trigger_fx_get_at(void);
size_t trigger_fx_room(const uint8_t *page, size_t n, size_t need);

#endif /* TRIGGER_FX_H */
