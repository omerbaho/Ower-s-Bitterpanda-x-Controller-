/* Bluetooth keyboards and mice: any of them, read through its own report
 * descriptor. Their reports are turned into the ones of the USB boot protocol,
 * which inputs.c takes from the cable too. */
#include "hid_layout.h"
#include "profiles.h"

#include <string.h>

#define KEY_SETS 3              /* reports with keys: six at once, all of them, a keypad */

typedef struct {
    hid_layout l;
    struct { uint8_t used, rid, down[32]; } set[KEY_SETS];
    uint8_t buttons;
    uint8_t has;                /* KBM_HID_* */
} kbm_ctx;

_Static_assert(sizeof(kbm_ctx) <= PROFILE_CTX_MAX, "keyboard context too large");

static int is_key(const hid_run *r) { return r->page == 7; }
static int is_pointer(const hid_run *r) { return r->app == HID_APP_MOUSE || r->app == HID_APP_POINTER; }

int kbm_hid_setup(void *ctx, const uint8_t *desc, int len)
{
    kbm_ctx *c = ctx;
    int i, x = 0, y = 0;

    memset(c, 0, sizeof *c);
    if (!hid_layout_read(&c->l, desc, len)) return 0;
    for (i = 0; i < c->l.n; i++) {
        const hid_run *r = &c->l.run[i];
        /* Modifiers alone, or a few keys of a mouse's own, are no keyboard. */
        if (is_key(r) && r->usage < 0xE0 && r->count >= (r->array ? 1 : 30)) c->has |= KBM_HID_KEYS;
        if (is_pointer(r) && r->page == 1 && r->relative) {
            x |= r->usage <= 0x30 && r->usage + r->count > 0x30;
            y |= r->usage <= 0x31 && r->usage + r->count > 0x31;
        }
    }
    if (x && y) c->has |= KBM_HID_MOUSE;
    return c->has;
}

int hid_is_pad(const uint8_t *desc, int len)
{
    hid_layout l;
    int i;

    if (!hid_layout_read(&l, desc, len)) return 0;
    for (i = 0; i < l.n; i++)
        if (l.run[i].app == HID_APP_GAMEPAD || l.run[i].app == HID_APP_JOYSTICK || l.run[i].app == 0x10008) return 1;
    return 0;
}

int kbm_hid_has(const void *ctx) { return ((const kbm_ctx *)ctx)->has; }

static uint8_t *key_set(kbm_ctx *c, uint8_t rid)
{
    int i;

    for (i = 0; i < KEY_SETS; i++) {
        if (!c->set[i].used) {
            c->set[i].used = 1;
            c->set[i].rid = rid;
        }
        if (c->set[i].rid == rid) return c->set[i].down;
    }
    return NULL;
}

/* The keys of one report. 0: it has none, or it says that too many are held. */
static int read_keys(kbm_ctx *c, uint8_t rid, const uint8_t *d, int len)
{
    uint8_t now[32], *was;
    int i, k, ok, any = 0;

    memset(now, 0, sizeof now);
    for (i = 0; i < c->l.n; i++) {
        const hid_run *r = &c->l.run[i];
        if (!is_key(r) || r->rid != rid) continue;
        for (k = 0; k < r->count; k++) {
            int32_t v = hid_value(r, k, d, len, &ok);
            uint32_t u;
            if (!ok) break;
            any = 1;
            if (r->array) {
                if (v < r->min || (r->max > r->min && v > r->max)) continue;
                u = r->usage + (uint32_t)(v - r->min);
                if (u >= 1 && u <= 3) return 0;     /* rollover: what was held is still held */
            } else {
                if (!v) continue;
                u = r->usage + (uint32_t)k;
            }
            if (u >= 4 && u < 0xE8) now[u >> 3] |= (uint8_t)(1 << (u & 7));
        }
    }
    if (!any || !(was = key_set(c, rid))) return 0;
    memcpy(was, now, sizeof now);
    return 1;
}

/* All that is held, over every report, as a boot keyboard says it. */
static void write_keys(const kbm_ctx *c, uint8_t out[8])
{
    int u, i, n = 2;

    memset(out, 0, 8);
    for (u = 4; u < 0xE8; u++) {
        int down = 0;
        for (i = 0; i < KEY_SETS; i++) down |= c->set[i].down[u >> 3] >> (u & 7) & 1;
        if (!down) continue;
        if (u >= 0xE0) out[0] |= (uint8_t)(1 << (u - 0xE0));
        else if (n < 8) out[n++] = (uint8_t)u;
    }
}

static int clamp(int32_t v, int32_t most) { return v > most ? most : v < -most ? -most : v; }

static int read_mouse(kbm_ctx *c, uint8_t rid, const uint8_t *d, int len, uint8_t out[8])
{
    int32_t x = 0, y = 0, wheel = 0;
    int i, k, ok, any = 0;

    for (i = 0; i < c->l.n; i++) {
        const hid_run *r = &c->l.run[i];
        if (!is_pointer(r) || r->rid != rid || r->array) continue;
        for (k = 0; k < r->count; k++) {
            int32_t v = hid_value(r, k, d, len, &ok);
            int u = r->usage + k;
            if (!ok) break;
            if (r->page == 9 && u >= 1 && u <= 8) {
                uint8_t bit = (uint8_t)(1 << (u - 1));
                c->buttons = (uint8_t)(v ? c->buttons | bit : c->buttons & ~bit);
                any = 1;
            } else if (r->page == 1 && r->relative && u >= 0x30 && u <= 0x38) {
                if (u == 0x30) x = v;
                else if (u == 0x31) y = v;
                else if (u == 0x38) wheel = v;
                any = 1;
            }
        }
    }
    if (!any) return 0;
    x = clamp(x, 32767);
    y = clamp(y, 32767);
    wheel = clamp(wheel, 127);
    out[0] = c->buttons;
    out[1] = out[2] = 0;
    out[3] = (uint8_t)wheel;
    out[4] = (uint8_t)x;
    out[5] = (uint8_t)(x >> 8);
    out[6] = (uint8_t)y;
    out[7] = (uint8_t)(y >> 8);
    return 1;
}

int kbm_hid_read(void *ctx, const uint8_t *rep, int len, uint8_t key[8], uint8_t mouse[8])
{
    kbm_ctx *c = ctx;
    uint8_t rid;
    const uint8_t *d = hid_report(&c->l, rep, &len, &rid);
    int got = 0;

    if (!d) return 0;
    if ((c->has & KBM_HID_KEYS) && read_keys(c, rid, d, len)) {
        write_keys(c, key);
        got |= KBM_HID_KEYS;
    }
    if ((c->has & KBM_HID_MOUSE) && read_mouse(c, rid, d, len, mouse)) got |= KBM_HID_MOUSE;
    return got;
}

/* A mouse's buttons may come with any of its reports; the first that has them counts. */
static int button_rid(const kbm_ctx *c)
{
    int i;

    for (i = 0; i < c->l.n; i++)
        if (is_pointer(&c->l.run[i]) && c->l.run[i].page == 9 && !c->l.run[i].array) return c->l.run[i].rid;
    return -1;
}

int kbm_hid_has_ids(const void *ctx) { return ((const kbm_ctx *)ctx)->l.has_ids; }

int kbm_hid_held(const void *ctx, int *rid)
{
    const kbm_ctx *c = ctx;
    int i, k;

    for (i = 0; i < KEY_SETS; i++)
        for (k = 0; k < 32; k++)
            if (c->set[i].down[k]) {
                *rid = c->set[i].rid;
                return 1;
            }
    *rid = button_rid(c);
    return c->buttons && *rid >= 0;
}

int kbm_hid_asked(const void *ctx, int i)
{
    const kbm_ctx *c = ctx;
    int k, b = button_rid(c);

    for (k = 0; k < KEY_SETS; k++)
        if (c->set[k].used && i-- == 0) return c->set[k].rid;
    return i == 0 ? b : -1;
}

int kbm_hid_same(const void *ctx, const uint8_t *rep, int len)
{
    kbm_ctx now = *(const kbm_ctx *)ctx;
    const kbm_ctx *was = ctx;
    uint8_t key[8], mouse[8];

    kbm_hid_read(&now, rep, len, key, mouse);
    return now.buttons == was->buttons && memcmp(now.set, was->set, sizeof now.set) == 0;
}

static int kbm_parse(void *ctx, const uint8_t *rep, int len, pad_state *st)
{
    (void)ctx; (void)rep; (void)len; (void)st;
    return PARSE_NONE;          /* host.c reads these with kbm_hid_read() */
}

const pad_profile kbm_profile = { .name = "keyboard or mouse", .parse = kbm_parse };

/* Peripheral, with the keyboard or the pointing device bit, and not a gamepad. */
int profile_class_is_kbm(uint32_t cod)
{
    return ((cod >> 8) & 0x1F) == 5 && (cod & 0xC0) && !profile_class_is_gamepad(cod);
}
