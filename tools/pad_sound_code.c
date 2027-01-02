/*
 * Put into a running game in front of sceAudioOut2PortSetAttributes and ...PortCreate, as
 * tools/trigger_fx_code.c (see there for what is not allowed here): keeps a copy of what
 * the game plays on the controller's speaker. The layouts are as AnyPS5 found them out
 * (github.com/boykopovar/AnyPS5). Made into src/pad_sound_code.h by pad_sound_build.sh.
 */
#include <stddef.h>
#include <stdint.h>
#include "../include/pad_sound_shared.h"

#define FILLED_IN(type, name, number) \
    type name; __asm__("movabsq $" #number ", %0" : "=r"(name))
#define INLINE static inline __attribute__((always_inline))

typedef struct { uint32_t id, spare; const void *value; uint64_t size; } Attribute;
typedef struct { uint16_t type, pad; uint32_t format; } Param;
typedef int32_t SetFn(uint64_t port, const Attribute *a, uint32_t n);
typedef int32_t CreateFn(uint64_t context, const Param *p, uint64_t *port);
typedef int32_t StateFn(uint64_t port, void *state);
typedef void *MapFn(void *at, uint64_t size, int prot, int flags, int fd, int64_t from);
typedef int32_t OutFn(int32_t handle, const void *d);
typedef struct { int32_t handle, pad; const void *d; } Out;
typedef int32_t OutsFn(const Out *o, uint32_t n);
SetFn ps_set;
CreateFn ps_create;
OutFn ps_out;
OutsFn ps_outs;

INLINE volatile PsPort *find(volatile PsArea *a, uint64_t handle, uint32_t *which, int *fresh)
{
    *fresh = 0;
    for (uint32_t i = 0; i < PS_PORTS; i++) {
        uint64_t h = a->port[i].handle;
        if (!h && __sync_bool_compare_and_swap(&a->port[i].handle, 0, handle)) {
            *fresh = 1;
            h = handle;
        }
        if (h == handle) {
            *which = i;
            return &a->port[i];
        }
    }
    return 0;
}

/* Room for the copies, asked for once. */
INLINE volatile PsArea *area_of(volatile PsShared *s)
{
    volatile PsArea *a = (volatile PsArea *)s->area;

    if (!a && !__sync_lock_test_and_set(&s->tried, 1)) {
        FILLED_IN(MapFn *, map, 0x4444444444444444);
        uint64_t m = (uint64_t)map(0, PS_AREA_SIZE, 3, 0x1002, -1, 0);
        if (m >= 0x10000 && m < 0x800000000000ull) {
            for (uint64_t i = 0; i < PS_AREA_SIZE; i += 4096) *(volatile uint32_t *)(m + i) = 0;
            ((volatile PsArea *)m)->magic = PS_MAGIC;
            __sync_synchronize();
            s->area = m;
        }
    }
    return a;
}

INLINE void keep(volatile PsArea *a, volatile PsPort *p, uint32_t which, const volatile uint8_t *d)
{
    uint64_t room = 0x4000 - ((uint64_t)d & 0x3FFF);    /* what is beyond may not be there */
    uint32_t w, bytes = PS_BYTES;

    if (!d) return;
    p->calls++;
    if ((uint64_t)d < 0x10000) return;
    if (!(p->calls & 3) && room >= 64)
        for (uint32_t k = 0; k < 16; k++) ((volatile uint32_t *)p->sample)[k] = ((const volatile uint32_t *)d)[k];
    if (a->wanted != which + 1) return;
    w = a->written;
    if (room < bytes) bytes = (uint32_t)room & ~7u;
    a->block[w % PS_BLOCKS].seq = ~0u;
    for (uint32_t k = 0; k < bytes / 8; k++)
        ((volatile uint64_t *)a->block[w % PS_BLOCKS].d)[k] = ((const volatile uint64_t *)d)[k];
    a->block[w % PS_BLOCKS].bytes = bytes;
    a->block[w % PS_BLOCKS].volume[0] = p->volume[0];
    a->block[w % PS_BLOCKS].volume[1] = p->volume[1];
    a->block[w % PS_BLOCKS].seen = p->seen;
    __sync_synchronize();
    a->block[w % PS_BLOCKS].seq = w;
    a->written = w + 1;
}

__attribute__((section(".text.ps_set"))) int32_t ps_set(uint64_t port, const Attribute *at, uint32_t n)
{
    FILLED_IN(volatile PsShared *, s, 0x1111111111111111);
    FILLED_IN(SetFn *, native, 0x2222222222222222);
    int32_t r = native(port, at, n);
    volatile PsArea *a;
    volatile PsPort *p;
    const volatile uint8_t *copied = 0;
    uint32_t which = 0;
    int fresh;

    if (s->magic != PS_MAGIC || !s->on || r < 0 || !at || n > 16 || !port || port == ~0ull) return r;
    if (!(a = area_of(s))) return r;
    if (!(p = find(a, port, &which, &fresh))) return r;
    if (fresh) p->type = p->format = ~0u;
    if (fresh || !(p->calls & 255)) {
        FILLED_IN(StateFn *, state, 0x5555555555555555);
        state(port, (void *)p->state);
    }
    for (uint32_t i = 0; i < n; i++) {
        const volatile uint8_t *d;
        if (!at[i].value) continue;
        p->seen |= 1u << (at[i].id & 31);
        if (at[i].id == 1) {
            for (uint32_t k = 0; k < 2 && 4 * k + 4 <= at[i].size; k++) p->volume[k] = ((const uint32_t *)at[i].value)[k];
            continue;
        }
        if (at[i].id || at[i].size != 8) continue;
        d = *(const volatile uint8_t *const *)at[i].value;
        copied = d;
    }
    keep(a, p, which, copied);                  /* as loud as this same call says */
    return r;
}

__attribute__((section(".text.ps_create"))) int32_t ps_create(uint64_t context, const Param *in, uint64_t *port)
{
    FILLED_IN(volatile PsShared *, s, 0x1111111111111111);
    FILLED_IN(CreateFn *, native, 0x3333333333333333);
    int32_t r = native(context, in, port);
    volatile PsArea *a;
    volatile PsPort *p;
    uint32_t which;
    int fresh;

    if (s->magic != PS_MAGIC || !s->on || r < 0 || !in || !port || !*port || *port == ~0ull) return r;
    if (!(a = (volatile PsArea *)s->area) || !(p = find(a, *port, &which, &fresh))) return r;
    p->type = in->type;
    p->format = in->format;
    p->calls = p->seen = 0;
    return r;
}

/* The older library. Its handles say what kind of port it is. */
INLINE void old_port(volatile PsShared *s, int32_t handle, const void *d)
{
    volatile PsArea *a;
    volatile PsPort *p;
    uint32_t which;
    int fresh;

    if (s->magic != PS_MAGIC || !s->on || handle <= 0 || !d) return;
    if (!(a = area_of(s)) || !(p = find(a, PS_OLD | (uint32_t)handle, &which, &fresh))) return;
    if (fresh) {
        p->type = 0x200 | ((uint32_t)handle >> 16 & 0xFF);
        p->format = ~0u;
    }
    keep(a, p, which, d);
}

__attribute__((section(".text.ps_out"))) int32_t ps_out(int32_t handle, const void *d)
{
    FILLED_IN(volatile PsShared *, s, 0x1111111111111111);
    FILLED_IN(OutFn *, native, 0x6666666666666666);

    old_port(s, handle, d);                     /* before: afterwards the game may write there again */
    return native(handle, d);
}

__attribute__((section(".text.ps_outs"))) int32_t ps_outs(const Out *o, uint32_t n)
{
    FILLED_IN(volatile PsShared *, s, 0x1111111111111111);
    FILLED_IN(OutsFn *, native, 0x7777777777777777);

    for (uint32_t i = 0; o && n <= 32 && i < n; i++) old_port(s, o[i].handle, o[i].d);
    return native(o, n);
}
