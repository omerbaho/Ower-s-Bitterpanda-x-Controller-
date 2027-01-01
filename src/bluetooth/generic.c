/* The generic profile: any HID gamepad, read through its own report
 * descriptor, with a mapping that a file can change.
 *
 * The descriptor says where each axis, the hat and every button sit in the
 * input report. The mapping says which of them is which PlayStation control.
 * The default mapping follows the two layouts most Bluetooth pads use:
 *
 *   Android / Xbox (15+ buttons): 1 A, 2 B, 4 X, 5 Y, 7 LB, 8 RB, 9 LT,
 *       10 RT, 11 select, 12 start, 13 home, 14 L3, 15 R3
 *   DirectInput (fewer buttons): 1 X(west), 2 A, 3 B, 4 Y, 5 LB, 6 RB,
 *       7 LT, 8 RT, 9 select, 10 start, 11 L3, 12 R3, 13 home
 *
 * Pads with another order have built-in mappings
 * (k_builtin). A mapping file, <map_dir>/VVVV_PPPP.map (hex ids), overrides
 * both:
 *
 *   # 8BitDo SN30 Pro, D-input mode
 *   button1 = cross
 *   button2 = circle
 *   lx = x
 *   ry = rz
 *   l2 = brake
 *   invert ry
 */
#include "profiles.h"
#include "log.h"
#include "util.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { AX_X, AX_Y, AX_Z, AX_RX, AX_RY, AX_RZ, AX_SLIDER, AX_DIAL,
       AX_BRAKE, AX_ACCEL, AX_HAT, AX_N, AX_NONE = 0xFF };

enum { ROLE_LX, ROLE_LY, ROLE_RX, ROLE_RY, ROLE_L2, ROLE_R2, ROLE_N };

#define MAX_BUTTONS 32
#define MAX_REPORT_BITS (512 * 8)     /* bits in one input report */

typedef struct {
    uint8_t present, rid;
    uint16_t off, size;
    int32_t min, max;
} field;

typedef struct {
    int has_ids;
    field axis[AX_N];
    field button[MAX_BUTTONS];      /* usage n at index n - 1 */
    /* Keys: usages of the consumer, keyboard and system pages. A field that is an
     * array says which of them are down, not whether each one is. */
    struct { uint32_t usage; field at; uint8_t array; } key[GENERIC_KEYS];     /* array + 1, 0: `at` is its bit */
    int nkeys;
    struct { field at; uint8_t count, page, first, listed; uint16_t umin; } array[4];
    int narrays;
    uint32_t desc_crc;
    int nbuttons;

    uint8_t out3_pid, out5;         /* output reports it has: 3 as an Xbox pad's motors, 5 */

    generic_map map;                /* roles are AX_* */
    generic_raw raw;                /* the last of everything */
    uint16_t vid, pid;
    int own_map;
} generic_ctx;

_Static_assert(sizeof(generic_ctx) <= PROFILE_CTX_MAX, "generic context too large");
_Static_assert(AX_HAT == GENERIC_AXES && ROLE_N == GENERIC_ROLES && MAX_BUTTONS == GENERIC_BUTTONS && AX_NONE == GENERIC_NO_AXIS,
               "profiles.h says otherwise");

/* ---- the report descriptor ---------------------------------------------- */

#define USAGE_HOME 0x0C0223u
#define USAGE_BACK 0x0C0224u

/* What a key does unless a mapping says otherwise. */
static uint32_t key_default(uint32_t usage)
{
    switch (usage) {
    case USAGE_HOME: case 0x010085: return PAD_PS;      /* AC Home, System Main Menu */
    case USAGE_BACK: case 0x0C00B2: return PAD_CREATE;  /* AC Back, Record (Share) */
    case 0x0C0040:                  return PAD_OPTIONS; /* Menu */
    default:                        return 0;
    }
}

/* The slot of a key, a new one if there is room. -1: none. */
static int key_slot(generic_ctx *g, uint32_t usage)
{
    int i;

    for (i = 0; i < g->nkeys; i++) if (g->key[i].usage == usage) return i;
    if (g->nkeys == GENERIC_KEYS) return -1;
    g->key[i].usage = usage;
    g->map.key[i] = key_default(usage);
    return g->nkeys++;
}

static int is_key_page(uint16_t pg, uint16_t u)
{
    return (pg == 0x0C && u) || (pg == 0x07 && u >= 4) || (pg == 0x01 && u >= 0x81 && u <= 0x8F);
}

typedef struct {
    uint16_t page;
    int32_t lmin, lmax;
    uint32_t size, count;
    uint8_t rid;
} hid_globals;

static int32_t item_value(const uint8_t *p, int size, int is_signed)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < size; i++) v |= (uint32_t)p[i] << (8 * i);
    if (is_signed && size && size < 4 && (v & (1u << (8 * size - 1))))
        v |= ~0u << (8 * size);
    return (int32_t)v;
}

static void put_field(generic_ctx *g, uint32_t usage, uint16_t page, const hid_globals *gl,
                      uint16_t off, int in_pad)
{
    field f;
    uint16_t pg = usage >> 16 ? (uint16_t)(usage >> 16) : page;
    uint16_t u = (uint16_t)usage;
    field *slot = NULL;

    f.present = 1;
    f.rid = gl->rid;
    f.off = off;
    f.size = (uint16_t)gl->size;
    f.min = gl->lmin;
    f.max = gl->lmax;

    if (gl->size == 1 && is_key_page(pg, u)) {
        int k = key_slot(g, (uint32_t)pg << 16 | u);
        if (k >= 0 && !g->key[k].at.present && !g->key[k].array) g->key[k].at = f;
        return;
    }
    if (!in_pad) return;                        /* a mouse has axes and buttons too */
    if (pg == 0x01 && u >= 0x30 && u <= 0x37) slot = &g->axis[AX_X + (u - 0x30)];
    else if (pg == 0x01 && u == 0x39) slot = &g->axis[AX_HAT];
    else if (pg == 0x02 && u == 0xC5) slot = &g->axis[AX_BRAKE];
    else if (pg == 0x02 && u == 0xC4) slot = &g->axis[AX_ACCEL];
    else if (pg == 0x09 && u >= 1 && u <= MAX_BUTTONS) {
        slot = &g->button[u - 1];
        if (u > g->nbuttons) g->nbuttons = u;
    }

    if (slot && !slot->present) *slot = f;     /* the first one found wins */
}

/* A field whose values name the keys that are down. */
static void put_array(generic_ctx *g, const hid_globals *gl, uint16_t off, const uint32_t *usages, int nusages,
                      uint32_t umin)
{
    uint32_t first = nusages ? usages[0] : umin;
    uint16_t pg = first >> 16 ? (uint16_t)(first >> 16) : gl->page;
    int i;

    if ((pg != 0x0C && pg != 0x07 && pg != 0x01) || g->narrays == 4 || gl->count > 16) return;
    if (pg == 0x01 && !is_key_page(pg, (uint16_t)first)) return;
    g->array[g->narrays].at = (field){ 1, gl->rid, off, (uint16_t)gl->size, gl->lmin, gl->lmax };
    g->array[g->narrays].count = (uint8_t)gl->count;
    g->array[g->narrays].page = (uint8_t)pg;
    g->array[g->narrays].umin = (uint16_t)umin;
    g->array[g->narrays].listed = 0;
    if (nusages) {                              /* value lmin + i stands for the i-th usage */
        g->array[g->narrays].first = (uint8_t)g->nkeys;
        for (i = 0; i < nusages && g->nkeys < GENERIC_KEYS; i++) {
            int k = g->nkeys++;
            g->key[k].usage = (uint32_t)pg << 16 | (usages[i] & 0xFFFF);
            g->key[k].array = (uint8_t)(g->narrays + 1);
            g->map.key[k] = key_default(g->key[k].usage);
        }
        g->array[g->narrays].listed = (uint8_t)i;
    }
    g->narrays++;
}

/* Walks the descriptor's items, placing every input field it recognises. A pad
 * may describe a mouse and a keyboard as well, before or after itself: with
 * `strict`, axes and buttons count in a gamepad's or joystick's part only.
 * Returns 0 if the descriptor is malformed. */
static int parse_descriptor(generic_ctx *g, const uint8_t *d, int n, int strict)
{
    int in_pad = !strict, level = 0;
    hid_globals gl, stack[4];
    int depth = 0, i = 0;
    uint32_t usages[64], umin = 0, umax = 0;
    int nusages = 0, has_range = 0;
    uint16_t offset[256];
    uint32_t out3_bits = 0;

    memset(&gl, 0, sizeof gl);
    memset(offset, 0, sizeof offset);

    while (i < n) {
        uint8_t p = d[i];
        int size, type, tag;
        const uint8_t *v;
        int32_t val;

        if (p == 0xFE) {                        /* long item */
            if (i + 2 >= n) return 0;
            i += 3 + d[i + 1];
            continue;
        }
        size = (p & 3) == 3 ? 4 : (p & 3);
        type = (p >> 2) & 3;
        tag = p >> 4;
        if (i + 1 + size > n) return 0;
        v = d + i + 1;
        val = item_value(v, size, type == 1 && (tag == 1 || tag == 3));
        i += 1 + size;

        if (type == 1) {                        /* global */
            switch (tag) {
            case 0: gl.page = (uint16_t)val; break;
            case 1: gl.lmin = val; break;
            case 2:
                /* A positive maximum is often written in fewer bytes than
                 * its sign bit would need: read it unsigned then. */
                gl.lmax = gl.lmin >= 0 ? (int32_t)item_value(v, size, 0) : val;
                break;
            case 7: gl.size = (uint32_t)val; break;
            case 8: gl.rid = (uint8_t)val; g->has_ids = 1; break;
            case 9: gl.count = (uint32_t)val; break;
            case 10: if (depth < 4) stack[depth++] = gl; break;
            case 11: if (depth > 0) gl = stack[--depth]; break;
            default: break;
            }
        } else if (type == 2) {                 /* local */
            uint32_t u = size == 4 ? (uint32_t)val : (uint32_t)val & 0xFFFF;
            if (tag == 0 && nusages < 64) usages[nusages++] = u;
            else if (tag == 1) { umin = u; has_range = 1; }
            else if (tag == 2) { umax = u; has_range = 1; }
        } else if (type == 0) {                 /* main */
            if (tag == 10) {                    /* collection */
                if (level++ == 0 && strict && val == 1 && nusages) {
                    uint32_t u = usages[0] >> 16 ? usages[0] : (uint32_t)gl.page << 16 | usages[0];
                    in_pad = u == 0x10004 || u == 0x10005 || u == 0x10008;
                }
            } else if (tag == 12) {             /* its end */
                if (level > 0 && --level == 0 && strict) in_pad = 0;
            } else if (tag == 8) {              /* input */
                uint32_t k, bits;
                uint16_t *off = &offset[gl.rid];
                /* A report is at most a few hundred bytes: anything larger
                 * is a malformed descriptor, refused before it costs time. */
                if (gl.size == 0 || gl.size > 32 || gl.count > MAX_REPORT_BITS) return 0;
                bits = gl.count * gl.size;
                if (*off + bits > MAX_REPORT_BITS) return 0;
                if (!(val & 1) && !(val & 2)) {
                    put_array(g, &gl, *off, usages, nusages, umin);
                } else if (!(val & 1)) {        /* data, not constant padding */
                    for (k = 0; k < gl.count; k++) {
                        uint32_t u;
                        if (nusages) u = usages[k < (uint32_t)nusages ? k : (uint32_t)nusages - 1];
                        else if (has_range) u = umin + k > umax ? umax : umin + k;
                        else break;
                        put_field(g, u, gl.page, &gl, (uint16_t)(*off + k * gl.size), in_pad);
                    }
                }
                *off = (uint16_t)(*off + bits);
            } else if (tag == 9) {              /* output: which way its motors may be driven */
                if (gl.size && gl.size <= 32 && gl.count <= 64) {
                    if (gl.rid == 3 && gl.page == 0x0F) out3_bits += gl.count * gl.size;    /* force feedback */
                    if (gl.rid == 5) g->out5 = 1;
                }
                g->out3_pid = out3_bits == 64;
            }                                   /* features: not needed */
            nusages = 0;
            has_range = 0;
            umin = umax = 0;
        }
    }
    return 1;
}

/* ---- the mapping --------------------------------------------------------- */

static const struct { const char *name; uint32_t bit; } k_buttons[] = {
    { "cross", PAD_CROSS }, { "circle", PAD_CIRCLE }, { "square", PAD_SQUARE },
    { "triangle", PAD_TRIANGLE }, { "l1", PAD_L1 }, { "r1", PAD_R1 },
    { "l2", PAD_L2 }, { "r2", PAD_R2 }, { "l3", PAD_L3 }, { "r3", PAD_R3 },
    { "create", PAD_CREATE }, { "share", PAD_CREATE }, { "options", PAD_OPTIONS },
    { "ps", PAD_PS }, { "touchpad", PAD_TOUCHPAD }, { "up", PAD_UP },
    { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "right", PAD_RIGHT },
    { "none", 0 },
};

static const char *const k_axes[AX_N] = {
    "x", "y", "z", "rx", "ry", "rz", "slider", "dial", "brake", "accel", "hat",
};

static const char *const k_roles[ROLE_N] = { "lx", "ly", "rx", "ry", "l2", "r2" };

static void default_mapping(generic_ctx *g)
{
    static const uint32_t android[15] = {
        PAD_CROSS, PAD_CIRCLE, 0, PAD_SQUARE, PAD_TRIANGLE, 0, PAD_L1, PAD_R1,
        PAD_L2, PAD_R2, PAD_CREATE, PAD_OPTIONS, PAD_PS, PAD_L3, PAD_R3,
    };
    static const uint32_t dinput[14] = {
        PAD_SQUARE, PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, PAD_L1, PAD_R1,
        PAD_L2, PAD_R2, PAD_CREATE, PAD_OPTIONS, PAD_L3, PAD_R3, PAD_PS, PAD_TOUCHPAD,
    };
    const field *a = g->axis;
    int i;

    memset(&g->map, 0, sizeof g->map);
    for (i = 0; i < g->nkeys; i++) g->map.key[i] = key_default(g->key[i].usage);
    /* 8BitDo pads count like Android, however many they have. */
    if (g->nbuttons >= 15 || (g->vid == 0x2DC8 && g->nbuttons >= 12))
        for (i = 0; i < 15; i++) g->map.button[i] = android[i];
    else for (i = 0; i < 14; i++) g->map.button[i] = dinput[i];

    memset(g->map.role, AX_NONE, sizeof g->map.role);
    if (a[AX_X].present) g->map.role[ROLE_LX] = AX_X;
    if (a[AX_Y].present) g->map.role[ROLE_LY] = AX_Y;

    if (a[AX_Z].present && a[AX_RZ].present) {
        g->map.role[ROLE_RX] = AX_Z;
        g->map.role[ROLE_RY] = AX_RZ;
        if (a[AX_RX].present && a[AX_RY].present && !a[AX_BRAKE].present) {
            g->map.role[ROLE_L2] = AX_RX;
            g->map.role[ROLE_R2] = AX_RY;
        }
    } else if (a[AX_RX].present && a[AX_RY].present) {
        g->map.role[ROLE_RX] = AX_RX;
        g->map.role[ROLE_RY] = AX_RY;
        if (a[AX_Z].present && !a[AX_BRAKE].present) g->map.role[ROLE_L2] = AX_Z;
        if (a[AX_RZ].present && !a[AX_ACCEL].present) g->map.role[ROLE_R2] = AX_RZ;
    }
    if (a[AX_BRAKE].present) g->map.role[ROLE_L2] = AX_BRAKE;
    if (a[AX_ACCEL].present) g->map.role[ROLE_R2] = AX_ACCEL;
}

static char *trim(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = '\0';
    return s;
}

/* Applies one line of a mapping file. Returns 0 if it is not understood. */
static int map_line(generic_ctx *g, char *line)
{
    char *eq, *key, *val;
    unsigned n;
    size_t i;

    line = trim(line);
    if (!*line || *line == '#') return 1;
    if (strncmp(line, "invert ", 7) == 0) {
        val = trim(line + 7);
        for (i = 0; i < ROLE_N; i++)
            if (strcmp(val, k_roles[i]) == 0) { g->map.invert[i] = 1; return 1; }
        return 0;
    }
    eq = strchr(line, '=');
    if (!eq) return 0;
    *eq = '\0';
    key = trim(line);
    val = trim(eq + 1);

    if (sscanf(key, "button%u", &n) == 1 && n >= 1 && n <= MAX_BUTTONS) {
        for (i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; i++)
            if (strcmp(val, k_buttons[i].name) == 0) {
                g->map.button[n - 1] = k_buttons[i].bit;
                return 1;
            }
        return 0;
    }
    if (strcmp(key, "home") == 0) n = USAGE_HOME;
    else if (strcmp(key, "back") == 0) n = USAGE_BACK;
    else if (sscanf(key, "key%x", &n) != 1) n = 0;
    if (n) {
        int k;
        for (i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; i++)
            if (strcmp(val, k_buttons[i].name) == 0) {
                if ((k = key_slot(g, n)) >= 0) g->map.key[k] = k_buttons[i].bit;
                return k >= 0;
            }
        return 0;
    }
    if (strcmp(key, "hatup") == 0) {
        if (val[0] < '0' || val[0] > '7' || val[1]) return 0;
        g->map.hat_up = (uint8_t)(val[0] - '0');
        return 1;
    }
    for (i = 0; i < ROLE_N; i++) {
        size_t a;
        if (strcmp(key, k_roles[i]) != 0) continue;
        if (strcmp(val, "none") == 0) { g->map.role[i] = AX_NONE; return 1; }
        for (a = 0; a < AX_N; a++)
            if (strcmp(val, k_axes[a]) == 0) { g->map.role[i] = (uint8_t)a; return 1; }
        return 0;
    }
    return 0;
}

/* Built-in mappings for pads whose buttons are not
 * in either default order. The button numbers are the pads' HID button
 * usages, which follow the bit order of their reports. */
#define ANDROID_ORDER \
    "button1=cross\nbutton2=circle\nbutton3=none\nbutton4=square\nbutton5=triangle\n" \
    "button6=none\nbutton7=l1\nbutton8=r1\nbutton9=l2\nbutton10=r2\nbutton11=create\n" \
    "button12=options\nbutton13=ps\nbutton14=l3\nbutton15=r3\n"

/* PlayStation 2 pads on the common USB adapters (the order as in SDL's
 * GameControllerDB). */
#define PS2_FACE "button1=triangle\nbutton2=circle\nbutton3=cross\nbutton4=square\n" \
    "button9=create\nbutton10=options\nbutton11=l3\nbutton12=r3\n"

static const struct { uint16_t vid, pid; const char *map; } k_builtin[] = {
    { 0x0079, 0x0006, PS2_FACE "button5=l1\nbutton6=r1\nbutton7=l2\nbutton8=r2\n" },    /* DragonRise */
    { 0x0E8F, 0x0003, PS2_FACE "button5=l1\nbutton6=r1\nbutton7=l2\nbutton8=r2\n" },    /* GreenAsia */
    { 0x0810, 0x0003, PS2_FACE "button5=l2\nbutton6=r2\nbutton7=l1\nbutton8=r1\n" },    /* PantherLord */
    /* Android order, set explicitly in case the descriptor has fewer buttons */
    { 0xFFFF, 0x046E, ANDROID_ORDER },      /* GameSir G3s */
    { 0x05AC, 0x022D, ANDROID_ORDER },      /* GameSir G3s, alternate mode */
    { 0xFFFF, 0x046F, ANDROID_ORDER },      /* GameSir G4s */
    { 0x3537, 0x1022, ANDROID_ORDER },      /* GameSir G7 Pro */
    { 0xFFFF, 0x0450, ANDROID_ORDER },      /* GameSir T1s */
    { 0x05AC, 0x056B, ANDROID_ORDER },      /* GameSir T2a */
    { 0x20BC, 0x5501, ANDROID_ORDER },      /* Betop 2585N2 */
    { 0x2E2C, 0x0002, ANDROID_ORDER },      /* Bionik Vulkan */
    { 0x0079, 0x181C, ANDROID_ORDER },      /* LanShen X1Pro */
    { 0x2717, 0x3144, ANDROID_ORDER },      /* Xiaomi Mi Controller */
    { 0x1949, 0x0402, ANDROID_ORDER },      /* Amazon Fire / iPega */
    { 0x2DC8, 0x2100, ANDROID_ORDER },      /* 8BitDo SN30 Pro for Xbox Cloud */
    { 0x2DC8, 0x2101, ANDROID_ORDER },
    { 0x2DC8, 0x3012, ANDROID_ORDER },      /* 8BitDo Ultimate 2.4g */
    /* iPega: Android order with L3/R3 in the gaps (9-series) */
    { 0x1949, 0x0403, ANDROID_ORDER "button3=l3\nbutton6=r3\nbutton13=none\n" },
    { 0x05AC, 0x022C, ANDROID_ORDER "button3=l3\nbutton6=r3\nbutton13=none\n" },
    /* SteelSeries: start and select swapped, no home button */
    { 0x1038, 0x1412, ANDROID_ORDER "button11=none\nbutton12=options\nbutton13=create\n" },
    { 0x0111, 0x1420, ANDROID_ORDER "button11=none\nbutton12=options\nbutton13=create\n" },
    { 0x0111, 0x1431, ANDROID_ORDER "button11=none\nbutton12=options\nbutton13=create\n" },
    { 0x0111, 0x1419, ANDROID_ORDER "button11=none\nbutton12=options\nbutton13=create\n" },
    /* NVIDIA Shield (2017) */
    { 0x0955, 0x7214, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=l3\nbutton8=r3\nbutton9=options\n" },
    /* Razer Serval */
    { 0x1532, 0x0900, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\n"
                      "button10=r3\nbutton11=none\nbutton12=ps\nbutton13=create\n" },
    /* PowerA MOGA Hero, Pro, Pro 2 */
    { 0x20D6, 0x89E5, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\nbutton10=r3\n" },
    { 0x20D6, 0x0DAD, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\nbutton10=r3\n" },
    { 0x20D6, 0x6271, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\nbutton10=r3\n" },
    /* Atari VCS Modern */
    { 0x3250, 0x1002, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=l3\nbutton8=r3\nbutton9=create\n"
                      "button10=options\nbutton11=ps\n" },
    /* Hyperkin Scout (SNES layout: B bottom, A right, Y left, X top) */
    { 0x2E24, 0x200A, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton9=create\nbutton10=options\n" },
    /* Mocute 050 */
    { 0x04E8, 0x046E, "button1=cross\nbutton2=circle\nbutton3=square\nbutton4=triangle\n"
                      "button5=l1\nbutton6=r1\nbutton7=create\nbutton8=options\nbutton9=l3\n"
                      "button10=r3\nbutton11=l2\nbutton12=r2\n" },
};

static void builtin_map(generic_ctx *g, uint16_t vid, uint16_t pid)
{
    char buf[1024], *line, *next;
    size_t i;

    for (i = 0; i < sizeof k_builtin / sizeof k_builtin[0]; i++) {
        if (k_builtin[i].vid != vid || k_builtin[i].pid != pid) continue;
        snprintf(buf, sizeof buf, "%s", k_builtin[i].map);
        for (line = buf; line && *line; line = next) {
            next = strchr(line, '\n');
            if (next) *next++ = '\0';
            map_line(g, line);
        }
        return;
    }
}

static void load_map(generic_ctx *g, uint16_t vid, uint16_t pid, const char *dir)
{
    char path[300], line[160];
    FILE *f;
    int no = 0, exact = 1;

    if (!dir) return;
    /* Makers share ids: 1949:0402 is a dozen different pads. So a mapping made on
     * the panel goes by what the pad says of itself, too. */
    snprintf(path, sizeof path, "%s/%04X_%04X_%08X.map", dir, vid, pid, (unsigned)g->desc_crc);
    f = fopen(path, "r");
    if (!f) {
        exact = 0;
        snprintf(path, sizeof path, "%s/%04X_%04X.map", dir, vid, pid);
        f = fopen(path, "r");
    }
    if (!f) {
        snprintf(path, sizeof path, "%s/%04x_%04x.map", dir, vid, pid);
        f = fopen(path, "r");
    }
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        no++;
        if (no == 1 && !exact && strstr(line, "made on the panel")) {
            /* From before buttons were told from a mouse's: its numbers mean others. */
            fclose(f);
            unlink(path);
            log_line("map %s was made by an older version: not used", path);
            return;
        }
        if (!map_line(g, line)) log_line("map %s:%d: not understood", path, no);
    }
    fclose(f);
    g->own_map = 1;
    log_line("map %s loaded", path);
}

static uint32_t checksum(const uint8_t *d, int n)       /* CRC-32 */
{
    uint32_t c = ~0u;
    int i;

    while (n-- > 0) for (c ^= *d++, i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    return ~c;
}

/* What the pad says of itself: with it, its trouble can be repeated without it. */
static void log_descriptor(uint16_t vid, uint16_t pid, const uint8_t *desc, int len)
{
    char hex[2 * 48 + 1];
    int i, k;

    for (i = 0; i < len && i < 768; i += 48) {
        for (k = 0; k < 48 && i + k < len; k++) snprintf(hex + 2 * k, 3, "%02x", desc[i + k]);
        log_line("descriptor %04x:%04x %d/%d %s", vid, pid, i, len, hex);
    }
}

int generic_setup(void *ctx, const uint8_t *desc, int len,
                  uint16_t vid, uint16_t pid, const char *map_dir)
{
    generic_ctx *g = ctx;

    memset(g, 0, sizeof *g);
    log_descriptor(vid, pid, desc, len);
    if (!parse_descriptor(g, desc, len, 1)) {
        log_line("generic %04x:%04x: malformed HID descriptor", vid, pid);
        return 0;
    }
    if (!g->axis[AX_X].present && !g->axis[AX_HAT].present && g->nbuttons < 4) {
        memset(g, 0, sizeof *g);                /* it does not call itself a gamepad */
        parse_descriptor(g, desc, len, 0);
    }
    g->desc_crc = checksum(desc, len);
    if (!g->axis[AX_X].present && !g->axis[AX_HAT].present && g->nbuttons < 4) {
        log_line("generic %04x:%04x: no gamepad controls in the descriptor", vid, pid);
        return 0;
    }
    g->vid = vid;
    g->pid = pid;
    g->raw.hat = -1;
    memset(g->raw.axis, 128, 6);            /* sticks mostly; the first report tells */
    for (int a = 0; a < AX_HAT; a++) if (g->axis[a].present) g->raw.axes |= (uint16_t)(1u << a);
    default_mapping(g);
    builtin_map(g, vid, pid);
    load_map(g, vid, pid, map_dir);
    log_line("generic %04x:%04x: %d buttons, %d keys, axes%s%s%s%s%s%s%s%s, hat %s",
             vid, pid, g->nbuttons, g->nkeys,
             g->axis[AX_X].present ? " x" : "", g->axis[AX_Y].present ? " y" : "",
             g->axis[AX_Z].present ? " z" : "", g->axis[AX_RX].present ? " rx" : "",
             g->axis[AX_RY].present ? " ry" : "", g->axis[AX_RZ].present ? " rz" : "",
             g->axis[AX_BRAKE].present ? " brake" : "", g->axis[AX_ACCEL].present ? " accel" : "",
             g->axis[AX_HAT].present ? "yes" : "no");
    return 1;
}

/* ---- reading reports ------------------------------------------------------- */

static int32_t get_bits(const uint8_t *d, int len, const field *f)
{
    uint32_t v = 0;
    int i;

    if ((f->off + f->size + 7) / 8 > len || f->size == 0 || f->size > 32) return f->min;
    for (i = 0; i < f->size; i++) {
        int bit = f->off + i;
        if (d[bit >> 3] & (1 << (bit & 7))) v |= 1u << i;
    }
    if (f->min < 0 && f->size < 32 && (v & (1u << (f->size - 1))))
        v |= ~0u << f->size;                    /* sign-extend */
    return (int32_t)v;
}

static uint8_t to_byte(const field *f, int32_t v)
{
    int64_t span = (int64_t)f->max - f->min;
    int64_t s;

    if (span <= 0) return 128;
    s = ((int64_t)v - f->min) * 255 / span;
    return (uint8_t)(s < 0 ? 0 : s > 255 ? 255 : s);
}

/* The keys that an array field names are down, its others are up. */
static void read_array(generic_ctx *g, int a, const uint8_t *d, int len)
{
    uint32_t down = 0;
    int i, k;

    for (i = 0; i < g->array[a].count; i++) {
        field f = g->array[a].at;
        int32_t v;
        f.off = (uint16_t)(f.off + i * f.size);
        v = get_bits(d, len, &f) - f.min;
        if (v < 0 || (f.max > f.min && v > f.max - f.min)) continue;
        if (g->array[a].listed) {
            k = v < g->array[a].listed ? g->array[a].first + v : -1;
        } else {
            uint32_t u = (uint32_t)g->array[a].umin + (uint32_t)v;
            int known = g->nkeys;
            if (u > 0xFFFF || !is_key_page(g->array[a].page, (uint16_t)u)) continue;
            k = key_slot(g, (uint32_t)g->array[a].page << 16 | u);
            if (g->nkeys > known) log_line("generic %04x:%04x: has key %06x", g->vid, g->pid, (unsigned)g->key[k].usage);
        }
        if (k < 0) continue;
        g->key[k].array = (uint8_t)(a + 1);
        down |= 1u << k;
    }
    for (k = 0; k < g->nkeys; k++) if (g->key[k].array == a + 1) g->raw.keys &= ~(1u << k);
    g->raw.keys |= down;
}

/* 8BitDo's own names, in D-input mode. Their last two buttons are in a byte that
 * the descriptor may leave out (SDL_hidapi_8bitdo.c). */
static uint32_t extra_8bitdo(uint16_t pid, int n)
{
    int c2 = pid == 0x301B || pid == 0x301C || pid == 0x301D;

    switch (n) {
    case 3:  return EXTRA_NAMED + (c2 ? EX_L4 : EX_PR);
    case 6:  return EXTRA_NAMED + (c2 ? EX_R4 : EX_PL);
    case 17: return EXTRA_NAMED + EX_L4;
    case 18: return EXTRA_NAMED + EX_R4;
    default: return (uint32_t)n;
    }
}

/* The buttons and keys that are down and stand for nothing. */
static void note_extras(const generic_ctx *g, const uint8_t *rep, int len, pad_state *st)
{
    int i, bitdo = g->vid == 0x2DC8;

    st->extras.n = 0;
    for (i = 0; i < g->nbuttons; i++)
        if (g->button[i].present && !g->map.button[i] && (g->raw.buttons & 1u << i))
            extras_add(&st->extras, bitdo ? extra_8bitdo(g->pid, i + 1) : (uint32_t)(i + 1));
    for (i = 0; i < g->nkeys; i++)
        if (!g->map.key[i] && (g->raw.keys & 1u << i)) extras_add(&st->extras, g->key[i].usage);
    if (bitdo && !g->button[16].present && len > 10 && (rep[0] == 1 || rep[0] == 3 || rep[0] == 4) &&
        (g->pid == 0x6009 || g->pid == 0x6011 || g->pid == 0x6012)) {
        if (rep[10] & 1) extras_add(&st->extras, EXTRA_NAMED + EX_L4);
        if (rep[10] & 2) extras_add(&st->extras, EXTRA_NAMED + EX_R4);
    }
}

/* Reads one report. A pad may spread its controls over several reports
 * (the home button often has its own), so only the controls this report
 * carries are updated. */
static int generic_parse(void *ctx, const uint8_t *rep, int len, pad_state *st)
{
    const int whole = len;
    static const uint32_t dirs[8] = {
        PAD_UP, PAD_UP | PAD_RIGHT, PAD_RIGHT, PAD_DOWN | PAD_RIGHT,
        PAD_DOWN, PAD_DOWN | PAD_LEFT, PAD_LEFT, PAD_UP | PAD_LEFT,
    };
    generic_ctx *g = ctx;
    const uint8_t *d = rep;
    uint8_t rid = 0;
    uint8_t *out[ROLE_N] = { &st->lx, &st->ly, &st->rx, &st->ry, &st->l2, &st->r2 };
    uint32_t b = 0, mask = 0;
    int i, used = 0, trig[2] = { 0, 0 };

    if (g->has_ids) {
        if (len < 2) return PARSE_NONE;
        rid = rep[0];
        d = rep + 1;
        len--;
    }

    for (i = 0; i < AX_HAT; i++) {
        const field *f = &g->axis[i];
        if (!f->present || f->rid != rid) continue;
        g->raw.axis[i] = to_byte(f, get_bits(d, len, f));
        used = 1;
    }
    for (i = 0; i < ROLE_N; i++) {
        const field *f;
        uint8_t v;
        if (g->map.role[i] == AX_NONE) continue;
        f = &g->axis[g->map.role[i]];
        if (!f->present || f->rid != rid) continue;
        v = to_byte(f, get_bits(d, len, f));
        *out[i] = g->map.invert[i] ? (uint8_t)(255 - v) : v;
        if (i == ROLE_L2) trig[0] = 1;
        if (i == ROLE_R2) trig[1] = 1;
        used = 1;
    }
    for (i = 0; i < g->nbuttons; i++) {
        const field *f = &g->button[i];
        if (!f->present || f->rid != rid) continue;
        mask |= g->map.button[i];
        if (get_bits(d, len, f)) {
            b |= g->map.button[i];
            g->raw.buttons |= 1u << i;
        } else {
            g->raw.buttons &= ~(1u << i);
        }
        used = 1;
    }
    if (g->axis[AX_HAT].present && g->axis[AX_HAT].rid == rid) {
        const field *f = &g->axis[AX_HAT];
        int32_t h = get_bits(d, len, f) - f->min;
        mask |= PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
        g->raw.hat = (int8_t)(h >= 0 && h < 8 ? h : -1);
        if (h >= 0 && h < 8) b |= dirs[(h - g->map.hat_up) & 7];
        used = 1;
    }
    for (i = 0; i < g->nkeys; i++) {
        const field *f = &g->key[i].at;
        if (!f->present || f->rid != rid) continue;
        if (get_bits(d, len, f)) g->raw.keys |= 1u << i;
        else g->raw.keys &= ~(1u << i);
        used = 1;
    }
    for (i = 0; i < g->narrays; i++) {
        if (g->array[i].at.rid != rid) continue;
        read_array(g, i, d, len);
        used = 1;
    }
    for (i = 0; i < g->nkeys; i++) {
        mask |= g->map.key[i];
        if (g->raw.keys & (1u << i)) b |= g->map.key[i];
    }
    if (!used) return PARSE_NONE;

    /* Analog triggers also press L2/R2; digital-only ones fill the axis. */
    if (trig[0]) { mask |= PAD_L2; if (st->l2 > 0x20) b |= PAD_L2; }
    if (trig[1]) { mask |= PAD_R2; if (st->r2 > 0x20) b |= PAD_R2; }
    st->buttons = (st->buttons & ~mask) | b;
    if (g->map.role[ROLE_L2] == AX_NONE && (mask & PAD_L2)) st->l2 = b & PAD_L2 ? 255 : 0;
    if (g->map.role[ROLE_R2] == AX_NONE && (mask & PAD_R2)) st->r2 = b & PAD_R2 ? 255 : 0;
    note_extras(g, rep, whole, st);
    return PARSE_OK;
}

/* ---- the mapping, from outside --------------------------------------------- */

void generic_raw_get(const void *ctx, generic_raw *out) { *out = ((const generic_ctx *)ctx)->raw; }
void generic_map_get(const void *ctx, generic_map *out) { *out = ((const generic_ctx *)ctx)->map; }
void generic_map_set(void *ctx, const generic_map *map) { ((generic_ctx *)ctx)->map = *map; }
int  generic_map_is_own(const void *ctx) { return ((const generic_ctx *)ctx)->own_map; }

static const char *button_name(uint32_t bit)
{
    size_t i;

    for (i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; i++)
        if (k_buttons[i].bit == bit) return k_buttons[i].name;
    return "none";
}

/* For the technical log: a mapping made by hand can become a built-in one. */
static void log_map(const generic_ctx *g)
{
    char line[900];
    size_t n = 0;
    int i;

#define ADD(...) do { if (n < sizeof line) n += (size_t)snprintf(line + n, sizeof line - n, __VA_ARGS__); } while (0)
    line[0] = '\0';
    for (i = 0; i < g->nbuttons; i++)
        if (g->button[i].present) ADD(" %d=%s", i + 1, button_name(g->map.button[i]));
    for (i = 0; i < g->nkeys; i++) ADD(" key%06x=%s", (unsigned)g->key[i].usage, button_name(g->map.key[i]));
    for (i = 0; i < ROLE_N; i++)
        ADD(" %s=%s%s", k_roles[i], g->map.invert[i] ? "-" : "", g->map.role[i] < AX_N ? k_axes[g->map.role[i]] : "none");
    ADD(" hatup=%d", g->map.hat_up);
#undef ADD
    log_line("mapping of %04x:%04x (%08x):%s", g->vid, g->pid, (unsigned)g->desc_crc, line);
}

int generic_map_save(void *ctx, const char *map_dir)
{
    generic_ctx *g = ctx;
    char path[300], tmp[310];
    FILE *f;
    int i, ok;

    mkdir(map_dir, 0755);
    snprintf(path, sizeof path, "%s/%04X_%04X_%08X.map", map_dir, g->vid, g->pid, (unsigned)g->desc_crc);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = fopen(tmp, "w");
    if (!f) {
        log_line("map %s: cannot be written", tmp);
        return 0;
    }
    fprintf(f, "# %04x:%04x, made on the panel\n", g->vid, g->pid);
    for (i = 0; i < g->nbuttons; i++)
        if (g->button[i].present) fprintf(f, "button%d = %s\n", i + 1, button_name(g->map.button[i]));
    for (i = 0; i < g->nkeys; i++) fprintf(f, "key%06x = %s\n", (unsigned)g->key[i].usage, button_name(g->map.key[i]));
    if (g->axis[AX_HAT].present) fprintf(f, "hatup = %d\n", g->map.hat_up);
    for (i = 0; i < ROLE_N; i++) {
        fprintf(f, "%s = %s\n", k_roles[i], g->map.role[i] < AX_N ? k_axes[g->map.role[i]] : "none");
        if (g->map.invert[i]) fprintf(f, "invert %s\n", k_roles[i]);
    }
    ok = !ferror(f);
    if (fclose(f) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) {
        log_line("map %s: cannot be saved", path);
        unlink(tmp);
        return 0;
    }
    g->own_map = 1;
    log_line("map %s saved", path);
    log_map(g);
    return 1;
}

int generic_map_forget(void *ctx, const char *map_dir)
{
    generic_ctx *g = ctx;
    char path[300];

    snprintf(path, sizeof path, "%s/%04X_%04X_%08X.map", map_dir, g->vid, g->pid, (unsigned)g->desc_crc);
    unlink(path);
    snprintf(path, sizeof path, "%s/%04X_%04X.map", map_dir, g->vid, g->pid);
    unlink(path);
    snprintf(path, sizeof path, "%s/%04x_%04x.map", map_dir, g->vid, g->pid);
    unlink(path);
    default_mapping(g);
    builtin_map(g, g->vid, g->pid);
    g->own_map = 0;
    log_line("generic %04x:%04x: back to the built-in mapping", g->vid, g->pid);
    return 1;
}

/* ---- motors ----------------------------------------------------------------
 *
 * There is no common way. Two are known by sight: the Xbox pads' report 3 (eight
 * bytes of the force feedback page), which many others have taken over, and the
 * 8BitDo pads' report 5 (from SDL). A pad that shows neither is tried with the
 * Xbox report: one that does not know it ignores it. */

static int is_8bitdo_with_motors(const generic_ctx *g)
{
    static const uint16_t pids[] = {
        0x6000, 0x6100, 0x6001, 0x6101, 0x6002, 0x6102,     /* SF30 Pro, SN30 Pro, SN30 Pro+ */
        0x6003, 0x6006, 0x6009,                             /* Pro 2, Pro 3 */
        0x6011, 0x6012, 0x202F, 0x2067,                     /* Ultimate 2, 3, 3C+ */
    };
    size_t i;

    if (g->vid != 0x2DC8) return 0;
    for (i = 0; i < sizeof pids / sizeof pids[0]; i++)
        if (g->pid == pids[i]) return 1;
    return g->out5;
}

int generic_rumbles(const void *ctx)
{
    (void)ctx;
    return 1;
}

static int generic_output(void *ctx, const pad_output *o, uint8_t *b, int max)
{
    const generic_ctx *g = ctx;

    if (max < 9) return 0;
    memset(b, 0, 9);
    if (is_8bitdo_with_motors(g)) {
        b[0] = 0x05;
        b[1] = o->strong;
        b[2] = o->weak;
        return 5;
    }
    b[0] = 0x03;                                /* see xbox_output() */
    b[1] = 0x0F;
    b[4] = (uint8_t)(o->strong * 100 / 255);
    b[5] = (uint8_t)(o->weak * 100 / 255);
    b[6] = 0xFF;
    b[8] = 0xEB;
    return 9;
}

const pad_profile generic_profile = {
    "Generic HID", NULL, 0, generic_parse, generic_output, NULL, 0, 1000, NULL, 0, 20, 0,
};
