/*
 * DualShock 3 on its cable. It reports after feature report 0xF4 asks it to,
 * and takes motors and lights as output report 1 (Linux's hid-sony).
 */
#include "../../include/controllers/ds3_usb.h"
#include "../../include/pad_convert.h"
#include "../../include/transport/usb.h"
#include "../bluetooth/profiles.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const pad_profile *profile;
    pad_state          state;
} Ds3;

static void ds3_motors(Controller *ctrl, int port, uint8_t large, uint8_t small)
{
    Ds3 *d = ctrl->priv;
    pad_output o = { 0 };
    uint8_t r[48];

    (void)port;
    o.strong = large;
    o.weak = small;
    o.player = ctrl->slot + 1;
    int len = d->profile->build_output(NULL, &o, r, sizeof(r));
    if (len > 0) {
        r[1] = 0;       /* a Bluetooth byte */
        usb_set_report(ctrl->fd, r[0], r, len);
    }
}

static int ds3_usb_init(Controller *ctrl)
{
    Ds3 *d = calloc(1, sizeof(*d));

    if (!d) return -1;
    d->profile = profile_find(0x054C, 0x0268);
    if (!d->profile) { free(d); return -1; }
    pad_state_reset(&d->state);
    ctrl->priv = d;
    return 0;
}

static int ds3_usb_setup(Controller *ctrl)
{
    static const uint8_t start[4] = { 0x42, 0x0C, 0x00, 0x00 };
    uint8_t r[5] = { 0xF4 };

    memcpy(r + 1, start, sizeof(start));
    usb_set_feature(ctrl->fd, 0xF4, r + 1, sizeof(start));
    ds3_motors(ctrl, 0, 0, 0);      /* the player light */
    return 0;
}

static int ds3_usb_parse(Controller *ctrl, const uint8_t *r, int len, NormalizedInput *out)
{
    Ds3 *d = ctrl->priv;

    if (len < 1 || d->profile->parse(NULL, r, len, &d->state) == PARSE_NONE)
        return -1;
    pad_to_normalized(&d->state, out);
    return 0;
}

static void ds3_usb_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver ds3_usb_driver = {
    .name        = "DualShock 3",
    .type        = CTRL_TYPE_DS3_USB,
    .vendor_id   = 0x054C,
    .product_id  = 0x0268,
    .init        = ds3_usb_init,
    .setup       = ds3_usb_setup,
    .parse_input = ds3_usb_parse,
    .rumble      = ds3_motors,
    .cleanup     = ds3_usb_cleanup,
};

const ControllerDriver *ds3_usb_get_driver(void) { return &ds3_usb_driver; }
