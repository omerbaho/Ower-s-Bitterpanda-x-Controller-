/* Which button of a controller does what in games, chosen on the panel. Kept
 * per controller: by its place on the panel and its USB ids. */
#ifndef REMAP_H
#define REMAP_H

#include "controller.h"

/* cross circle square triangle l1 r1 l2 r2 l3 r3 up down left right options
 * create ps touchpad, in that order */
#define REMAP_N    18
#define REMAP_NONE 18       /* the button does nothing */

void remap_load(const char *path);
/* The 18 targets of a controller, or NULL while all buttons are their own. */
const uint8_t *remap_get(int slot, uint16_t vid, uint16_t pid);
void remap_set(int slot, uint16_t vid, uint16_t pid, int from, int to);
void remap_reset(int slot, uint16_t vid, uint16_t pid);
/* The extra buttons: each presses the buttons of its mask, bit 0 cross to bit 17
 * touchpad. Kept per model. */
typedef struct { uint32_t code, mask; } ExtraUse;
const char *extras_name(uint32_t code);         /* "" : only its number is known */
void extras_load(const char *path);
bool extras_set(uint16_t vid, uint16_t pid, uint32_t code, uint32_t mask);     /* 0: nothing */
/* Those held are remembered: the panel lists what was seen. */
void extras_note(uint16_t vid, uint16_t pid, const Extras *e);
/* Those a model has, as far as known, was seen with or has a use for. */
int  extras_list(uint16_t vid, uint16_t pid, bool usb, ExtraUse *out, int max);
void extras_apply(uint16_t vid, uint16_t pid, NormalizedInput *in);
/* Buttons the pad's driver does not know. `place`: the pad's on the panel. Every
 * report goes through extras_raw(), which tells whether a taught one changed; then
 * the state read from it through extras_taught(): down has the buttons held (bit 0
 * cross to bit 17 touchpad), and what is returned of them a taught button stands for. */
#define EXTRA_PLACES 16
bool     extras_raw(int place, uint16_t vid, uint16_t pid, const uint8_t *r, int len, bool numbered, long now);
uint32_t extras_taught(int place, uint16_t vid, uint16_t pid, uint32_t down, Extras *e, long now);
void     extras_forget_place(int place);
uint32_t extras_buttons(const NormalizedInput *in);
void     extras_release(NormalizedInput *in, uint32_t buttons);

/* Teaching one: nothing is touched for a moment, then it is pressed three times. */
enum { XT_IDLE, XT_REST, XT_PRESS, XT_FOUND, XT_CHORD, XT_SINGLE, XT_NOTHING };
typedef struct { int place, step, presses; uint32_t code; } ExtraLesson;
void extras_teach(int place, uint16_t vid, uint16_t pid, long now);     /* place -1: no more */
ExtraLesson extras_lesson(long now);
void remap_apply(int slot, uint16_t vid, uint16_t pid, NormalizedInput *in);

#endif
