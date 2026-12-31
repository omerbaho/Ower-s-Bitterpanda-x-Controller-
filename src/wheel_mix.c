/* See wheel_mix.h. */
#include "../include/wheel_mix.h"

#include <string.h>

#define PEDAL      30           /* of 255: a foot is on it */
#define TURN_DEG   25           /* this far from where it was: the person has it in hand */
#define STICK      55           /* of 128: walking */
#define WALK_US    350000ULL

static int away(uint8_t v) { return v > 128 ? v - 128 : 128 - v; }

void wheel_mix_reset(WheelMix *m, int angle)
{
    memset(m, 0, sizeof(*m));
    m->turned_at = angle;
    m->wheel.left_stick_x = m->wheel.left_stick_y = 128;
    m->wheel.right_stick_x = m->wheel.right_stick_y = 128;
}

void wheel_mix_step(WheelMix *m, const NormalizedInput *wheel, const NormalizedInput *pad, int angle,
                    int known, bool menu, uint64_t now)
{
    bool pedal = wheel->l2_analog > PEDAL || wheel->r2_analog > PEDAL;
    int turn = angle - m->turned_at;

    m->wheel = *wheel;
    m->menu = menu;
    if (known >= 0) {
        m->driving = known;
        m->turned_at = angle;
        m->stick_us = 0;
        return;
    }
    if (menu)                           /* it goes on as it was afterwards */
        return;
    if (!m->driving) {
        if (pedal || turn > TURN_DEG || turn < -TURN_DEG) {
            m->driving = true;
            m->stick_us = 0;
        }
        return;
    }
    if (pedal || (away(pad->left_stick_x) < STICK && away(pad->left_stick_y) < STICK)) {
        m->stick_us = 0;
    } else if (!m->stick_us) {
        m->stick_us = now ? now : 1;
    } else if (now - m->stick_us >= WALK_US) {
        m->driving = false;
        m->turned_at = angle;
        m->stick_us = 0;
    }
}

void wheel_mix_apply(const WheelMix *m, NormalizedInput *in)
{
    const NormalizedInput *w = &m->wheel;

    in->cross |= w->cross;
    in->circle |= w->circle;
    in->square |= w->square;
    in->triangle |= w->triangle;
    in->l1 |= w->l1;
    in->r1 |= w->r1;
    in->l3 |= w->l3;
    in->r3 |= w->r3;
    in->dpad_up |= w->dpad_up;
    in->dpad_down |= w->dpad_down;
    in->dpad_left |= w->dpad_left;
    in->dpad_right |= w->dpad_right;
    in->options |= w->options;
    in->create |= w->create;
    in->ps_button |= w->ps_button;
    in->touchpad |= w->touchpad;
    if (!m->driving || m->menu)
        return;
    /* A thumb that clearly steers wins over a wheel nobody holds. */
    if (away(in->left_stick_x) <= away(w->left_stick_x) || away(in->left_stick_x) < STICK)
        in->left_stick_x = w->left_stick_x;
    if (w->l2_analog > in->l2_analog)
        in->l2_analog = w->l2_analog;
    if (w->r2_analog > in->r2_analog)
        in->r2_analog = w->r2_analog;
}
