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
void remap_apply(int slot, uint16_t vid, uint16_t pid, NormalizedInput *in);

#endif
