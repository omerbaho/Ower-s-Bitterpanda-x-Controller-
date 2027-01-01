#include "../include/remap.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define ENTRIES 32

typedef struct { int slot; uint16_t vid, pid; uint8_t to[REMAP_N]; bool used; } Entry;

static Entry entries[ENTRIES];
static char  file[128];

static Entry *find(int slot, uint16_t vid, uint16_t pid)
{
    for (int i = 0; i < ENTRIES; i++)
        if (entries[i].used && entries[i].slot == slot && entries[i].vid == vid && entries[i].pid == pid)
            return &entries[i];
    return NULL;
}

static bool own(const uint8_t to[REMAP_N])
{
    for (int b = 0; b < REMAP_N; b++)
        if (to[b] != b)
            return false;
    return true;
}

/* A line a controller: slot vid pid and one letter a button, 'a' + target. */
static void save(void)
{
    FILE *f = file[0] ? fopen(file, "w") : NULL;

    if (!f)
        return;
    for (int i = 0; i < ENTRIES; i++) {
        const Entry *e = &entries[i];
        if (!e->used)
            continue;
        fprintf(f, "%d %04x %04x ", e->slot, e->vid, e->pid);
        for (int b = 0; b < REMAP_N; b++)
            fputc('a' + e->to[b], f);
        fputc('\n', f);
    }
    fclose(f);
}

void remap_load(const char *path)
{
    char line[80], map[32];
    unsigned vid, pid;
    int slot, n = 0;
    FILE *f;

    snprintf(file, sizeof(file), "%s", path);
    memset(entries, 0, sizeof(entries));
    if (!(f = fopen(path, "r")))
        return;
    while (n < ENTRIES && fgets(line, sizeof(line), f)) {
        Entry *e = &entries[n];
        bool ok = sscanf(line, "%d %x %x %31s", &slot, &vid, &pid, map) == 4 && strlen(map) == REMAP_N;
        for (int b = 0; ok && b < REMAP_N; b++) {
            ok = map[b] >= 'a' && map[b] <= 'a' + REMAP_NONE;
            e->to[b] = (uint8_t)(map[b] - 'a');
        }
        if (!ok)
            continue;
        e->slot = slot;
        e->vid = (uint16_t)vid;
        e->pid = (uint16_t)pid;
        e->used = true;
        n++;
    }
    fclose(f);
}

const uint8_t *remap_get(int slot, uint16_t vid, uint16_t pid)
{
    Entry *e = find(slot, vid, pid);
    return e ? e->to : NULL;
}

void remap_set(int slot, uint16_t vid, uint16_t pid, int from, int to)
{
    Entry *e = find(slot, vid, pid);

    if (from < 0 || from >= REMAP_N || to < 0 || to > REMAP_NONE)
        return;
    if (!e) {
        if (from == to)
            return;
        for (int i = 0; i < ENTRIES && !e; i++)
            if (!entries[i].used)
                e = &entries[i];
        if (!e)
            e = &entries[0];        /* full: the first makes way */
        e->slot = slot;
        e->vid = vid;
        e->pid = pid;
        e->used = true;
        for (int b = 0; b < REMAP_N; b++)
            e->to[b] = (uint8_t)b;
    }
    e->to[from] = (uint8_t)to;
    if (own(e->to))
        e->used = false;
    save();
}

void remap_reset(int slot, uint16_t vid, uint16_t pid)
{
    Entry *e = find(slot, vid, pid);

    if (e) {
        e->used = false;
        save();
    }
}

void remap_apply(int slot, uint16_t vid, uint16_t pid, NormalizedInput *in)
{
    Entry *e = find(slot, vid, pid);
    if (!e)
        return;

    bool *const digital[REMAP_N] = {
        &in->cross, &in->circle, &in->square, &in->triangle, &in->l1, &in->r1, NULL, NULL,
        &in->l3, &in->r3, &in->dpad_up, &in->dpad_down, &in->dpad_left, &in->dpad_right,
        &in->options, &in->create, &in->ps_button, &in->touchpad,
    };
    uint8_t was[REMAP_N], now[REMAP_N] = { 0 };

    for (int b = 0; b < REMAP_N; b++)
        was[b] = digital[b] && *digital[b] ? 255 : 0;
    was[6] = in->l2_analog;
    was[7] = in->r2_analog;
    for (int b = 0; b < REMAP_N; b++)
        if (e->to[b] < REMAP_N && was[b] > now[e->to[b]])
            now[e->to[b]] = was[b];
    for (int b = 0; b < REMAP_N; b++)
        if (digital[b])
            *digital[b] = now[b] > 128;
    in->l2_analog = now[6];
    in->r2_analog = now[7];
}

/* ---- the extra buttons ----------------------------------------------------- */

#define USES  64
#define SEEN  16
#define CODES 16

static struct { uint16_t vid, pid; uint32_t code, mask; } uses[USES];
static int  n_uses;
static struct { uint16_t vid, pid; uint8_t n; uint32_t code[CODES]; } seen[SEEN];
static char uses_file[128];
static struct { uint8_t n; uint32_t code[EXTRAS_MAX]; } raw_held[EXTRA_PLACES];     /* taught ones that are down */

const char *extras_name(uint32_t code)
{
    static const char *const names[EX_N] = {
        "M1", "M2", "M3", "M4", "C", "Z", "LM", "RM", "O", "P1", "P2", "P3", "P4", "L4", "R4", "L5", "R5", "L6", "R6",
        "L7", "R7", "L8", "R8", "M", "PL", "PR", "GL", "GR", "L SL", "L SR", "R SL", "R SR", "Fn L", "Fn R", "LB", "RB",
        "Share", "Mute",
    };
    return code >= EXTRA_NAMED && code < EXTRA_NAMED + EX_N ? names[code - EXTRA_NAMED] : "";
}

void extras_load(const char *path)
{
    char line[80];
    unsigned vid, pid, code, mask;
    FILE *f;

    snprintf(uses_file, sizeof(uses_file), "%s", path);
    n_uses = 0;
    memset(seen, 0, sizeof(seen));
    memset(raw_held, 0, sizeof(raw_held));
    if (!(f = fopen(path, "r")))
        return;
    while (n_uses < USES && fgets(line, sizeof(line), f))
        if (sscanf(line, "%x %x %x %x", &vid, &pid, &code, &mask) == 4 && vid < 0x10000 && pid < 0x10000 &&
            mask && mask < 1u << REMAP_N) {
            uses[n_uses].vid = (uint16_t)vid;
            uses[n_uses].pid = (uint16_t)pid;
            uses[n_uses].code = code;
            uses[n_uses++].mask = mask;
        }
    fclose(f);
}

static int use_of(uint16_t vid, uint16_t pid, uint32_t code)
{
    for (int i = 0; i < n_uses; i++)
        if (uses[i].vid == vid && uses[i].pid == pid && uses[i].code == code)
            return i;
    return -1;
}

bool extras_set(uint16_t vid, uint16_t pid, uint32_t code, uint32_t mask)
{
    int i = use_of(vid, pid, code);
    FILE *f;

    if (!code || mask >= 1u << REMAP_N)
        return false;
    if (!mask) {
        if (i >= 0)
            uses[i] = uses[--n_uses];
        for (int k = 0; (code & EXTRA_RAW) && k < EXTRA_PLACES; k++)
            raw_held[k].n = 0;                          /* it may not be looked at any more */
    } else {
        if (i < 0) {
            if (n_uses == USES)
                return false;
            i = n_uses++;
        }
        uses[i].vid = vid;
        uses[i].pid = pid;
        uses[i].code = code;
        uses[i].mask = mask;
    }
    if (uses_file[0] && (f = fopen(uses_file, "w"))) {
        for (i = 0; i < n_uses; i++)
            fprintf(f, "%04x %04x %x %x\n", uses[i].vid, uses[i].pid, (unsigned)uses[i].code, (unsigned)uses[i].mask);
        fclose(f);
    }
    return true;
}

void extras_note(uint16_t vid, uint16_t pid, const Extras *e)
{
    int s = 0;

    if (!e->n)
        return;
    while (s < SEEN && seen[s].n && (seen[s].vid != vid || seen[s].pid != pid))
        s++;
    if (s == SEEN)
        return;
    seen[s].vid = vid;
    seen[s].pid = pid;
    for (int k = 0; k < e->n && k < EXTRAS_MAX; k++) {
        int i = 0;
        while (i < seen[s].n && seen[s].code[i] != e->code[k])
            i++;
        if (i == seen[s].n && i < CODES)
            seen[s].code[seen[s].n++] = e->code[k];
    }
}

/* What a model is known to have, before any is pressed. */
static int known(uint16_t vid, uint16_t pid, bool usb, uint8_t out[8])
{
#define HAS(...) do { const uint8_t h_[] = { __VA_ARGS__ }; memcpy(out, h_, sizeof(h_)); return (int)sizeof(h_); } while (0)
    if (vid == 0x045E && (pid == 0x02E3 || pid == 0x0B00 || pid == 0x0B05 || pid == 0x0B22)) HAS(EX_P1, EX_P2, EX_P3, EX_P4);
    if (usb && vid == 0x045E && pid == 0x0B12) HAS(EX_SHARE);
    if (vid == 0x054C && pid == 0x0DF2) HAS(EX_LB, EX_RB, EX_FNL, EX_FNR);
    if (vid == 0x057E && pid == 0x2069) HAS(EX_GL, EX_GR);
    if (vid == 0x04B4 && pid == 0x2412) HAS(EX_M1, EX_M2, EX_M3, EX_M4, EX_C, EX_Z);
    if (vid == 0x37D7) HAS(EX_M1, EX_M2, EX_M3, EX_M4, EX_LM, EX_RM);
    if (vid == 0x3537 && (pid == 0x10B8 || pid == 0x103C)) HAS(EX_L4, EX_R4, EX_L5, EX_R5);
    if (vid == 0x2DC8 && (pid == 0x6003 || pid == 0x6006)) HAS(EX_PL, EX_PR);
    if (vid == 0x2DC8 && (pid == 0x6009 || pid == 0x6011 || pid == 0x6012)) HAS(EX_L4, EX_R4, EX_PL, EX_PR);
    if (vid == 0x2DC8 && (pid == 0x301B || pid == 0x301C || pid == 0x301D)) HAS(EX_L4, EX_R4);
#undef HAS
    return 0;
}

static int put(ExtraUse *out, int n, int max, uint16_t vid, uint16_t pid, uint32_t code)
{
    int u = use_of(vid, pid, code);

    for (int i = 0; i < n; i++)
        if (out[i].code == code)
            return n;
    if (n == max)
        return n;
    out[n].code = code;
    out[n].mask = u < 0 ? 0 : uses[u].mask;
    return n + 1;
}

int extras_list(uint16_t vid, uint16_t pid, bool usb, ExtraUse *out, int max)
{
    uint8_t has[8];
    int n = 0, k = known(vid, pid, usb, has);

    for (int i = 0; i < k; i++)
        n = put(out, n, max, vid, pid, EXTRA_NAMED + has[i]);
    for (int i = 0; i < n_uses; i++)
        if (uses[i].vid == vid && uses[i].pid == pid)
            n = put(out, n, max, vid, pid, uses[i].code);
    for (int s = 0; s < SEEN; s++)
        if (seen[s].n && seen[s].vid == vid && seen[s].pid == pid)
            for (int i = 0; i < seen[s].n; i++)
                n = put(out, n, max, vid, pid, seen[s].code[i]);
    return n;
}

void extras_apply(uint16_t vid, uint16_t pid, NormalizedInput *in)
{
    uint32_t m = 0;
    bool *const digital[REMAP_N] = {
        &in->cross, &in->circle, &in->square, &in->triangle, &in->l1, &in->r1, NULL, NULL,
        &in->l3, &in->r3, &in->dpad_up, &in->dpad_down, &in->dpad_left, &in->dpad_right,
        &in->options, &in->create, &in->ps_button, &in->touchpad,
    };

    for (int i = 0; i < in->extras.n && i < EXTRAS_MAX; i++) {
        int u = use_of(vid, pid, in->extras.code[i]);
        if (u >= 0)
            m |= uses[u].mask;
    }
    for (int b = 0; b < REMAP_N; b++)
        if (digital[b] && m >> b & 1)
            *digital[b] = true;
    if (m >> 6 & 1) in->l2_analog = 255;
    if (m >> 7 & 1) in->r2_analog = 255;
}

/* ---- buttons taught on the panel ------------------------------------------- */

#define REST_MS    1500
#define QUIET_MS   500
#define GIVE_UP_MS 25000
#define REPORTS    4
#define BYTES      80

static struct {
    ExtraLesson l;
    uint16_t vid, pid;
    long     since;
    struct {
        bool    used;
        uint8_t id, len, now[BYTES], noisy[BYTES], turns[BYTES][8];
        long    at[BYTES];              /* when it changed */
    } r[REPORTS];
    uint32_t down, together, same;      /* ordinary buttons: held, in this press, in those before */
    int      presses;
    long     down_at;
    Extras   stuck;                     /* said to be held while nothing is touched */
} lesson = { .l = { .place = -1 } };

void extras_forget_place(int place)
{
    if (place >= 0 && place < EXTRA_PLACES)
        raw_held[place].n = 0;
    if (lesson.l.place == place)
        extras_teach(-1, 0, 0, 0);
}

void extras_teach(int place, uint16_t vid, uint16_t pid, long now)
{
    memset(&lesson, 0, sizeof(lesson));
    lesson.l.place = place;
    lesson.l.step = place < 0 ? XT_IDLE : XT_REST;
    lesson.vid = vid;
    lesson.pid = pid;
    lesson.since = now;
}

static void lesson_over(int step, uint32_t code)
{
    Extras e = { .n = code != 0, .code = { code } };

    lesson.l.step = step;
    lesson.l.code = code;
    if (step == XT_FOUND || step == XT_CHORD)
        extras_note(lesson.vid, lesson.pid, &e);        /* now the panel lists it */
}

static int bits(uint32_t v)
{
    int n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

static void lesson_raw(uint8_t id, const uint8_t *r, int len, long now)
{
    int k = 0;

    while (k < REPORTS && lesson.r[k].used && lesson.r[k].id != id) k++;
    if (k == REPORTS) return;
    if (len > BYTES) len = BYTES;
    if (!lesson.r[k].used) {
        lesson.r[k].used = true;
        lesson.r[k].id = id;
        lesson.r[k].len = (uint8_t)len;
        memcpy(lesson.r[k].now, r, (size_t)len);
        return;
    }
    for (int i = 0; i < len && i < lesson.r[k].len; i++) {
        uint8_t turned = r[i] ^ lesson.r[k].now[i];
        if (!turned) continue;
        lesson.r[k].now[i] = r[i];
        lesson.r[k].at[i] = now;
        if (lesson.l.step == XT_REST) lesson.r[k].noisy[i] = 1;     /* a counter, a sensor */
        for (int b = 0; b < 8; b++)
            if ((turned >> b & 1) && lesson.r[k].turns[i][b] < 255) lesson.r[k].turns[i][b]++;
    }
}

static bool noisy(int k, int i)
{
    if (i < 0 || i >= lesson.r[k].len) return false;
    if (lesson.r[k].noisy[i]) return true;
    for (int b = 0; b < 8; b++)
        if (lesson.r[k].turns[i][b] > 6) return true;
    return false;
}

static void lesson_step(long now)
{
    long t = now - lesson.since;

    if (lesson.l.step == XT_REST && t >= REST_MS) {
        lesson.l.step = XT_PRESS;
        lesson.since = now;
        for (int k = 0; k < REPORTS; k++) memset(lesson.r[k].turns, 0, sizeof(lesson.r[k].turns));
        return;
    }
    if (lesson.l.step != XT_PRESS) return;

    /* The pad presses ordinary buttons for it. */
    lesson.l.presses = lesson.presses;
    if (lesson.presses >= 3 && !lesson.down && now - lesson.down_at >= QUIET_MS) {
        bool one = bits(lesson.same) == 1;
        lesson_over(one ? XT_SINGLE : XT_CHORD, EXTRA_CHORD | lesson.same);
        return;
    }
    if (!lesson.presses && !lesson.down) {
        /* A bit that went on and off three times: six turns, or five if the first
         * report there was came while it was held. Beside a byte that changes by
         * itself it may be the upper half of a sensor's value: only if no other fits. */
        for (int near = 0; near < 2; near++)
            for (int k = 0; k < REPORTS; k++)
                for (int i = 0; lesson.r[k].used && i < lesson.r[k].len; i++) {
                    if (noisy(k, i) || (!near && (noisy(k, i - 1) || noisy(k, i + 1)))) continue;
                    for (int b = 0; b < 8; b++) {
                        int n = lesson.r[k].turns[i][b];
                        if (n && (n + 1) / 2 > lesson.l.presses) lesson.l.presses = (n + 1) / 2;
                        if ((n == 5 || n == 6) && now - lesson.r[k].at[i] >= QUIET_MS) {
                            uint32_t low = lesson.r[k].now[i] >> b & 1;
                            lesson_over(XT_FOUND, EXTRA_RAW | (uint32_t)lesson.r[k].id << 12 | (uint32_t)i << 4 | (uint32_t)b << 1 | low);
                            return;
                        }
                    }
                }
    }
    if (t >= GIVE_UP_MS)
        lesson_over(XT_NOTHING, 0);
}

ExtraLesson extras_lesson(long now)
{
    lesson_step(now);
    return lesson.l;
}

static bool raw_down(uint32_t code, uint8_t id, const uint8_t *r, int len, bool *here)
{
    int i = code >> 4 & 0xFF;

    *here = (code >> 12 & 0xFF) == id && i < len;
    return *here && ((r[i] >> (code >> 1 & 7) & 1) ^ (code & 1));
}

static bool raw_set(int place, uint32_t code, bool down)
{
    int i = 0;

    while (i < raw_held[place].n && raw_held[place].code[i] != code) i++;
    if (down == (i < raw_held[place].n)) return false;
    if (!down) raw_held[place].code[i] = raw_held[place].code[--raw_held[place].n];
    else if (raw_held[place].n < EXTRAS_MAX) raw_held[place].code[raw_held[place].n++] = code;
    else return false;
    return true;
}

bool extras_raw(int place, uint16_t vid, uint16_t pid, const uint8_t *r, int len, bool numbered, long now)
{
    /* without a number, reports are told apart by their length */
    uint8_t id = len < 1 ? 0 : numbered ? r[0] : (uint8_t)len;
    bool changed = false, here, down;

    if (place < 0 || place >= EXTRA_PLACES || len < 1) return false;
    if (lesson.l.place == place && (lesson.l.step == XT_REST || lesson.l.step == XT_PRESS)) {
        lesson_raw(id, r, len, now);
        lesson_step(now);
    }
    for (int i = 0; i < n_uses; i++)
        if ((uses[i].code & EXTRA_RAW) && uses[i].vid == vid && uses[i].pid == pid) {
            down = raw_down(uses[i].code, id, r, len, &here);
            changed |= here && raw_set(place, uses[i].code, down);
        }
    for (int s = 0; s < SEEN; s++)
        for (int i = 0; seen[s].vid == vid && seen[s].pid == pid && i < seen[s].n; i++)
            if (seen[s].code[i] & EXTRA_RAW) {
                down = raw_down(seen[s].code[i], id, r, len, &here);
                changed |= here && raw_set(place, seen[s].code[i], down);
            }
    return changed;
}

uint32_t extras_taught(int place, uint16_t vid, uint16_t pid, uint32_t down, Extras *e, long now)
{
    uint32_t best = 0, code;
    bool used = false;

    if (place < 0 || place >= EXTRA_PLACES) return 0;
    for (int i = 0; i < raw_held[place].n; i++)
        extras_add(e, raw_held[place].code[i]);

    if (lesson.l.place == place && lesson.l.step == XT_REST) {
        lesson.stuck = *e;
        if (down) lesson.since = now;                   /* not at rest */
        lesson_step(now);
    }
    if (lesson.l.place == place && lesson.l.step == XT_PRESS) {
        code = 0;                                       /* known already? */
        for (int i = 0; i < e->n && !code; i++) {
            code = e->code[i];
            for (int k = 0; k < lesson.stuck.n; k++)
                if (lesson.stuck.code[k] == e->code[i]) code = 0;
        }
        if (code) {
            lesson_over(XT_FOUND, code);
        } else {
            lesson.together |= down;
            if (lesson.down && !down) {
                lesson.presses = lesson.together == lesson.same ? lesson.presses + 1 : 1;
                lesson.same = lesson.together;
                lesson.together = 0;
            }
            if (lesson.down != down) lesson.down_at = now;
            lesson.down = down;
            lesson_step(now);
        }
        return 0;
    }

    /* The longest chord that is held whole. */
    for (int i = 0; i < n_uses; i++) {
        code = uses[i].code;
        if (!(code & EXTRA_CHORD) || uses[i].vid != vid || uses[i].pid != pid) continue;
        code &= ~EXTRA_CHORD;
        if (code && (down & code) == code && bits(code) > bits(best)) { best = code; used = true; }
    }
    for (int s = 0; !best && s < SEEN; s++)
        for (int i = 0; seen[s].vid == vid && seen[s].pid == pid && i < seen[s].n; i++) {
            code = seen[s].code[i];
            if ((code & EXTRA_CHORD) && (code &= ~EXTRA_CHORD) && (down & code) == code) best = code;
        }
    if (best) extras_add(e, EXTRA_CHORD | best);
    return used ? best : 0;
}

uint32_t extras_buttons(const NormalizedInput *in)
{
    const bool b[REMAP_N] = {
        in->cross, in->circle, in->square, in->triangle, in->l1, in->r1, in->l2_analog > 128, in->r2_analog > 128,
        in->l3, in->r3, in->dpad_up, in->dpad_down, in->dpad_left, in->dpad_right, in->options, in->create,
        in->ps_button, in->touchpad,
    };
    uint32_t m = 0;

    for (int i = 0; i < REMAP_N; i++)
        if (b[i]) m |= 1u << i;
    return m;
}

void extras_release(NormalizedInput *in, uint32_t m)
{
    bool *const b[REMAP_N] = {
        &in->cross, &in->circle, &in->square, &in->triangle, &in->l1, &in->r1, NULL, NULL,
        &in->l3, &in->r3, &in->dpad_up, &in->dpad_down, &in->dpad_left, &in->dpad_right,
        &in->options, &in->create, &in->ps_button, &in->touchpad,
    };

    for (int i = 0; i < REMAP_N; i++)
        if (b[i] && m >> i & 1) *b[i] = false;
    if (m >> 6 & 1) in->l2_analog = 0;
    if (m >> 7 & 1) in->r2_analog = 0;
}
