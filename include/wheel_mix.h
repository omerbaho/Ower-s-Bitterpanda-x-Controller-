/* A racing wheel and a controller played as one. On foot the controller is all there
 * is, and the wheel only lends its buttons. Once the person drives, the wheel steers
 * and its pedals count, while everything else on the controller goes on working.
 *
 * GTA VI says itself when somebody sits in a vehicle. For every other game it is told
 * from what the person does: a pedal, or a clear turn of the wheel, means driving; the
 * left stick held for a moment with the pedals let go of means walking. */
#ifndef WHEEL_MIX_H
#define WHEEL_MIX_H

#include "controller.h"

typedef struct {
    bool     driving;
    bool     menu;
    int      turned_at;         /* the wheel's angle when driving last ended */
    uint64_t stick_us;          /* the stick is held since then, 0: it is not */
    NormalizedInput wheel;
} WheelMix;

void wheel_mix_reset(WheelMix *m, int angle);
/* wheel: its input; pad: the controller's own. angle: how far the wheel is turned, in
 * degrees. known: 1 driving, 0 on foot, -1 the game does not say. */
void wheel_mix_step(WheelMix *m, const NormalizedInput *wheel, const NormalizedInput *pad, int angle,
                    int known, bool menu, uint64_t now_us);
void wheel_mix_apply(const WheelMix *m, NormalizedInput *pad);

#endif
