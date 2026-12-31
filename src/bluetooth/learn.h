/* Learning a generic pad's buttons from the person who holds it: one control
 * after another is asked for, and what the pad then sends becomes its mapping.
 * Pure logic, without the pad's link or the page. */
#ifndef PH_LEARN_H
#define PH_LEARN_H

#include "profiles.h"

enum { LEARN_OFF, LEARN_RELEASE, LEARN_PRESS, LEARN_DONE };

#define LEARN_STEPS 21

typedef struct {
    int state;                      /* LEARN_* */
    int step;                       /* 0 .. LEARN_STEPS - 1 */
    int used;                       /* step whose control was pressed again, -1: none */
    generic_map map;                /* as learnt so far */
    generic_raw rest;               /* what it sends with nothing pressed */
    int have_rest;

    generic_raw last;
    long changed_at, asked_at, touched_at;
    /* While a press is looked at: what moved most. */
    long hit_at;
    uint32_t hit_buttons;
    uint32_t hit_keys;
    uint8_t hit_dev[GENERIC_AXES], hit_up[GENERIC_AXES];
    int8_t hit_hat;
    /* What the steps so far used: step + 1. */
    uint8_t by_button[GENERIC_BUTTONS], by_axis[GENERIC_AXES], by_key[GENERIC_KEYS], by_hat;
    /* To go back. */
    struct { generic_map map; uint8_t by_button[GENERIC_BUTTONS], by_axis[GENERIC_AXES], by_key[GENERIC_KEYS], by_hat; }
        before[LEARN_STEPS];
    uint8_t jumped[LEARN_STEPS];    /* the step before this one, + 1 */
} learn_t;

void learn_start(learn_t *w, const generic_map *map, long now);
/* What the pad sends now: with every report, and now and then without one. */
void learn_feed(learn_t *w, const generic_raw *raw, long now);
void learn_skip(learn_t *w, long now);
void learn_back(learn_t *w, long now);
/* "cross", "lx", ...: the control that is asked for. */
const char *learn_step_name(int step);

#endif
