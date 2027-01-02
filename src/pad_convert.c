/*
 * See pad_convert.h.
 */

#include "../include/pad_convert.h"

#include <string.h>

void pad_to_normalized(const pad_state *st, NormalizedInput *out)
{
    uint32_t b = st->buttons;

    memset(out, 0, sizeof(*out));
    out->cross      = !!(b & PAD_CROSS);
    out->circle     = !!(b & PAD_CIRCLE);
    out->square     = !!(b & PAD_SQUARE);
    out->triangle   = !!(b & PAD_TRIANGLE);
    out->l1         = !!(b & PAD_L1);
    out->r1         = !!(b & PAD_R1);
    out->l3         = !!(b & PAD_L3);
    out->r3         = !!(b & PAD_R3);
    out->dpad_up    = !!(b & PAD_UP);
    out->dpad_down  = !!(b & PAD_DOWN);
    out->dpad_left  = !!(b & PAD_LEFT);
    out->dpad_right = !!(b & PAD_RIGHT);
    out->options    = !!(b & PAD_OPTIONS);
    out->create     = !!(b & PAD_CREATE);
    out->ps_button  = !!(b & PAD_PS);
    out->touchpad   = !!(b & PAD_TOUCHPAD);

    out->extras = st->extras;

    out->left_stick_x  = st->lx;
    out->left_stick_y  = st->ly;
    out->right_stick_x = st->rx;
    out->right_stick_y = st->ry;

    /* Pads with digital triggers may only set the button bit. */
    out->l2_analog = (b & PAD_L2) && !st->l2 ? 255 : st->l2;
    out->r2_analog = (b & PAD_R2) && !st->r2 ? 255 : st->r2;

    if (st->has_motion) {
        const float turn = 0.01745329252f / 16.0f, pull = 9.80665f / 8192.0f;

        out->has_motion = true;
        out->gyro_x  = st->gyro[0] * turn;
        out->gyro_y  = st->gyro[1] * turn;
        out->gyro_z  = st->gyro[2] * turn;
        out->accel_x = st->accel[0] * pull;
        out->accel_y = st->accel[1] * pull;
        out->accel_z = st->accel[2] * pull;
    }

    out->battery_level = st->battery_pct;
    out->has_battery   = st->has_battery;
    out->charging      = st->charging;
}
