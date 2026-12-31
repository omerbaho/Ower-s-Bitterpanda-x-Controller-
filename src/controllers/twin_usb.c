/*
 * "Twin USB Joystick" (0810:0001): two PlayStation pad sockets on one plug. Each
 * input report is 8 bytes and says by its number which socket it is from:
 * id, right Y, right X, left X, left Y, hat and buttons 1-4, buttons 5-12, -.
 * The motors are an output report of the same number: strong and weak, 0..127
 * (Linux's hid-pl.c).
 *
 * Its D-pad and left stick are tied: with the pad's analog light off the D-pad
 * arrives as the stick pushed all the way, and some firmwares send both at once.
 * A game must not get one press as two.
 */

#include "../../include/controllers/twin_usb.h"
#include "../../include/transport/usb.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    bool    analog;             /* the stick has been seen between its ends */
    uint8_t jumps, x, y;
} Port;

typedef struct { Port port[2]; } Twin;

static bool ends(uint8_t v)   { return v <= 1 || v >= 254; }
static bool middle(uint8_t v) { return v >= 126 && v <= 129; }

static int twin_init(Controller *ctrl)
{
    Twin *t = calloc(1, sizeof(*t));

    if (!t)
        return -1;
    t->port[0].x = t->port[0].y = t->port[1].x = t->port[1].y = 128;
    ctrl->priv = t;
    return 0;
}

static int twin_parse(Controller *ctrl, const uint8_t *r, int len, NormalizedInput *out)
{
    static const uint8_t hats[8] = { 1, 1 | 2, 2, 2 | 4, 4, 4 | 8, 8, 8 | 1 };  /* up right down left */
    Twin *t = ctrl->priv;
    Port *p;
    uint8_t x, y, dpad;

    if (len < 7 || r[0] < 1 || r[0] > 2)
        return -1;
    p = &t->port[r[0] - 1];
    memset(out, 0, sizeof(*out));
    out->port = (uint8_t)(r[0] - 1);
    x = r[3];
    y = r[4];
    dpad = (r[5] & 0x0F) < 8 ? hats[r[5] & 0x0F] : 0;

    if (!(ends(x) || middle(x)) || !(ends(y) || middle(y))) {
        p->analog = true;
        p->jumps = 0;
    } else if (((ends(x) && middle(p->x)) || (ends(y) && middle(p->y))) && p->jumps < 4 && ++p->jumps == 4) {
        p->analog = false;      /* four times straight to the end: the light went off */
    }
    p->x = x;
    p->y = y;

    if (!p->analog) {
        dpad |= (y <= 1 ? 1 : 0) | (x >= 254 ? 2 : 0) | (y >= 254 ? 4 : 0) | (x <= 1 ? 8 : 0);
        x = y = 128;
    } else if (dpad && (ends(x) || middle(x)) && (ends(y) || middle(y))) {
        /* The same press, sent as both? */
        bool mirrored = (x >= 254) == !!(dpad & 2) && (x <= 1) == !!(dpad & 8) &&
                        (y >= 254) == !!(dpad & 4) && (y <= 1) == !!(dpad & 1);
        if (mirrored)
            x = y = 128;
    }

    out->dpad_up    = !!(dpad & 1);
    out->dpad_right = !!(dpad & 2);
    out->dpad_down  = !!(dpad & 4);
    out->dpad_left  = !!(dpad & 8);
    out->left_stick_x  = x;
    out->left_stick_y  = y;
    out->right_stick_x = r[2];
    out->right_stick_y = r[1];

    out->triangle = !!(r[5] & 0x10);
    out->circle   = !!(r[5] & 0x20);
    out->cross    = !!(r[5] & 0x40);
    out->square   = !!(r[5] & 0x80);
    out->l2_analog = r[6] & 0x01 ? 255 : 0;
    out->r2_analog = r[6] & 0x02 ? 255 : 0;
    out->l1      = !!(r[6] & 0x04);
    out->r1      = !!(r[6] & 0x08);
    out->create  = !!(r[6] & 0x10);
    out->options = !!(r[6] & 0x20);
    out->l3      = !!(r[6] & 0x40);
    out->r3      = !!(r[6] & 0x80);
    out->ps_button = out->create && out->options;   /* it has none: Select + Start */
    if (out->ps_button)
        out->create = out->options = false;
    return 0;
}

static void twin_rumble(Controller *ctrl, int port, uint8_t large, uint8_t small)
{
    uint8_t report[5] = { (uint8_t)(port + 1), 0, 0, (uint8_t)(large >> 1), (uint8_t)(small >> 1) };

    usb_set_report(ctrl->fd, report[0], report, sizeof(report));
}

static void twin_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver twin_driver = {
    .name        = "Twin USB",
    .type        = CTRL_TYPE_GENERIC_HID,
    .vendor_id   = 0x0810,
    .product_id  = 0x0001,
    .init        = twin_init,
    .parse_input = twin_parse,
    .rumble      = twin_rumble,
    .cleanup     = twin_cleanup,
    .ports       = 2,
    .report_len  = 8,
};

const ControllerDriver *twin_usb_get_driver(void)
{
    return &twin_driver;
}
