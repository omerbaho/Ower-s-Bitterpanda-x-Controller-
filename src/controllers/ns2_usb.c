/*
 * Switch 2 Pro Controller on a cable. Four commands to its second interface
 * start the reports (as SDL does it); the reports are the ones ns2_parse reads
 * over Bluetooth, and the motors take output report 2, a block for each side.
 */
#include "../../include/controllers/ns2_usb.h"
#include "../../include/pad_convert.h"
#include "../../include/transport/usb.h"
#include "../bluetooth/profiles.h"

#include <stdlib.h>
#include <string.h>
#include <ps5/klog.h>

typedef struct {
    const pad_profile *profile;
    pad_state          state;
    unsigned           count;
    bool               phones;
    union { uint8_t bytes[PROFILE_CTX_MAX]; uint64_t align; } ctx;
} Ns2;

static int ns2_usb_init(Controller *ctrl)
{
    Ns2 *s = calloc(1, sizeof(*s));

    if (!s) return -1;
    s->profile = profile_find(0x057E, 0x2069);
    if (!s->profile) { free(s); return -1; }
    if (s->profile->setup) s->profile->setup(s->ctx.bytes, 0x057E, 0x2069);
    pad_state_reset(&s->state);
    ctrl->priv = s;
    return 0;
}

static int ns2_usb_setup(Controller *ctrl)
{
    static const uint8_t init[] = { 0x03, 0x91, 0x00, 0x0D, 0x00, 0x08, 0x00, 0x00,
                                    0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t mask[] = { 0x0C, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00 };
    static const uint8_t on[]   = { 0x0C, 0x91, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00 };
    static const uint8_t mode[] = { 0x03, 0x91, 0x00, 0x0A, 0x00, 0x04, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00 };
    const uint8_t *const cmd[] = { init, mask, on, mode };
    const int len[] = { sizeof(init), sizeof(mask), sizeof(on), sizeof(mode) };

    int r = usb_vendor_commands(ctrl->fd, cmd, len, 4);
    klog_printf("[AnyController] switch 2: usb start -> %d\n", r);
    return r;
}

static int ns2_usb_parse(Controller *ctrl, const uint8_t *r, int len, NormalizedInput *out)
{
    Ns2 *s = ctrl->priv;

    if (len < 1 || s->profile->parse(s->ctx.bytes, r, len, &s->state) == PARSE_NONE)
        return -1;
    pad_to_normalized(&s->state, out);
    if (r[0] == 0x09 && len > 14)               /* its jack: 5 and D headphones, 7 and F with a microphone */
        s->phones = (r[14] & 0x05) == 0x05;
    /* Only the whole report (0x05) measures the battery; in the pad's own one
     * the level is just the starting guess, "full". */
    if (r[0] != 0x05)
        out->has_battery = false;
    return 0;
}

static void ns2_usb_motors(Controller *ctrl, int port, uint8_t large, uint8_t small)
{
    Ns2 *s = ctrl->priv;
    uint8_t r[64] = { 0x02 };

    (void)port;
    ns2_rumble_block(large, small, s->count++, r + 1);
    memcpy(r + 17, r + 1, 6);
    usb_write_report(ctrl->fd, r, sizeof(r));
}

static int ns2_usb_phones(Controller *ctrl, long now, int *rate)
{
    const Ns2 *s = ctrl->priv;

    (void)now;
    (void)rate;
    return s && s->phones ? 0 : -1;
}

static void ns2_usb_cleanup(Controller *ctrl)
{
    free(ctrl->priv);
    ctrl->priv = NULL;
}

static const ControllerDriver ns2_usb_driver = {
    .name        = "Switch 2 Pro",
    .type        = CTRL_TYPE_NS2_USB,
    .vendor_id   = 0x057E,
    .product_id  = 0x2069,
    .init        = ns2_usb_init,
    .setup       = ns2_usb_setup,
    .parse_input = ns2_usb_parse,
    .rumble      = ns2_usb_motors,
    .refresh_ms  = 20,
    .phones      = ns2_usb_phones,
    .cleanup     = ns2_usb_cleanup,
};

const ControllerDriver *ns2_usb_get_driver(void) { return &ns2_usb_driver; }
