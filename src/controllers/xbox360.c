/*
 * Xbox 360 (XInput) driver — maps 20-byte input messages to NormalizedInput.
 */

#include "../../include/controllers/xbox360.h"
#include "../../include/controllers/vendor_pad.h"
#include "../../include/transport/usb.h"
#include "../bluetooth/util.h"

#include <stdlib.h>
#include <string.h>
#include <ps5/klog.h>

/* XInput sticks are signed 16-bit with Y increasing upwards; PlayStation
 * sticks are 0..255 with Y increasing downwards. */
static uint8_t axis(int16_t v)     { return (uint8_t)(((int)v + 32768) >> 8); }
static uint8_t axis_inv(int16_t v) { return (uint8_t)((32767 - (int)v) >> 8); }

static int xbox360_init(Controller *ctrl)
{
    const UsbDevice *dev = usb_device(ctrl->fd);
    Xbox360Private *priv = calloc(1, sizeof(*priv));

    if (!priv) return -1;
    if (dev && dev->side_fd >= 0) priv->vendor = vendor_kind(dev->vendor_id, dev->product_id);
    ctrl->priv = priv;
    return 0;
}

/* Asks for the maker's own reports: at first, now and then, and when they stop. */
static void ask(Controller *ctrl)
{
    const Xbox360Private *priv = ctrl->priv;
    uint8_t cmd[64];
    int len;

    for (int k = 0; priv && priv->vendor && (len = vendor_command(priv->vendor, k, cmd)) > 0; k++) {
        if (usb_write_side(ctrl->fd, cmd, len) != len)
            klog_printf("[AnyController] xbox360: its own interface took no command\n");
    }
}

/* Player LED command — Windows and Linux xpad send it on connect, and
 * multi-mode dongles use it to decide the host speaks XInput. */
static int xbox360_setup(Controller *ctrl)
{
    uint8_t led[3] = {0x01, 0x03, (uint8_t)(0x06 + (ctrl->slot & 3))};
    int n = usb_write_report(ctrl->fd, led, sizeof(led));
    klog_printf("[AnyController] xbox360: LED command -> %d\n", n);
    ask(ctrl);
    return 0;
}

static int xbox360_parse_input(Controller *ctrl, const uint8_t *r, int len,
                               NormalizedInput *out)
{
    Xbox360Private *priv = ctrl->priv;

    if (priv && priv->vendor && vendor_parse(priv->vendor, r, len, out)) {
        priv->heard = true;
        priv->heard_ms = now_ms();
        return 0;
    }
    if (priv && priv->heard)
        return -1;                      /* the same again, with less */
    if (len < X360_INPUT_LEN || r[0] != X360_MSG_INPUT || r[1] != X360_INPUT_LEN)
        return -1;

    uint16_t b = (uint16_t)r[2] | ((uint16_t)r[3] << 8);
    memset(out, 0, sizeof(*out));

    /* Positional: bottom/right/left/top face buttons */
    out->cross      = !!(b & X360_A);
    out->circle     = !!(b & X360_B);
    out->square     = !!(b & X360_X);
    out->triangle   = !!(b & X360_Y);
    out->l1         = !!(b & X360_LB);
    out->r1         = !!(b & X360_RB);
    out->l3         = !!(b & X360_LSTICK);
    out->r3         = !!(b & X360_RSTICK);
    out->dpad_up    = !!(b & X360_DPAD_UP);
    out->dpad_down  = !!(b & X360_DPAD_DOWN);
    out->dpad_left  = !!(b & X360_DPAD_LEFT);
    out->dpad_right = !!(b & X360_DPAD_RIGHT);
    out->options    = !!(b & X360_START);
    out->create     = !!(b & X360_BACK);
    out->ps_button  = !!(b & X360_GUIDE);

    out->l2_analog = r[4];
    out->r2_analog = r[5];

    out->left_stick_x  = axis(les16(r + 6));
    out->left_stick_y  = axis_inv(les16(r + 8));
    out->right_stick_x = axis(les16(r + 10));
    out->right_stick_y = axis_inv(les16(r + 12));
    return 0;
}

static int xbox360_build_output(Controller *ctrl,
                                uint8_t large_motor, uint8_t small_motor,
                                uint8_t r, uint8_t g, uint8_t b,
                                uint8_t *buf, int max_len)
{
    Xbox360Private *priv = ctrl->priv;

    (void)r; (void)g; (void)b;
    if (max_len < 8) return 0;
    if (priv && priv->vendor) {         /* this comes once a second at least */
        long now = now_ms();
        if (now - priv->heard_ms > 1500)
            priv->heard = false;        /* the Xbox interface again */
        if (now >= priv->ask_ms) {
            priv->ask_ms = now + (priv->heard ? 20000 : 3000);
            ask(ctrl);
        }
    }
    uint8_t rumble[8] = {0x00, 0x08, 0x00, large_motor, small_motor, 0x00, 0x00, 0x00};
    memcpy(buf, rumble, sizeof(rumble));
    return sizeof(rumble);
}

static void xbox360_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver xbox360_driver = {
    .name         = "Xbox 360 Controller",
    .type         = CTRL_TYPE_XBOX_360,
    .vendor_id    = XBOX_VID,
    .product_id   = XBOX360_PID,
    .init         = xbox360_init,
    .setup        = xbox360_setup,
    .parse_input  = xbox360_parse_input,
    .build_output = xbox360_build_output,
    .cleanup      = xbox360_cleanup,
};

const ControllerDriver *xbox360_get_driver(void)
{
    return &xbox360_driver;
}
