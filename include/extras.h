/* Buttons a PlayStation pad does not have: M1, paddles, C ... Those held down. */
#ifndef EXTRAS_H
#define EXTRAS_H

#include <stdint.h>

#define EXTRAS_MAX  8
#define EXTRA_NAMED 0x100u      /* below: a button known by its number only (1 to 32); from 0x10000: a HID usage */

/* Two kinds that are taught on the panel (remap.h): a bit of the pad's reports that
 * nothing else reads, and buttons that the pad presses together for it. */
#define EXTRA_RAW   0x20000000u     /* | report << 12 | byte << 4 | bit << 1 | 1 if low when held */
#define EXTRA_CHORD 0x40000000u     /* | the buttons, bit 0 cross to bit 17 touchpad */

enum { EX_M1, EX_M2, EX_M3, EX_M4, EX_C, EX_Z, EX_LM, EX_RM, EX_O, EX_P1, EX_P2, EX_P3, EX_P4, EX_L4, EX_R4, EX_L5,
       EX_R5, EX_L6, EX_R6, EX_L7, EX_R7, EX_L8, EX_R8, EX_M, EX_PL, EX_PR, EX_GL, EX_GR, EX_L_SL, EX_L_SR, EX_R_SL,
       EX_R_SR, EX_FNL, EX_FNR, EX_LB, EX_RB, EX_SHARE, EX_MUTE, EX_N };

typedef struct {
    uint8_t  n;
    uint32_t code[EXTRAS_MAX];
} Extras;

static inline void extras_add(Extras *e, uint32_t code)
{
    if (e->n < EXTRAS_MAX) e->code[e->n++] = code;
}

#endif
