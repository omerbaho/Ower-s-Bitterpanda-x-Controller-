/*
 * USB HID gamepads (see usb_hid.h).
 */

#include "../../include/sound_out.h"
#include "../../include/usb_sound.h"
#include "../../include/controllers/usb_hid.h"
#include "../../include/pad_convert.h"
#include "../../include/transport/usb.h"
#include "../bluetooth/profiles.h"

#include <stdlib.h>
#include <string.h>
#include <ps5/klog.h>

#define MAP_DIR "/data/anycontroller/maps"

typedef struct {
    const pad_profile *profile;
    pad_state          state;
    bool               loud;
    bool speaker;                       /* ... and its speaker */
    union { uint8_t bytes[PROFILE_CTX_MAX]; uint64_t align; } ctx;
} UsbHidPrivate;

bool usb_hid_is_ds4(uint16_t vid, uint16_t pid)
{
    const pad_profile *p = profile_find(vid, pid);
    return p && strcmp(p->name, "DualShock 4") == 0;
}

static int usb_hid_init(Controller *ctrl)
{
    const UsbDevice *dev = usb_device(ctrl->fd);
    if (!dev) return -1;

    UsbHidPrivate *priv = calloc(1, sizeof(*priv));
    if (!priv) return -1;
    pad_state_reset(&priv->state);

    if (usb_hid_is_ds4(dev->vendor_id, dev->product_id)) {
        priv->profile = profile_find(dev->vendor_id, dev->product_id);
    } else {
        priv->profile = &generic_profile;
        if (!generic_setup(priv->ctx.bytes, dev->report_desc, dev->report_desc_len,
                           dev->vendor_id, dev->product_id, MAP_DIR)) {
            klog_printf("[AnyController] usb hid %04x:%04x: no usable controls\n",
                        dev->vendor_id, dev->product_id);
            free(priv);
            return -1;
        }
    }
    klog_printf("[AnyController] usb hid %04x:%04x: read as %s\n",
                dev->vendor_id, dev->product_id, priv->profile->name);
    ctrl->priv = priv;
    return 0;
}

static bool is_ps2_adapter(const UsbDevice *dev)
{
    return (dev->vendor_id == 0x0079 && dev->product_id == 0x0006) ||
           (dev->vendor_id == 0x0E8F && dev->product_id == 0x0003) ||
           (dev->vendor_id == 0x0810 && dev->product_id == 0x0003);
}

/* Whether the pad's reports are numbered (a Report ID item). */
static bool numbered(const UsbDevice *dev)
{
    for (int i = 0; i < (int)dev->report_desc_len; ) {
        uint8_t item = dev->report_desc[i];
        if (item == 0x85) return true;
        i += 1 + ((item & 3) == 3 ? 4 : item & 3);
    }
    return false;
}

static int usb_hid_parse_input(Controller *ctrl, const uint8_t *r, int len,
                               NormalizedInput *out)
{
    UsbHidPrivate *priv = ctrl->priv;
    if (len < 1 || priv->profile->parse(priv->ctx.bytes, r, len, &priv->state) == PARSE_NONE)
        return -1;
    pad_to_normalized(&priv->state, out);
    /* A PS2 pad has no PS button: Select + Start. */
    const UsbDevice *dev = usb_device(ctrl->fd);
    if (dev && is_ps2_adapter(dev) && out->create && out->options) {
        out->ps_button = true;
        out->create = out->options = false;
    }
    return 0;
}

/*
 * Motors on the cable. The DualShock 4's report; three families of cheap pads
 * and receivers that take their own (Linux's hid-dr, hid-gaff and hid-lgff);
 * and for the rest what the profile knows: the Xbox pads' report 3 and the
 * 8BitDo pads' report 5.
 */
enum { M_NONE, M_DS4, M_DRAGONRISE, M_GREENASIA, M_LOGITECH, M_PANTHERLORD, M_PROFILE };

static int motor_kind(Controller *ctrl)
{
    const UsbDevice *dev = usb_device(ctrl->fd);
    UsbHidPrivate *priv = ctrl->priv;

    if (!dev || !priv) return M_NONE;
    if (usb_hid_is_ds4(dev->vendor_id, dev->product_id)) return M_DS4;
    if (dev->vendor_id == 0x0079 && dev->product_id == 0x0006) return M_DRAGONRISE;
    if (dev->vendor_id == 0x0E8F && (dev->product_id == 0x0003 || dev->product_id == 0x0012))
        return M_GREENASIA;
    if (dev->vendor_id == 0x046D && dev->product_id == 0xC219) return M_LOGITECH;   /* F710, switch at D */
    if (dev->vendor_id == 0x0810 && dev->product_id == 0x0003) return M_PANTHERLORD;
    if (priv->profile == &generic_profile && generic_rumbles(priv->ctx.bytes)) return M_PROFILE;
    return M_NONE;
}

static int usb_hid_rumbles(Controller *ctrl) { return motor_kind(ctrl) != M_NONE; }

/* Over the OUT endpoint, or as a request where the device has none. */
static void send_report(Controller *ctrl, const uint8_t *r, int len)
{
    if (usb_write_report(ctrl->fd, r, len) != len)
        usb_set_report(ctrl->fd, r[0], r, len);
}

static void usb_hid_rumble(Controller *ctrl, int port, uint8_t large, uint8_t small)
{
    UsbHidPrivate *priv = ctrl->priv;
    bool on = large || small;
    uint8_t m[32] = { 0 };

    (void)port;
    switch (motor_kind(ctrl)) {
    case M_DS4:
        m[0] = 0x05; m[1] = 0x01; m[4] = small; m[5] = large;
        send_report(ctrl, m, 32);
        break;
    case M_DRAGONRISE:
    case M_GREENASIA:
        /* these reports have no number: id 0 */
        if (on) {
            m[0] = 0x51;
            m[2] = small == 0x0A ? 0x0B : small;
            m[4] = large;
            if (m[2] == 0xFF) m[2] = 0xFE;
            if (m[4] == 0xFF) m[4] = 0xFE;
            usb_set_report(ctrl->fd, 0, m, 7);
            memset(m, 0, sizeof(m));
            m[0] = 0xFA; m[1] = 0xFE;
            usb_set_report(ctrl->fd, 0, m, 7);
        } else {
            m[0] = 0xF3;
            usb_set_report(ctrl->fd, 0, m, 7);
        }
        break;
    case M_LOGITECH:
        m[0] = 0x42; m[2] = small; m[3] = large;
        usb_set_report(ctrl->fd, 0, m, 7);
        break;
    case M_PANTHERLORD: {
        /* As Twin USB (Linux's hid-pl.c drives both). */
        int id = numbered(usb_device(ctrl->fd)) ? 1 : 0;
        int n = id;
        if (id) m[0] = 1;
        m[n + 2] = large >> 1;
        m[n + 3] = small >> 1;
        usb_set_report(ctrl->fd, id, m, n + 4);
        break;
    }
    case M_PROFILE: {
        pad_output o = { 0 };
        o.strong = large;
        o.weak = small;
        int len = priv->profile->build_output(priv->ctx.bytes, &o, m, sizeof(m));
        if (len > 0) send_report(ctrl, m, len);
        break;
    }
    default:
        break;
    }
}

/* A DualShock 4 says whether something is in its jack, and is turned up once. */
static int usb_hid_phones(Controller *ctrl, long now, int *rate)
{
    const UsbDevice *dev = usb_device(ctrl->fd);
    UsbHidPrivate *priv = ctrl->priv;

    (void)rate;
    if (!dev || !priv || !usb_hid_is_ds4(dev->vendor_id, dev->product_id))
        return -1;
    if (!priv->state.phones) {
        priv->loud = false;
        /* Nothing is plugged in: its own speaker, while there is something for it. */
        if (!sound_out_speaker_plays(now)) {
            return -1;
        }
        if (!priv->speaker) {
            uint8_t m[32] = { 0x05, 0x80 };
            m[22] = 0x4F;
            send_report(ctrl, m, sizeof(m));
            priv->speaker = true;
        }
        return USB_SOUND_SPEAKER;
    }
    priv->speaker = false;
    if (!priv->loud) {
        uint8_t m[32] = { 0x05, 0x30 };         /* only the loudness, left and right */
        m[19] = m[20] = 0x4F;
        send_report(ctrl, m, sizeof(m));
        priv->loud = true;
    }
    return 0;
}

static void usb_hid_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver usb_hid_driver = {
    .name        = "USB gamepad",
    .type        = CTRL_TYPE_GENERIC_HID,
    .init        = usb_hid_init,
    .parse_input = usb_hid_parse_input,
    .rumble      = usb_hid_rumble,
    .rumbles     = usb_hid_rumbles,
    .phones      = usb_hid_phones,
    .cleanup     = usb_hid_cleanup,
};

const ControllerDriver *usb_hid_get_driver(void)
{
    return &usb_hid_driver;
}
