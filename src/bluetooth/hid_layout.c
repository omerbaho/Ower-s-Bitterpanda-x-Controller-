/* See hid_layout.h. */
#include "hid_layout.h"

#include <string.h>

#define REPORT_BITS (512 * 8)

typedef struct {
    uint16_t page;
    int32_t  lmin, lmax;
    uint32_t size, count;
    uint8_t  rid;
} globals;

static int32_t item_value(const uint8_t *p, int size, int is_signed)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < size; i++) v |= (uint32_t)p[i] << (8 * i);
    if (is_signed && size && size < 4 && (v & (1u << (8 * size - 1)))) v |= ~0u << (8 * size);
    return (int32_t)v;
}

static int wanted(uint16_t page) { return page == 1 || page == 2 || page == 7 || page == 9; }

static void put(hid_layout *l, const globals *g, uint32_t app, uint32_t usage, uint16_t off, uint16_t count,
                int array, int relative)
{
    uint16_t page = usage >> 16 ? (uint16_t)(usage >> 16) : g->page, u = (uint16_t)usage;
    hid_run *r = l->n ? &l->run[l->n - 1] : NULL;

    if (!wanted(page)) return;
    if (r && !array && !r->array && r->app == app && r->page == page && r->rid == g->rid && r->size == g->size &&
        r->min == g->lmin && r->max == g->lmax && r->relative == relative && u == r->usage + r->count &&
        off == r->off + r->count * r->size) {
        r->count++;
        return;
    }
    if (l->n == HID_RUNS) return;
    r = &l->run[l->n++];
    r->app = app;
    r->page = page;
    r->usage = u;
    r->off = off;
    r->count = count;
    r->size = (uint8_t)g->size;
    r->rid = g->rid;
    r->array = (uint8_t)array;
    r->relative = (uint8_t)relative;
    r->min = g->lmin;
    r->max = g->lmax;
}

int hid_layout_read(hid_layout *l, const uint8_t *d, int n)
{
    globals g, stack[4];
    uint32_t usages[64], umin = 0, umax = 0, app = 0;
    int nusages = 0, has_range = 0, depth = 0, level = 0, i = 0;
    uint16_t offset[256];

    memset(l, 0, sizeof *l);
    memset(&g, 0, sizeof g);
    memset(offset, 0, sizeof offset);
    while (i < n) {
        uint8_t p = d[i];
        int size, type, tag;
        const uint8_t *v;
        int32_t val;

        if (p == 0xFE) {                        /* long item */
            if (i + 2 >= n) break;
            i += 3 + d[i + 1];
            continue;
        }
        size = (p & 3) == 3 ? 4 : (p & 3);
        type = (p >> 2) & 3;
        tag = p >> 4;
        if (i + 1 + size > n) break;            /* cut short: what came may do */
        v = d + i + 1;
        val = item_value(v, size, type == 1 && (tag == 1 || tag == 2));
        i += 1 + size;

        if (type == 1) {
            switch (tag) {
            case 0: g.page = (uint16_t)val; break;
            case 1: g.lmin = val; break;
            case 2: g.lmax = g.lmin >= 0 ? item_value(v, size, 0) : val; break;     /* see generic.c */
            case 7: g.size = (uint32_t)val; break;
            case 8: g.rid = (uint8_t)val; l->has_ids = 1; break;
            case 9: g.count = (uint32_t)item_value(v, size, 0); break;
            case 10: if (depth < 4) stack[depth++] = g; break;
            case 11: if (depth > 0) g = stack[--depth]; break;
            default: break;
            }
        } else if (type == 2) {
            uint32_t u = size == 4 ? (uint32_t)val : (uint32_t)val & 0xFFFF;
            if (tag == 0 && nusages < 64) usages[nusages++] = u;
            else if (tag == 1) { umin = u; has_range = 1; }
            else if (tag == 2) { umax = u; has_range = 1; }
        } else if (type == 0) {
            if (tag == 10) {
                if (level++ == 0) app = !nusages ? 0 : usages[0] >> 16 ? usages[0] : (uint32_t)g.page << 16 | usages[0];
            } else if (tag == 12) {
                if (level > 0) level--;
            } else if (tag == 8) {
                uint16_t *off = &offset[g.rid];
                uint32_t bits, k, last = 0xFFFFFFFF;
                if (g.size == 0 || g.size > 32 || g.count > REPORT_BITS) return 0;
                bits = g.count * g.size;
                if (*off + bits > REPORT_BITS) return 0;
                if (!(val & 1) && !(val & 2)) {
                    if (has_range || nusages) put(l, &g, app, has_range ? umin : usages[0], *off, (uint16_t)g.count, 1, 0);
                } else if (!(val & 1)) {
                    for (k = 0; k < g.count; k++) {
                        uint32_t u;
                        if (nusages) u = k < (uint32_t)nusages ? usages[k] : usages[nusages - 1];
                        else if (has_range) u = umin + k > umax ? umax : umin + k;
                        else break;
                        if (u == last) break;   /* the rest are the same one again */
                        last = u;
                        put(l, &g, app, u, (uint16_t)(*off + k * g.size), 1, 0, (val >> 2) & 1);
                    }
                }
                *off = (uint16_t)(*off + bits);
                if (*off > l->bits) l->bits = *off;
            }
            nusages = 0;
            has_range = 0;
            umin = umax = 0;
        }
    }
    return l->n > 0;
}

const uint8_t *hid_report(const hid_layout *l, const uint8_t *rep, int *len, uint8_t *rid)
{
    *rid = 0;
    if (!l->has_ids) return *len > 0 ? rep : 0;
    if (*len < 2) return 0;
    *rid = rep[0];
    (*len)--;
    return rep + 1;
}

int32_t hid_value(const hid_run *r, int k, const uint8_t *d, int len, int *ok)
{
    int at = r->off + k * r->size, i;
    uint32_t v = 0;

    *ok = at + r->size <= len * 8;
    if (!*ok) return 0;
    for (i = 0; i < r->size; i++)
        if (d[(at + i) >> 3] & (1 << ((at + i) & 7))) v |= 1u << i;
    if (r->min < 0 && r->size < 32 && (v & (1u << (r->size - 1)))) v |= ~0u << r->size;
    return (int32_t)v;
}
