/*
 * Xbox One / Series driver (see xbox_one.h).
 */

#include "../../include/controllers/xbox_one.h"
#include "../../include/controllers/gip_sound.h"
#include "../../include/transport/usb.h"
#include "../../include/usb_sound.h"
#include "../bluetooth/util.h"
#include "../../include/extras.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ps5/klog.h>

#define GREETING_STEPS 3

/* Signed 16-bit, Y upwards -> 0..255, Y downwards. */
static uint8_t axis(int16_t v)     { return (uint8_t)(((int)v + 32768) >> 8); }
static uint8_t axis_inv(int16_t v) { return (uint8_t)((32767 - (int)v) >> 8); }

static uint8_t trigger(const uint8_t *p)
{
    unsigned v = p[0] | (p[1] << 8);    /* 0..1023 */
    return v >= 1020 ? 255 : (uint8_t)(v >> 2);
}

/* Power on, authenticate, light the guide button. */
static int greeting(XboxOnePrivate *priv, int step, uint8_t *buf)
{
    static const struct { uint8_t cmd, len, data[3]; } steps[GREETING_STEPS] = {
        { GIP_CMD_POWER, 1, { 0x00 } },
        { GIP_CMD_AUTH,  2, { 0x01, 0x00 } },
        { GIP_CMD_LED,   3, { 0x00, 0x01, 0x14 } },
    };
    buf[0] = steps[step].cmd;
    buf[1] = GIP_OPT_SYSTEM;
    buf[2] = priv->seq++;
    buf[3] = steps[step].len;
    memcpy(&buf[GIP_HEADER_LEN], steps[step].data, steps[step].len);
    return GIP_HEADER_LEN + steps[step].len;
}

static void sound_send(void *ud, const uint8_t *r, int len)
{
    usb_write_report(((Controller *)ud)->fd, r, len);
}

static void sound_way(void *ud)
{
    const UsbDevice *dev = usb_device(((Controller *)ud)->fd);

    if (dev)
        usb_sound_way(dev->name);
}

static int xbox_one_phones(Controller *ctrl, long now, int *rate)
{
    XboxOnePrivate *priv = ctrl->priv;
    int client;

    if (!priv)
        return -1;
    client = gip_sound_ready(&priv->sound, now);
    *rate = priv->sound.rate;
    return client ? client : -1;
}

static int xbox_one_init(Controller *ctrl)
{
    XboxOnePrivate *priv = calloc(1, sizeof(*priv));
    if (!priv) return -1;
    priv->last.left_stick_x  = priv->last.left_stick_y  = 128;
    priv->last.right_stick_x = priv->last.right_stick_y = 128;
    ctrl->priv = priv;
    return 0;
}

static int xbox_one_setup(Controller *ctrl)
{
    uint8_t buf[16];
    for (int step = 0; step < GREETING_STEPS; step++) {
        int len = greeting(ctrl->priv, step, buf);
        int n = usb_write_report(ctrl->fd, buf, len);
        if (n != len)
            klog_printf("[AnyController] xbox one: start-up message %d -> %d\n", step, n);
        usleep(20000);
    }
    return 0;
}

/* A message that asks for this is waited on until it gets it. */
static void acknowledge(Controller *ctrl, const uint8_t *r)
{
    uint8_t ack[GIP_HEADER_LEN + 9] = {
        GIP_CMD_ACK, GIP_OPT_SYSTEM, r[2], 9, 0x00, r[0], r[1], r[3],
    };
    usb_write_report(ctrl->fd, ack, sizeof(ack));
}

/* P1 to P4 of an Elite, or Share. Where they are goes by the message's length, and
 * they press the pad's own buttons while one of its profiles says so (all as in
 * SDL_hidapi_xboxone.c, zlib licence, and Linux's xpad.c). */
static void xbox_one_extras(Controller *ctrl, const uint8_t *r, int len)
{
    static const struct { int size, at, own; } elite[] = { { 29, 28, -1 }, { 34, 14, 15 }, { 46, 18, 19 }, { 47, 14, 20 } };
    static const uint8_t first[4] = { 0x02, 0x08, 0x01, 0x04 }, later[4] = { 0x01, 0x02, 0x04, 0x08 };
    XboxOnePrivate *priv = ctrl->priv;
    const UsbDevice *dev = usb_device(ctrl->fd);
    const uint8_t *d = r + GIP_HEADER_LEN;
    int n = len - GIP_HEADER_LEN, at = -1;
    Extras *e = &priv->last.extras;

    if (!dev) return;
    if (n > r[3] && r[3] < 0x80) n = r[3];
    if (dev->vendor_id == 0x045E && (dev->product_id == 0x02E3 || dev->product_id == 0x0B00)) {
        if (r[0] == GIP_CMD_UNMAPPED) {
            if (n != 17) return;
            priv->unmapped = true;
            e->n = 0;
            for (int i = 0; i < 4 && !d[15]; i++)
                if (d[14] & later[i]) extras_add(e, EXTRA_NAMED + EX_P1 + (uint32_t)i);
            return;
        }
        if (priv->unmapped) return;
        if (n == 46 && priv->asked++ % 250 == 0) {
            uint8_t ask[] = { 0x4D, 0x00, priv->seq++, 0x02, 0x07, 0x00 };
            usb_write_report(ctrl->fd, ask, sizeof(ask));
        }
        for (int k = 0; k < 4; k++) {
            if (elite[k].size != n) continue;
            bool own = elite[k].own < 0 ? memcmp(d, d + 14, 2) != 0 : d[elite[k].own] != 0;
            e->n = 0;
            for (int i = 0; i < 4 && !own; i++)
                if (d[elite[k].at] & (k ? later : first)[i]) extras_add(e, EXTRA_NAMED + EX_P1 + (uint32_t)i);
        }
        return;
    }
    if (r[0] != GIP_CMD_INPUT) return;
    if (n == 44) at = 18;
    else if (dev->vendor_id == 0x045E) at = dev->product_id == 0x0B12 && n >= 15 && n < 44 ? 14 : -1;
    else at = n == 46 ? 28 : n == 60 ? 42 : n >= 32 && n < 44 ? 14 : -1;
    e->n = 0;
    if (at >= 0 && (d[at] & 1)) extras_add(e, EXTRA_NAMED + EX_SHARE);
}

static int xbox_one_parse_input(Controller *ctrl, const uint8_t *r, int len,
                                NormalizedInput *out)
{
    XboxOnePrivate *priv = ctrl->priv;
    NormalizedInput *in = &priv->last;

    if (len < GIP_HEADER_LEN)
        return -1;
    /* What is plugged into it speaks for itself. */
    priv->sound.send = sound_send;
    priv->sound.way = sound_way;
    priv->sound.ud = ctrl;
    if (gip_sound_message(&priv->sound, r, len, now_ms()))
        return -1;
    if (r[1] & GIP_OPT_ACK)
        acknowledge(ctrl, r);

    /* Status: bits 0-1 battery level, bits 2-3 kind (0 = none fitted). */
    if (r[0] == GIP_CMD_STATUS && len > GIP_HEADER_LEN) {
        unsigned s = r[GIP_HEADER_LEN];
        in->has_battery = (s >> 2 & 3) != 0;
        in->battery_level = in->has_battery ? (uint8_t)((s & 3) * 100 / 3) : 0;
        *out = *in;
        return 0;
    }
    if (r[0] == GIP_CMD_GUIDE && len > GIP_HEADER_LEN) {
        in->ps_button = !!(r[GIP_HEADER_LEN] & 0x03);
        *out = *in;
        return 0;
    }
    if (r[0] == GIP_CMD_UNMAPPED) {
        xbox_one_extras(ctrl, r, len);
        *out = *in;
        return priv->unmapped ? 0 : -1;
    }
    if (r[0] != GIP_CMD_INPUT || len < GIP_INPUT_LEN)
        return -1;
    xbox_one_extras(ctrl, r, len);

    const uint8_t *d = r + GIP_HEADER_LEN;
    uint16_t b = (uint16_t)(d[0] | (d[1] << 8));

    in->cross      = !!(b & GIP_A);
    in->circle     = !!(b & GIP_B);
    in->square     = !!(b & GIP_X);
    in->triangle   = !!(b & GIP_Y);
    in->l1         = !!(b & GIP_LB);
    in->r1         = !!(b & GIP_RB);
    in->l3         = !!(b & GIP_LSTICK);
    in->r3         = !!(b & GIP_RSTICK);
    in->dpad_up    = !!(b & GIP_DPAD_UP);
    in->dpad_down  = !!(b & GIP_DPAD_DOWN);
    in->dpad_left  = !!(b & GIP_DPAD_LEFT);
    in->dpad_right = !!(b & GIP_DPAD_RIGHT);
    in->options    = !!(b & GIP_MENU);
    in->create     = !!(b & GIP_VIEW);

    in->l2_analog = trigger(d + 2);
    in->r2_analog = trigger(d + 4);
    in->left_stick_x  = axis(les16(d + 6));
    in->left_stick_y  = axis_inv(les16(d + 8));
    in->right_stick_x = axis(les16(d + 10));
    in->right_stick_y = axis_inv(les16(d + 12));

    *out = *in;
    return 0;
}

/* Only used as the once-a-second keepalive so far; no rumble. */
static int xbox_one_build_output(Controller *ctrl,
                                 uint8_t large_motor, uint8_t small_motor,
                                 uint8_t r, uint8_t g, uint8_t b,
                                 uint8_t *buf, int max_len)
{
    XboxOnePrivate *priv = ctrl->priv;
    (void)large_motor; (void)small_motor; (void)r; (void)g; (void)b;

    unsigned step = ++priv->keepalives % GIP_GREET_EVERY;
    if (step >= GREETING_STEPS || max_len < 16)
        return 0;
    return greeting(priv, (int)step, buf);
}

static void xbox_one_rumble(Controller *ctrl, int port, uint8_t large, uint8_t small)
{
    XboxOnePrivate *priv = ctrl->priv;
    /* all four motors, the triggers' still; 0..100; on until told otherwise */
    uint8_t m[13] = { 0x09, 0x00, priv->seq++, 0x09, 0x00, 0x0F, 0, 0,
                      (uint8_t)(large * 100 / 255), (uint8_t)(small * 100 / 255), 0xFF, 0x00, 0xFF };

    (void)port;
    usb_write_report(ctrl->fd, m, sizeof(m));
}

static void xbox_one_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver xbox_one_driver = {
    .name         = "Xbox Controller",
    .type         = CTRL_TYPE_XBOX_ONE,
    .init         = xbox_one_init,
    .setup        = xbox_one_setup,
    .parse_input  = xbox_one_parse_input,
    .build_output = xbox_one_build_output,
    .rumble       = xbox_one_rumble,
    .phones       = xbox_one_phones,
    .cleanup      = xbox_one_cleanup,
};

const ControllerDriver *xbox_one_get_driver(void)
{
    return &xbox_one_driver;
}
