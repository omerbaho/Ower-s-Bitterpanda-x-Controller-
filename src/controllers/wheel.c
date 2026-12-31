/*
 * Racing wheels (see wheel.h). Reports and commands: hub/kbm_wheel.c, wheel_hid.c.
 */

#include "../../include/controllers/wheel.h"
#include "../../include/inputs.h"
#include "../../include/transport/usb.h"
#include "../bluetooth/log.h"
#include "../bluetooth/util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ps5/klog.h>

typedef struct {
    KbmWheelId id;
    uint16_t   vid, pid;
    int        inverted;        /* pedals read their most when released; -1: not known yet */
    int        spring;          /* as last sent */
    bool       sticks;          /* PlayStation mode: it steers with the ordinary stick */
    WheelHid   hid, untaught;
} Wheel;

/* The wheel in use, for the panel: there is only ever one worth showing. */
static struct {
    Wheel      *w;
    KbmWheelRaw raw;
    char        with[32];
    bool        driving;
    int         angle;
} now;

static char       file[128];
static WheelLearn lesson;
static bool       teaching;
static long       taught_ms;        /* when the last lesson ended well */
static int        tm_next = -1;     /* see wheel_tm_switch() */

/* ---- what was taught ----------------------------------------------------- */

#define KEPT 8
#define LINE 240

void wheel_load(const char *path) { snprintf(file, sizeof(file), "%s", path); }

static bool line_is(const char *line, const Wheel *w)
{
    unsigned vid, pid;

    return sscanf(line, "%4x %4x", &vid, &pid) == 2 && vid == w->vid && pid == w->pid;
}

static void recall(Wheel *w)
{
    char line[LINE];
    FILE *f = fopen(file, "r");

    while (f && fgets(line, sizeof(line), f))
        if (line_is(line, w) && strlen(line) > 10) {
            if (!wheel_hid_load(&w->hid, line + 9))
                log_line("wheel: what was taught does not fit this one any more");
            break;
        }
    if (f)
        fclose(f);
}

/* made: NULL to forget. */
static void keep(const Wheel *w, const WheelHid *made)
{
    static char lines[KEPT][LINE];
    int n = 0;
    FILE *f = fopen(file, "r");

    while (f && n < KEPT - 1 && fgets(lines[n], LINE, f))
        n += !line_is(lines[n], w);
    if (f)
        fclose(f);
    if (!(f = fopen(file, "w")))
        return;
    if (made) {
        char text[LINE];
        wheel_hid_save(made, text, sizeof(text));
        fprintf(f, "%04x %04x%s\n", w->vid, w->pid, text);
    }
    for (int i = 0; i < n; i++)
        fwrite(lines[i], 1, strlen(lines[i]), f);
    fclose(f);
}

/* ---- the panel ----------------------------------------------------------- */

bool wheel_teaching(void) { return teaching; }
int  wheel_angle(void)    { return now.w ? now.angle : 0; }

void wheel_plays_with(const char *pad, bool driving)
{
    snprintf(now.with, sizeof(now.with), "%s", pad);
    now.driving = driving;
}

bool wheel_command(const char *what)
{
    Wheel *w = now.w;
    long t = now_ms();

    if (!w || w->id.mode != WHEEL_HID)
        return false;
    if (strcmp(what, "teach") == 0) {
        wheel_learn_start(&lesson, &w->hid, t);
        teaching = true;
        taught_ms = 0;
    } else if (strcmp(what, "skip") == 0 && teaching) {
        wheel_learn_skip(&lesson, &w->hid, t);
    } else if (strcmp(what, "back") == 0 && teaching) {
        wheel_learn_back(&lesson, &w->hid, t);
    } else if (strcmp(what, "leave") == 0) {
        teaching = false;
    } else if (strcmp(what, "forget") == 0) {
        teaching = false;
        keep(w, NULL);
        memcpy(w->hid.role, w->untaught.role, sizeof(w->hid.role));
        memcpy(w->hid.does, w->untaught.does, sizeof(w->hid.does));
        w->hid.sure = w->untaught.sure;
        w->hid.taught = false;
        w->hid.seen = 0;                /* where its pedals rest is looked at again */
    } else {
        return false;
    }
    return true;
}

size_t wheel_state(char *out, size_t max)
{
    const Wheel *w = now.w;
    int n;

    if (!w)
        return 0;
    if (taught_ms && now_ms() - taught_ms > 9000)
        taught_ms = 0;
    n = snprintf(out, max, ",\"wheel\":{\"name\":\"%s\",\"angle\":%d,\"gas\":%d,\"brake\":%d,\"clutch\":%d,\"with\":\"%s\","
                 "\"driving\":%d,\"can\":%d,\"sure\":%d,\"taught\":%d,\"done\":%d", w->hid.name, now.angle, now.raw.gas / 656,
                 now.raw.brake / 656, now.raw.clutch / 656, now.with, now.driving, w->id.mode == WHEEL_HID,
                 w->id.mode != WHEEL_HID || w->hid.sure, w->hid.taught, taught_ms != 0);
    if (n > 0 && (size_t)n < max && teaching)
        n += snprintf(out + n, max - (size_t)n, ",\"step\":\"%s\",\"n\":%d,\"of\":%d,\"release\":%d", wheel_learn_name(lesson.step),
                      lesson.step, WL_STEPS, lesson.release);
    if (n > 0 && (size_t)n < max)
        n += snprintf(out + n, max - (size_t)n, "}");
    return n > 0 && (size_t)n < max ? (size_t)n : 0;
}

/* ---- the driver ---------------------------------------------------------- */

bool wheel_identify(uint16_t vid, uint16_t pid, uint16_t bcd, const char *product, bool xbox,
                    const uint8_t *desc, int len, KbmWheelId *out)
{
    if (kbm_wheel_identify(vid, pid, bcd, product, xbox, out) && out->mode != KBM_WHEEL_CAPTURE)
        return true;
    return wheel_hid_identify(vid, pid, bcd, product, xbox, desc, len, out);
}

static int wheel_init(Controller *ctrl)
{
    const UsbDevice *dev = usb_device(ctrl->fd);
    Wheel *w;

    if (!dev || !dev->wheel.mode || !(w = calloc(1, sizeof(*w))))
        return -1;
    w->id = dev->wheel;
    w->vid = dev->vendor_id;
    w->pid = dev->product_id;
    w->inverted = w->spring = -1;
    if (w->id.mode == WHEEL_HID) {
        if (!wheel_hid_setup(&w->hid, w->vid, w->pid, dev->product, dev->report_desc, dev->report_desc_len)) {
            free(w);
            return -1;
        }
        w->untaught = w->hid;
        recall(w);
    } else {
        const char *name = w->id.mode < 100 ? kbm_wheel_name(&w->id) : wheel_hid_name(w->vid, w->pid);
        snprintf(w->hid.name, sizeof(w->hid.name), "%s", name && name[0] ? name : dev->product[0] ? dev->product : "Direksiyon");
    }
    for (char *c = w->hid.name; *c; c++)        /* it goes into JSON */
        if (*c < ' ' || *c == '"' || *c == '\\')
            *c = ' ';
    ctrl->priv = w;
    return 0;
}

/* Two reports fit in the queue; the rest wait for a moment. */
static bool tell(Controller *ctrl, const uint8_t *b, int n)
{
    for (int i = 0; i < 20; i++) {
        if (usb_write_report(ctrl->fd, b, n) == n)
            return true;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return false;               /* it is gone */
        usleep(1000);
    }
    return false;
}

/* One of Logitech's seven-byte commands; in PlayStation mode they have a number. */
static bool logitech(Controller *ctrl, int id, const uint8_t cmd[7])
{
    uint8_t b[8];
    int n = 0;

    if (id)
        b[n++] = (uint8_t)id;
    memcpy(b + n, cmd, 7);
    n += 7;
    return tell(ctrl, b, n);
}

/* The same commands for all of them, as long as the wheel's mode wants them. */
static void thrustmaster(Controller *ctrl, const uint8_t cmd[KBM_TM_CMD_LEN])
{
    const Wheel *w = ctrl->priv;
    uint8_t b[64] = { 0 };

    memcpy(b, cmd, KBM_TM_CMD_LEN);
    tell(ctrl, b, w->id.ffb == WHEEL_FFB_TM_PC ? 64 : KBM_TM_CMD_LEN);
}

/* The centering spring, 0: none. */
static void send_spring(Controller *ctrl, int pct)
{
    Wheel *w = ctrl->priv;
    int v = pct * 0xFFFF / 100;

    switch (w->id.ffb) {
    case KBM_FFB_LOGI:
    case WHEEL_FFB_DFP:
    case WHEEL_FFB_LOGI_FIX: {
        uint8_t c[2][7];
        int n = kbm_wheel_cmd_spring(c, pct);
        for (int i = 0; i < n; i++)
            logitech(ctrl, w->id.mode == KBM_WHEEL_PS ? 0x30 : 0, c[i]);
        break;
    }
    case KBM_FFB_TM:
    case WHEEL_FFB_TM_PC: {
        uint8_t c[2][KBM_TM_CMD_LEN];
        kbm_wheel_tm_spring(c, pct);
        for (int i = 0; i < 2; i++)
            thrustmaster(ctrl, c[i]);
        break;
    }
    case WHEEL_FFB_T150: {
        const uint8_t on[4] = { 0x40, 0x04, 1, 0 }, how[4] = { 0x40, 0x03, (uint8_t)v, (uint8_t)(v >> 8) };
        tell(ctrl, on, 4);
        tell(ctrl, how, 4);
        break;
    }
    default:
        break;
    }
}

/* The wheel itself is set to all it can turn. */
static void send_range(Controller *ctrl)
{
    Wheel *w = ctrl->priv;

    switch (w->id.ffb) {
    case KBM_FFB_LOGI: {
        uint8_t c[7];
        kbm_wheel_cmd_range(c, w->id.max_deg);
        logitech(ctrl, w->id.mode == KBM_WHEEL_PS ? 0x30 : 0, c);
        break;
    }
    case WHEEL_FFB_DFP: {
        static const uint8_t c[2][7] = { { 0xF8, 0x03 }, { 0x81, 0x0B } };      /* 900 degrees */
        logitech(ctrl, 0, c[0]);
        logitech(ctrl, 0, c[1]);
        break;
    }
    case KBM_FFB_TM:
    case WHEEL_FFB_TM_PC: {
        uint8_t c[KBM_TM_CMD_LEN];
        kbm_wheel_tm_open(c, 1);
        thrustmaster(ctrl, c);
        kbm_wheel_tm_gain(c, 100);
        thrustmaster(ctrl, c);
        kbm_wheel_tm_range(c, w->id.max_deg);
        thrustmaster(ctrl, c);
        break;
    }
    case WHEEL_FFB_T150: {
        static const uint8_t c[3][4] = { { 0x42, 0x04 }, { 0x42, 0x05 }, { 0x40, 0x11, 0xFF, 0xFF } };
        tell(ctrl, c[0], 2);
        tell(ctrl, c[1], 2);
        tell(ctrl, c[2], 4);
        break;
    }
    default:
        break;
    }
}

/* False: nothing to be sent; it is not brought into its own mode. */
static bool change_mode(Controller *ctrl)
{
    Wheel *w = ctrl->priv;
    uint8_t c[2][7];
    int id = 0, n = 0;

    if (w->id.mode == WHEEL_TO_TM) {
        uint8_t answer[16] = { 0 };
        int len = w->pid == 0xB65D ? usb_vendor_request(ctrl->fd, true, 73, 0, answer, sizeof(answer)) : 0;
        int to = wheel_tm_switch(w->pid, answer, len, tm_next);
        tm_next = w->pid == 0xB664 ? 4 : w->pid == 0xB67E ? 7 : -1;
        log_line("wheel %04x:%04x: model %02x%02x, told to change (%d)", w->vid, w->pid, answer[7], answer[6], to);
        if (to < 0)
            return false;
        /* It leaves before it answers. */
        usb_vendor_request(ctrl->fd, false, 83, to, NULL, 0);
        return true;
    }
    if (w->id.mode == WHEEL_TO_LOGI_HID) {
        static const uint8_t magic[5] = { 0x0F, 0x00, 0x01, 0x01, 0x42 };       /* as Linux's xpad had it */
        return tell(ctrl, magic, sizeof(magic));
    }
    if (w->id.mode == WHEEL_TO_LOGI_OWN) {
        const UsbDevice *dev = usb_device(ctrl->fd);
        n = dev ? wheel_cmd_logi_own(dev->bcd, c) : 0;
    } else {
        n = kbm_wheel_cmd_native_switch(&w->id, c, &id);
    }
    for (int i = 0; i < n; i++)
        logitech(ctrl, id, c[i]);
    return n > 0;
}

static int wheel_setup(Controller *ctrl)
{
    Wheel *w = ctrl->priv;

    if (wheel_changes(w->id.mode)) {
        change_mode(ctrl);
        usleep(20000);
        klog_printf("[AnyController] wheel: told to change to its own mode\n");
        return -1;                      /* it comes back as another device */
    }
    send_range(ctrl);
    now.w = w;
    memset(&now.raw, 0, sizeof(now.raw));
    now.raw.steer = 32768;
    teaching = false;
    log_line("wheel %04x:%04x: %s, %d degrees%s", w->vid, w->pid, w->hid.name, w->id.max_deg,
             w->id.mode != WHEEL_HID ? "" : w->hid.taught ? ", as taught" : w->hid.sure ? "" : ", its pedals are a guess");
    return 0;
}

/* Another wheel in PlayStation mode: the places Sony has for a wheel's controls, or
 * while nothing comes there, those of a DualShock 4. */
static bool licensed(Wheel *w, const uint8_t *r, int len, KbmWheelRaw *raw)
{
    if (!kbm_wheel_parse(KBM_WHEEL_PS, r, (size_t)len, 0, raw))
        return false;
    bool there = r[43] | r[44] | r[45] | r[46] | r[47] | r[48];
    if (there)
        w->sticks = false;
    else if (r[1] < 0x60 || r[1] > 0xA0 || r[8] > 0x20 || r[9] > 0x20)
        w->sticks = true;
    if (w->sticks || !there) {
        raw->steer = (uint16_t)(r[1] * 257);
        raw->brake = (uint16_t)(r[8] * 257);
        raw->gas = (uint16_t)(r[9] * 257);
        raw->clutch = 0;
        raw->gear = raw->dial = 0;
        raw->buttons &= ~(KBM_BTN_L2 | KBM_BTN_R2);
        return true;
    }
    if (w->inverted < 0)
        w->inverted = kbm_wheel_guess_inverted(KBM_WHEEL_PS, r, (size_t)len);
    return kbm_wheel_parse(KBM_WHEEL_PS, r, (size_t)len, w->inverted, raw);
}

static bool wheel_read(Wheel *w, const uint8_t *r, int len, KbmWheelRaw *raw)
{
    if (len < 1)
        return false;
    if (w->id.mode == WHEEL_HID) {
        if (!wheel_hid_feed(&w->hid, r, len))
            return false;
        wheel_hid_raw(&w->hid, raw);
        return true;
    }
    if (w->id.mode == WHEEL_PS_ANY)
        return licensed(w, r, len, raw);
    if (!kbm_wheel_parse(w->id.mode, r, (size_t)len, 0, raw))
        return false;                   /* another report */
    if (w->inverted < 0)
        w->inverted = kbm_wheel_guess_inverted(w->id.mode, r, (size_t)len);
    return kbm_wheel_parse(w->id.mode, r, (size_t)len, w->inverted, raw);
}

static void lesson_goes_on(Wheel *w)
{
    long t = now_ms();

    wheel_learn_feed(&lesson, &w->hid, t);
    if (lesson.step < WL_STEPS) {
        if (t - lesson.touched > 120000)
            teaching = false;           /* nobody goes on with it */
        return;
    }
    teaching = false;
    memcpy(w->hid.role, lesson.made.role, sizeof(w->hid.role));
    memcpy(w->hid.does, lesson.made.does, sizeof(w->hid.does));
    w->hid.sure = w->hid.taught = true;
    keep(w, &w->hid);
    taught_ms = t;
    log_line("wheel %04x:%04x: taught", w->vid, w->pid);
}

static int wheel_parse(Controller *ctrl, const uint8_t *r, int len, NormalizedInput *out)
{
    Wheel *w = ctrl->priv;
    KbmWheelRaw raw;
    KbmWheelCfg cfg;
    KbmPadState st;
    int spring;

    inputs_wheel_cfg(&cfg, &spring);
    if (spring != w->spring) {
        w->spring = spring;
        send_spring(ctrl, spring);
    }
    if (!wheel_read(w, r, len, &raw))
        return -1;
    now.w = w;
    now.raw = raw;
    now.angle = ((int)raw.steer - 32768) * (w->id.max_deg / 2) / 32768;
    if (teaching) {
        lesson_goes_on(w);
        raw = (KbmWheelRaw){ .steer = 32768 };
    }
    bool axes;
    int layer = inputs_vehicle(&axes);
    kbm_wheel_shape(&raw, &cfg, layer, w->id.max_deg, axes, &st);

    out->cross = !!(st.buttons & KBM_BTN_CROSS);
    out->circle = !!(st.buttons & KBM_BTN_CIRCLE);
    out->square = !!(st.buttons & KBM_BTN_SQUARE);
    out->triangle = !!(st.buttons & KBM_BTN_TRIANGLE);
    out->l1 = !!(st.buttons & KBM_BTN_L1);
    out->r1 = !!(st.buttons & KBM_BTN_R1);
    out->l3 = !!(st.buttons & KBM_BTN_L3);
    out->r3 = !!(st.buttons & KBM_BTN_R3);
    out->dpad_up = !!(st.buttons & KBM_BTN_UP);
    out->dpad_down = !!(st.buttons & KBM_BTN_DOWN);
    out->dpad_left = !!(st.buttons & KBM_BTN_LEFT);
    out->dpad_right = !!(st.buttons & KBM_BTN_RIGHT);
    out->options = !!(st.buttons & KBM_BTN_OPTIONS);
    out->create = !!(st.buttons & KBM_BTN_CREATE);
    out->ps_button = !!(st.buttons & KBM_BTN_PS);
    out->touchpad = !!(st.buttons & KBM_BTN_TOUCH);
    out->left_stick_x = st.lx;
    out->left_stick_y = st.ly;
    out->right_stick_x = st.rx;
    out->right_stick_y = st.ry;
    out->l2_analog = st.l2;
    out->r2_analog = st.r2;
    return 0;
}

static void wheel_cleanup(Controller *ctrl)
{
    Wheel *w = ctrl->priv;

    if (w && now.w == w) {
        now.w = NULL;
        teaching = false;
    }
    /* The usual spring back, for whoever has it next. */
    if (w && w->spring >= 0 && usb_device(ctrl->fd)) {
        send_spring(ctrl, 40);
        if (w->id.ffb == KBM_FFB_TM || w->id.ffb == WHEEL_FFB_TM_PC) {
            uint8_t c[KBM_TM_CMD_LEN];
            kbm_wheel_tm_open(c, 0);
            thrustmaster(ctrl, c);
        } else if (w->id.ffb == WHEEL_FFB_T150) {
            static const uint8_t c[2] = { 0x42, 0x00 };
            tell(ctrl, c, 2);
        }
        if (usb_device(ctrl->fd)->give_back)
            usleep(20000);
    }
    free(w);
    ctrl->priv = NULL;
}

static const ControllerDriver wheel_driver = {
    .name        = "Direksiyon",
    .type        = CTRL_TYPE_UNKNOWN,
    .init        = wheel_init,
    .setup       = wheel_setup,
    .parse_input = wheel_parse,
    .cleanup     = wheel_cleanup,
};

const ControllerDriver *wheel_get_driver(void)
{
    return &wheel_driver;
}
