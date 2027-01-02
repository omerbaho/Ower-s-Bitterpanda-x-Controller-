/* What a game plays on the controller's own speaker, taken where the game hands it over:
 * the second part of trigger_fx.c, which has done the first steps by then. The daemon that
 * plays it makes nothing of it for a pad that is not Sony's (seen on a real PS5), so there
 * it cannot be had. As with the triggers: two functions in front of the library's. */

#include "../include/pad_sound_shared.h"
#include "../include/sound_source.h"
#include "pad_sound_code.h"

#define PS_UP(n)  (((n) + 15) & ~(size_t)15)
#define PS_AT1    PS_UP(sizeof(ps_set_code))
#define PS_AT2    (PS_AT1 + PS_UP(sizeof(ps_create_code)))
#define PS_AT3    (PS_AT2 + PS_UP(sizeof(ps_out_code)))
#define PS_ALL    (PS_AT3 + sizeof(ps_outs_code))
#define PS_KINDS  4
static const size_t ps_at[PS_KINDS] = { 0, PS_AT1, PS_AT2, PS_AT3 };
static const unsigned char *const ps_code[PS_KINDS] = { ps_set_code, ps_create_code, ps_out_code, ps_outs_code };
static const size_t ps_size[PS_KINDS] = { sizeof(ps_set_code), sizeof(ps_create_code), sizeof(ps_out_code), sizeof(ps_outs_code) };
#define PS_STEP   (64 * 1024)
#define PS_MOST   (96ull << 20)
#define PS_SMALL  (4ull << 20)                  /* pieces up to here are looked at in any case */
#define PS_OLD_SPEAKER 0x204
#define PS_SPEAKER 3                            /* the port's type */
#define PS_ON_PAD  4                            /* ... and where its sound goes to */

#define PS_SLOTS 24
enum { P_OFF, P_SCAN, P_WAIT, P_ON, P_FAILED };
static struct {
    int      step, at, slots, empty;
    uint64_t pos, scanned, native[PS_KINDS];    /* set, create, out, outs */
    uint64_t map, state;                        /* mmap, sceAudioOut2PortGetState */
    uint8_t  order[REGIONS];
    long     from;
    struct { uint64_t slot; int which; } slot[PS_SLOTS];
    uint64_t code, shared, area;
    long     next, look, said, read_at;
    uint64_t handle[PS_PORTS];
    int      age[PS_PORTS];
    uint32_t read, calls[PS_PORTS], per_s[PS_PORTS];
    float    sum[PS_PORTS], slope[PS_PORTS];
    int      chosen;                            /* from 1 */
    int      channels, floats, frames;
    int      guess, votes, loud;                /* how many channels, from the sound itself */
    uint32_t last[3];                           /* sums of the blocks before */
    uint32_t stale;
    int      tells;
} a;

static void ps_build(uint8_t *out, uint64_t shared)
{
    memset(out, 0xCC, PS_ALL);
    for (int i = 0; i < PS_KINDS; i++)
        memcpy(out + ps_at[i], ps_code[i], ps_size[i]);
    fill_in(out, PS_ALL, 0x1111111111111111ull, shared);
    fill_in(out, PS_ALL, 0x2222222222222222ull, a.native[0]);
    fill_in(out, PS_ALL, 0x3333333333333333ull, a.native[1]);
    fill_in(out, PS_ALL, 0x4444444444444444ull, a.map);
    fill_in(out, PS_ALL, 0x5555555555555555ull, a.state);
    fill_in(out, PS_ALL, 0x6666666666666666ull, a.native[2]);
    fill_in(out, PS_ALL, 0x7777777777777777ull, a.native[3]);
}

static void ps_fail(const char *reason)
{
    a.step = P_FAILED;
    if (trying)
        note('1');
    trying = false;
    log_line("pad's sound: %s: not available (%s)", g.title, reason);
}

/* For the log: what the game has loaded that could be it. */
static void ps_libraries(void)
{
    intptr_t proc = kernel_get_proc(g.pid);
    uint64_t at = proc ? (uint64_t)kernel_getlong(proc + 0x3e8) : 0;
    char path[96], line[700];
    int n = 0;

    at = at ? (uint64_t)kernel_getlong((intptr_t)at) : 0;
    for (int i = 0; at && i < 200; i++) {
        uint64_t o[2];
        const char *name = path;
        if (kernel_copyout((intptr_t)at, o, sizeof(o)) || kernel_copyout((intptr_t)o[1], path, sizeof(path)))
            break;
        path[sizeof(path) - 1] = 0;
        for (const char *p = path; *p; p++)
            if (*p == '/')
                name = p + 1;
        if (n + 64 > (int)sizeof(line)) {
            log_line("pad's sound: loaded:%s", line);
            n = 0;
        }
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %.50s", name);
        at = o[0];
    }
    if (n)
        log_line("pad's sound: loaded:%s", line);
}

static uint64_t ps_symbol(uint32_t h, const char *name)
{
    intptr_t v = kernel_dynlib_dlsym(g.pid, h, name);
    return v > 0 ? (uint64_t)v : 0;
}

static void ps_begin(long now)
{
    static const char *const kernels[] = { "libkernel.sprx", "libkernel_sys.sprx", "libkernel_web.sprx" };
    static const char *const libs[] = { "libSceAudioOut.sprx", "libSceAudioOut2.sprx", "libSceAudioOut.native.sprx", "libSceAudioOut2.native.sprx" };
    uint32_t h = 0;

    if (now < a.next)
        return;
    a.next = now + 1500;
    if (!a.from)
        a.from = now;
    for (int i = 0; i < 4; i++) {
        if (kernel_dynlib_handle(g.pid, libs[i], &h))
            continue;
        if (!a.native[0]) a.native[0] = ps_symbol(h, "sceAudioOut2PortSetAttributes");
        if (!a.native[1]) a.native[1] = ps_symbol(h, "sceAudioOut2PortCreate");
        if (!a.state) a.state = ps_symbol(h, "sceAudioOut2PortGetState");
        if (!a.native[2]) a.native[2] = ps_symbol(h, "sceAudioOutOutput");
        if (!a.native[3]) a.native[3] = ps_symbol(h, "sceAudioOutOutputs");
    }
    for (int i = 0; i < 3 && !a.map; i++)
        if (!kernel_dynlib_handle(g.pid, kernels[i], &h))
            a.map = ps_symbol(h, "mmap");
    if (!a.state)
        a.native[0] = a.native[1] = 0;
    if (!a.map || (!a.native[0] && !a.native[2])) {
        if (now - a.from < 60000)                       /* not loaded yet */
            return;
        ps_libraries();
        ps_fail("functions");
        return;
    }
    modules();
    log_line("pad's sound: %s, process %d, functions %d %d %d %d, %d pieces", g.title, (int)g.pid, a.native[0] != 0, a.native[1] != 0,
             a.native[2] != 0, a.native[3] != 0, g.m);
    /* The small pieces first: what leads to the libraries is in one of them. */
    for (int i = 0; i < g.m; i++) {
        int k = i;
        uint64_t size = g.r[i].to - g.r[i].from;
        for (; k > 0 && g.r[a.order[k - 1]].to - g.r[a.order[k - 1]].from > size; k--)
            a.order[k] = a.order[k - 1];
        a.order[k] = (uint8_t)i;
    }
    a.step = P_SCAN;
    a.next = 0;
    a.pos = g.m ? g.r[a.order[0]].from : 0;
}

/* The code of an earlier run of this program. */
static bool ps_ours(uint64_t va, int which)
{
    static uint8_t code[PS_ALL], want[PS_ALL];
    uint64_t at = va - ps_at[which], shared;
    size_t k = 0;
    PsShared s;

    while (k + 8 <= ps_size[0] && memcmp(ps_set_code + k, "\x11\x11\x11\x11\x11\x11\x11\x11", 8) != 0)
        k++;
    if (!game_mem(at, code, sizeof(code), false))
        return false;
    memcpy(&shared, code + k, 8);
    ps_build(want, shared);
    if (memcmp(code, want, sizeof(code)) != 0 || !game_mem(shared, &s, sizeof(s), false) || s.magic != PS_MAGIC)
        return false;
    a.code = at;
    a.shared = shared;
    return true;
}

static void ps_scan(void)
{
    static uint64_t part[PS_STEP / 8];
    uint64_t n, to = 0;

    while (a.at < g.m) {
        int i = a.order[a.at];
        to = g.r[i].to;
        if (!(g.r[i].prot & KVME_PROT_EXEC) && a.pos < to && (to - g.r[i].from <= PS_SMALL || !a.slots || a.pos != g.r[i].from))
            break;
        if (++a.at < g.m)
            a.pos = g.r[a.order[a.at]].from;
    }
    if (a.at >= g.m || a.scanned >= PS_MOST) {
        int have = 0;
        for (int i = 0; i < a.slots; i++)
            have |= 1 << a.slot[i].which;
        log_line("pad's sound: %d entries, kinds %#x, %s, %lu KB looked at", a.slots, have, a.code ? "ours already" : "new",
                 (unsigned long)(a.scanned >> 10));
        if (!(have & 5))
            ps_fail("import");
        else
            a.step = P_WAIT;
        return;
    }
    n = to - a.pos < sizeof(part) ? to - a.pos : sizeof(part);
    if (game_mem(a.pos, part, (size_t)n, false))
        for (uint64_t i = 0; i < n / 8; i++) {
            uint64_t v = part[i];
            int which = -1;
            if (v < 0x10000 || v >> 47)
                continue;
            for (int k = 0; k < PS_KINDS && which < 0; k++)
                if (v == a.native[k] || (a.code && v == a.code + ps_at[k]))
                    which = k;
            for (int k = 0; k < g.m && which < 0 && !a.code && (v & 15) == 0; k++)
                if ((g.r[k].prot & KVME_PROT_EXEC) && v < g.r[k].to && g.r[k].to - v < PAGE) {
                    uint8_t head[24];
                    if (!game_mem(v, head, 24, false))
                        break;
                    for (int w = 0; w < PS_KINDS && which < 0; w++)
                        if (memcmp(head, ps_code[w], 10) == 0 && ps_ours(v, w))
                            which = w;
                    break;
                }
            if (which >= 0 && a.slots < PS_SLOTS) {
                a.slot[a.slots].slot = a.pos + i * 8;
                a.slot[a.slots++].which = which;
            }
        }
    a.scanned += n;
    a.pos += n;
}

/* Empty ends of pages, in the program or in a library of its own. */
static bool ps_room(uint64_t *code, uint64_t *shared)
{
    static uint8_t page[PAGE];

    *code = 0;
    *shared = g.shared ? g.shared - 64 : 0;
    for (int i = 0; i < g.m; i++) {
        bool exec = g.r[i].prot & KVME_PROT_EXEC, write = g.r[i].prot & KVME_PROT_WRITE;
        uint64_t last = g.r[i].to - PAGE;
        size_t at;
        if (!(exec ? !*code : write && !*shared) || g.r[i].to - g.r[i].from < PAGE || !game_mem(last, page, PAGE, false))
            continue;
        if (exec) {
            at = trigger_fx_room(page, PAGE, PS_ALL);
            *code = at ? last + at : 0;
        } else if (trigger_fx_room(page, PAGE, 512)) {
            *shared = g.r[i].to - GUARD - 64;
        }
    }
    return *code && *shared;
}

static void ps_install(long now)
{
    static uint8_t code[PS_ALL], check[PS_ALL];
    uint8_t empty[sizeof(PsShared)] = { 0 }, is[sizeof(PsShared)];
    uint64_t at, shared;
    PsShared s = { .magic = PS_MAGIC, .on = 1 };

    if (!a.code) {
        if (!ps_room(&at, &shared) || !game_mem(shared, is, sizeof(is), false) || memcmp(is, empty, sizeof(is)) != 0) {
            ps_fail(a.empty ? "memory in use" : "no room");
            return;
        }
        if (a.empty++ < 3) {
            a.next = now + 600;
            return;
        }
        trying = true;
        note('t');
        ps_build(code, shared);
        if (!game_mem(shared, &s, sizeof(s), true) || !game_mem(at, code, sizeof(code), true) ||
            !game_mem(at, check, sizeof(check), false) || memcmp(code, check, sizeof(code)) != 0) {
            ps_fail("write");
            return;
        }
        a.code = at;
        a.shared = shared;
        for (int i = 0; i < a.slots; i++) {
            uint64_t v = 0, to = a.code + ps_at[a.slot[i].which];
            if (!game_mem(a.slot[i].slot, &v, 8, false) || v != a.native[a.slot[i].which] ||
                !game_mem(a.slot[i].slot, &to, 8, true)) {
                uint32_t no = 0;
                game_mem(a.shared + offsetof(PsShared, on), &no, sizeof(no), true);
                ps_fail("entry");
                return;
            }
        }
    }
    game_mem(a.shared + offsetof(PsShared, on), &s.on, sizeof(s.on), true);
    a.step = P_ON;
    a.look = a.said = since = now;
    log_line("pad's sound: %s: listening", g.title);
}

static float ps_sample(const uint8_t *d, int floats, int i)
{
    float f;
    int16_t v;

    if (floats) {
        memcpy(&f, d + 4 * i, 4);
        return f > -8.0f && f < 8.0f ? f : 0;
    }
    memcpy(&v, d + 2 * i, 2);
    return (float)v / 32768.0f;
}

/* Floats, or 16 bits? As floats, two sound samples of 16 bits are mostly nonsense. */
static int ps_is_float(const uint8_t *d, int n)
{
    int odd = 0, any = 0;

    for (int i = 0; i < n; i++) {
        uint32_t v;
        int e;
        memcpy(&v, d + 4 * i, 4);
        e = (int)(v >> 23 & 0xFF);
        if (!v)
            continue;
        any++;
        odd += e < 127 - 40 || e > 129;
    }
    return any < 4 ? -1 : odd * 4 < any;
}

/* Which of the game's ports is it? */
static void ps_ports(long now)
{
    static PsPort p[PS_PORTS];
    float best = 0;
    int one = 0, shown = 0;
    long dt = now - a.look;
    bool tell = (a.tells == 0 && now - a.said > 4000) || (a.tells < 3 && now - a.said > 45000) || now - a.said > 600000;

    a.look = now;
    if (!game_mem(a.area + offsetof(PsArea, port), p, sizeof(p), false))
        return;
    for (int i = 0; i < PS_PORTS && p[i].handle; i++) {
        uint16_t output;
        int ch = p[i].format != ~0u ? (int)(p[i].format >> 8 & 15) : p[i].state[2], f;
        float like;
        memcpy(&output, p[i].state, 2);
        if (p[i].type >> 8 == 2)
            ch = 1;                             /* the older library does not tell: see ps_channels() */
        a.per_s[i] = dt > 0 ? (uint32_t)((uint64_t)(p[i].calls - a.calls[i]) * 1000 / (uint64_t)dt) : 0;
        if (p[i].handle != a.handle[i] || p[i].calls <= a.calls[i]) {       /* new, or still */
            a.handle[i] = p[i].handle;
            a.age[i] = 0;
            a.per_s[i] = 0;
        } else {
            a.age[i]++;
        }
        a.calls[i] = p[i].calls;
        f = p[i].format != ~0u ? (p[i].format & 0x7F) != 1 : ps_is_float(p[i].sample, 16);
        if (f >= 0 && ch >= 1 && ch <= 8)
            for (int k = ch; k < (f ? 16 : 32); k++) {
                float v = ps_sample(p[i].sample, f, k), was = ps_sample(p[i].sample, f, k - ch);
                a.sum[i] += v < 0 ? -v : v;
                a.slope[i] += v < was ? was - v : v - was;
            }
        like = a.sum[i] > 0.001f ? a.slope[i] / a.sum[i] : 0;
        if (tell && (i < 2 || a.sum[i] > 0.001f) && shown++ < 12)
            log_line("pad's sound: port %d: type %d, format %#x, output %#x, %d channels, %u a second, %d of 1000, slope %d%%, set %#x, volume %08x",
                     i + 1, p[i].type == ~0u ? -1 : (int)p[i].type, p[i].format, output, p[i].state[2], a.per_s[i],
                     (int)(a.sum[i] * 1000), (int)(like * 100), p[i].seen, p[i].volume[0]);
        if (ch < 1 || ch > 2 || a.age[i] < 2)
            continue;
        /* Opened before we were there: the speaker is the one with one channel. What makes
         * the pad vibrate has two and goes to the pad; all others have two and go to the TV,
         * and so does the speaker's for a pad that the PS5 takes for one without a speaker
         * (Astro Bot with a virtual pad: output 0x81, one channel, beside 22 others). */
        if (p[i].type == PS_SPEAKER || p[i].type == PS_OLD_SPEAKER)
            like = 1000;                        /* said by the game itself */
        else if (p[i].type != ~0u || p[i].state[2] != 1)
            continue;
        else
            like = 1;
        if (like > best) {
            best = like;
            one = i + 1;
        }
    }
    if (tell) {
        a.said = now;
        a.tells++;
    }
    if (one && (a.chosen != one || !a.channels)) {
        const PsPort *q = &p[one - 1];
        uint32_t w = (uint32_t)one, r = a.per_s[one - 1];
        a.channels = q->format != ~0u ? (int)(q->format >> 8 & 15) : q->state[2] ? q->state[2] : 1;
        a.floats = q->format != ~0u ? (q->format & 0x7F) != 1 : -1;
        a.frames = r > 300 ? 128 : r > 150 ? 256 : r > 70 ? 512 : 1024;
        a.chosen = one;
        a.guess = q->format == ~0u;
        a.votes = a.loud = 0;
        game_mem(a.area + offsetof(PsArea, written), &a.read, 4, false);
        game_mem(a.area + offsetof(PsArea, wanted), &w, 4, true);
        log_line("pad's sound: port %d it is: %d channels, %d frames (%u a second), %s", one, a.channels, a.frames, r,
                 a.floats < 0 ? "numbers not known yet" : a.floats ? "floats" : "16 bits");
    }
}

/* One channel or two in turns? Neighbours that belong together are alike. */
static void ps_channels(const uint8_t *d, int n)
{
    float pair = 0, next = 0;

    for (int i = 0; i + 2 < n; i += 2) {
        float x = ps_sample(d, a.floats, i), y = ps_sample(d, a.floats, i + 1), z = ps_sample(d, a.floats, i + 2);
        pair += x < y ? y - x : x - y;
        next += y < z ? z - y : y - z;
    }
    if (pair + next < 0.5f)
        return;
    a.votes += pair < 0.4f * next;
    if (++a.loud == 6) {
        a.channels = a.votes >= 4 ? 2 : 1;
        a.guess = 0;
        log_line("pad's sound: %d channels by its sound", a.channels);
    }
}

static void ps_read(long now)
{
    static struct { uint32_t seq, bytes, volume[2], seen, pad; uint8_t d[PS_BYTES]; } b;
    static float out[2 * 1024];
    uint32_t w = 0;

    if (!game_mem(a.area + offsetof(PsArea, written), &w, 4, false))
        return;
    if (w - a.read > PS_BLOCKS - 4)
        a.read = w > 4 ? w - 4 : 0;
    for (; a.read != w; a.read++) {
        int n;
        uint32_t sum = 0;
        float volume[2] = { 1, 1 };
        if (!game_mem(a.area + offsetof(PsArea, block) + (uint64_t)(a.read % PS_BLOCKS) * sizeof(b), &b, sizeof(b), false))
            return;
        if (b.seq != a.read || b.bytes > PS_BYTES)
            continue;
        if (a.floats < 0 && (a.floats = ps_is_float(b.d, (int)(b.bytes < 512 ? b.bytes : 512) / 4)) < 0)
            continue;
        n = (int)b.bytes / (a.channels * (a.floats ? 4 : 2));
        n = n > a.frames ? a.frames : n;
        if (b.seen & 2)
            for (int c = 0; c < 2; c++) {
                float v;
                memcpy(&v, &b.volume[c], 4);
                volume[c] = v >= 0 && v <= 4.0f ? v : 0;
            }
        /* A buffer that is handed over again and again is an old one: the game has
         * nothing to say. They come in turns, two or three of them. */
        for (int i = 0; i + 4 <= n * a.channels * (a.floats ? 4 : 2); i += 4) {
            uint32_t v;
            memcpy(&v, b.d + i, 4);
            sum = (sum << 5 | sum >> 27) ^ v;
        }
        if (sum && (sum == a.last[0] || sum == a.last[1] || sum == a.last[2])) {
            a.stale++;
            memset(out, 0, sizeof(out));
            sound_speaker_put(out, n, now);
            continue;
        }
        a.last[2] = a.last[1];
        a.last[1] = a.last[0];
        a.last[0] = sum;
        if (a.guess)
            ps_channels(b.d, 512);
        for (int i = 0; i < n; i++) {
            out[2 * i] = ps_sample(b.d, a.floats, a.channels * i) * volume[0];
            out[2 * i + 1] = ps_sample(b.d, a.floats, a.channels * i + a.channels - 1) * volume[a.channels - 1];
        }
        sound_speaker_put(out, n, now);
    }
}

static void ps_poll(long now)
{
    if (a.step == P_OFF) {
        if (ps_wanted)
            ps_begin(now);
    } else if (a.step == P_SCAN) {
        ps_scan();
    } else if (a.step == P_WAIT && now >= a.next) {
        ps_install(now);
    } else if (a.step == P_ON && ps_wanted) {
        if (!a.area) {
            PsShared s;
            if (now - a.look < 500)
                return;
            a.look = now;
            if (!game_mem(a.shared, &s, sizeof(s), false) || s.magic != PS_MAGIC) {
                ps_fail("gone");
            } else if (s.area) {
                a.area = s.area;
            } else if (now - a.said > 30000) {
                a.said = now;
                log_line("pad's sound: nothing yet (%s)", s.tried ? "the game got no memory" : "the game plays nothing this way");
            }
            return;
        }
        if (now - a.look >= 500)
            ps_ports(now);
        if (a.chosen && now - a.read_at >= 10) {
            a.read_at = now;
            ps_read(now);
        }
    }
}

static void ps_off(void)
{
    uint32_t no = 0;

    if (a.step == P_ON && tables_of(g.pid, NULL) == g.cr3)
        game_mem(a.shared + offsetof(PsShared, on), &no, sizeof(no), true);
    memset(&a, 0, sizeof(a));
}

void pad_sound_want(bool on) { ps_wanted = on; }
void pad_sound_all(bool on)
{
    if (ps_all && !on && g.step == PLAIN) {
        ps_off();
        g.step = OFF;
    }
    ps_all = on;
}
bool pad_sound_has(void) { return a.step == P_ON && a.chosen; }
