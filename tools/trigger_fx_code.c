/*
 * Two functions that are put into a running game, in front of libScePad's (see
 * src/trigger_fx.c). Made into src/trigger_fx_code.h by tools/trigger_fx_build.sh:
 * nothing here may call out or keep constants in memory, a game's code cannot be read.
 * The three long numbers are filled in when it is installed.
 *
 * The states a trigger can be in, and the layout of the game's commands, are as the
 * Astro Bot PC port and PoorDS4 (GPL-3.0) found them out.
 */
#include <stdint.h>
#include "../include/trigger_fx_shared.h"

#define FILLED_IN(type, name, number) \
    type name; __asm__("movabsq $" #number ", %0" : "=r"(name))

/* What the DualSense itself would say: 1/2 pushing back: not yet/now, 3/4/5 a weapon's
 * trigger: before, on the way, fired, 6/7 shaking: not yet/now. */
static inline __attribute__((always_inline)) int32_t state_of(const volatile FxTrigger *c, uint32_t travel)
{
    uint32_t at = travel * 10u >> 8, pressed = travel >= 8;

    if (c->mode == 1) return pressed && c->data[1] && at >= c->data[0] ? 2 : 1;
    if (c->mode == 2) return at >= c->data[1] ? 5 : at >= c->data[0] ? 4 : 3;
    if (c->mode == 3) return pressed && c->data[1] && c->data[2] && at >= c->data[0] ? 7 : 6;
    if (c->mode == 4) return pressed && c->data[at] ? 2 : 1;
    if (c->mode == 5) return pressed && at >= c->data[0] ? 2 : 1;
    if (c->mode == 6) return pressed && c->data[0] && c->data[1 + at] ? 7 : 6;
    return 0;
}

typedef int32_t SetFn(int32_t handle, const FxCommand *in);
typedef int32_t GetFn(int32_t handle, volatile int32_t *out);
SetFn fx_set;
GetFn fx_get;

__attribute__((section(".text.fx_set"))) int32_t fx_set(int32_t handle, const FxCommand *in)
{
    FILLED_IN(FxShared *, s, 0x1111111111111111);
    FILLED_IN(SetFn *, native, 0x2222222222222222);
    int32_t r = native(handle, in);

    if (s->magic != FX_MAGIC || !s->on || !in || in->mask & ~3u) return r;
    for (uint32_t i = 0; i < 2; i++) {
        const volatile FxTrigger *c = &in->trigger[i];
        volatile FxTrigger *to = &s->trigger[i];

        if (!(in->mask >> i & 1) || c->mode > 6) continue;
        if (c->mode == 2 && (c->data[0] >= c->data[1] || c->data[1] > 9)) continue;
        to->mode = 0;
        for (uint32_t k = 0; k < sizeof(c->data); k++) to->data[k] = c->data[k];
        to->mode = c->mode;
    }
    s->sets++;
    return r < 0 ? 0 : r;
}

__attribute__((section(".text.fx_get"))) int32_t fx_get(int32_t handle, volatile int32_t *out)
{
    FILLED_IN(FxShared *, s, 0x1111111111111111);
    FILLED_IN(GetFn *, native, 0x3333333333333333);
    int32_t r = native(handle, out);

    if (s->magic != FX_MAGIC || !s->on || !out) return r;
    s->gets++;
    if (r >= 0 && (out[0] | out[1])) return r;              /* a DualSense knows itself */
    out[0] = state_of(&s->trigger[0], s->travel[0]);
    out[1] = state_of(&s->trigger[1], s->travel[1]);
    return 0;
}
