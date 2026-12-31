/*
 * Reading the haptic ring of orbis_audiod (see haptics.h). Read-only.
 *
 * mdbg_copyout changes this process's credentials for a moment, and so does the
 * look at that daemon's memory map: from the main loop only.
 */

#include "../include/haptics.h"
#include "bluetooth/log.h"

#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#define T_READ    8             /* ms between reads: a block or two each time */
#define T_LOOK    3000          /* ms between looks for the rings, */
#define T_LOOK_2  15000         /* ... after MANY in vain */
#define MANY      10
#define T_QUIET   500           /* ms without new samples: forgotten what was felt */
#define T_STALE   60            /* ms without new samples: silence */
#define T_GONE    5000          /* ms without new samples: the ring is given up */
#define T_PROVEN  10000         /* ms of it going well: nothing to fear from it any more */
#define RINGS     16            /* pads in rings: four in each */
#define BUSES     8             /* rings with sound */
#define T_SOUND   12            /* ms between reads of the sound */
#define T_SURVEY  250           /* ms between looks at one of the other sounds */
#define T_USED    2500          /* ms a pad counts as in use after the last press */
#define T_LEARN   30000         /* ms played without any vibration: the game sends none */
#define T_FORGET  300000        /* ... for one that did, where games cannot be told apart */
#define T_GAMES   10000         /* ms between looks at which game runs */
#define T_EVENT   3000          /* vibration in OWN stretches of this, */
#define T_OWN     120000        /* ... all within this: the game sends its own */
#define OWN       4
#define BUS_DATA  (HAPTICS_RING - 16)
#define BUS_RATE  384           /* bytes per ms: stereo floats at 48 kHz */
#define BUS_BLOCK 2048          /* 256 frames, as they are written */
#define SLOTS     10          /* wireless pads and those on the cable */
#define MAP_ENTRY (offsetof(struct kinfo_vmentry, kve_path))    /* the path is not needed */
#define AUTHID    0x4800000000010003ull

typedef struct {
    uint64_t    base;
    uint32_t    wp;
    long        fresh_at;
    int         lane;
    uint32_t    device;
    HapticsFeel feel;
} Ring;

/* The effects are made at one strength; the choice is applied to what goes to the
 * motors (haptics_scale), so that it counts for a game's own vibration too. Made
 * louder before the curves instead, hits were at the top on every choice. */
#define GAIN 100

/* The daemon's other rings: the same header, then stereo floats at 48 kHz, one for
 * each of its outputs. Found out by cemitoc for OmniPad CE (GPL-3.0). */
typedef struct {
    uint64_t base;
    uint32_t wp;
    bool     moves;             /* it was written since the last look */
    long     bad_until;         /* not what it is taken for */
    float    loud;
} Bus;

static Ring  rings[RINGS];
static Bus   buses[BUSES];
static int   n_buses, bus = -1;
static int   sound = SOUND_AUTO;
static bool  s_blocked, s_trying, heard;
static SoundFeel sound_feel;
static uint32_t  s_at;          /* read up to there */
static long  s_read_at, s_first_at, s_rate_at, s_moved, survey_at, heard_at;
static pid_t game = -1;
static bool  games_known;       /* this console shows which game runs */
static long  games_at, used_at, poll_at, play_ms;
static bool  own;
static long  own_at[OWN];       /* the last stretches of vibration, newest first */
static long  real_at;
static int   n_rings, said = -1, in_vain;
static bool  look_again;        /* a pad may be missing here */
static bool  blocked, trying, looked, proven, felt;
static int   level = HAPTICS_NORMAL;
static char  cfg[128];
static pid_t audiod = -1;
static long  read_at, look_at, first_at;
static long  drive_at[SLOTS];

/* ---- the choice, and whether it is safe ----------------------------------
 *
 * Two things are new to a console: the first look for the rings, and the first
 * seconds of following one. A note is left before each and taken back after it.
 * Found at a start, the console or this program came down in between: then it
 * stays off until it is chosen again. Between the two there is no note, so that
 * a console switched off before any PS5 game was played means nothing. */

static void save(void)
{
    char line[64];
    int n = snprintf(line, sizeof(line), "level %d %s sound %d %s\n", level,
                     trying ? "trying" : proven ? "proven" : looked ? "looked" : "new",
                     sound, s_trying ? "testing" : heard ? "heard" : "unheard");
    /* O_SYNC: it has to outlive a crash of the console. */
    int fd = cfg[0] ? open(cfg, O_WRONLY | O_CREAT | O_TRUNC | O_SYNC, 0666) : -1;

    if (fd < 0)
        return;
    if (write(fd, line, (size_t)n) != n)
        log_line("haptics: the choice was not saved");
    close(fd);
}

void haptics_load(const char *path)
{
    char line[64];
    const char *w;
    size_t n;
    FILE *f;

    snprintf(cfg, sizeof(cfg), "%s", path);
    if (!(f = fopen(path, "rb")))
        return;
    n = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    line[n] = 0;
    if (strncmp(line, "level ", 6) != 0 || line[6] < '0' || line[6] > '0' + HAPTICS_STRONG)
        return;
    level = line[6] - '0';
    proven = strstr(line, "proven") != NULL;
    looked = proven || strstr(line, "looked") != NULL;
    blocked = strstr(line, "trying") != NULL;
    if ((w = strstr(line, " sound ")) != NULL && w[7] >= '0' && w[7] <= '0' + SOUND_ALWAYS)
        sound = w[7] - '0';
    heard = strstr(line, " heard") != NULL;
    s_blocked = strstr(line, "testing") != NULL;
    if (s_blocked)
        log_line("haptics: the sound did not end well last time, off until it is chosen again");
    if (blocked)
        log_line("haptics: it did not end well last time, off until it is chosen again");
}

int haptics_level(void)
{
    return blocked ? HAPTICS_OFF : level;
}

uint8_t haptics_scale(uint8_t v)
{
    /* Light, normal, strong; with PS5 vibration off, a game's own stays normal. */
    static const int percent[] = { 65, 35, 65, 120 };
    static const int least[]   = { 40, 30, 40, 60 };     /* a motor still turns */
    int out;

    if (!v)
        return 0;
    out = v * percent[level] / 100;
    if (out < least[level])
        out = least[level];
    return (uint8_t)(out > 255 ? 255 : out);
}

void haptics_set(int v)
{
    if (v < HAPTICS_OFF || v > HAPTICS_STRONG)
        return;
    level = v;
    blocked = false;
    in_vain = 0;
    if (!v) {
        trying = false;
        n_rings = 0;
        said = -1;
    }
    save();
}

int haptics_sound_mode(void)
{
    return s_blocked ? SOUND_OFF : sound;
}

void haptics_set_sound(int mode)
{
    if (mode < SOUND_OFF || mode > SOUND_ALWAYS)
        return;
    sound = mode;
    s_blocked = s_trying = false;
    bus = -1;
    save();
}

void haptics_close(void)
{
    if (trying || s_trying) {
        trying = s_trying = false;
        save();
    }
}

const char *haptics_status(void)
{
    return blocked ? "blocked" : !level ? "off" : felt ? "felt" : n_rings ? "found" : "wait";
}

/* ---- finding the rings --------------------------------------------------- */

/* The daemon and the game, the newest if there are several. */
static pid_t processes(pid_t *eboot)
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0 };
    size_t n = 0;
    uint8_t *all;
    pid_t pid = -1, p;

    *eboot = -1;
    if (sysctl(mib, 4, NULL, &n, NULL, 0) != 0 || !n)
        return -1;
    n += 4096;
    if (!(all = malloc(n)))
        return -1;
    if (sysctl(mib, 4, all, &n, NULL, 0) == 0)
        for (size_t at = 0; at + 512 < n;) {
            int size;
            memcpy(&size, all + at, sizeof(size));
            if (size < 512 || at + (size_t)size > n)
                break;
            if (strncmp((char *)all + at + 447, "orbis_audiod", 12) == 0)
                memcpy(&pid, all + at + 72, sizeof(pid));
            else if (strncmp((char *)all + at + 447, "eboot.bin", 10) == 0) {
                memcpy(&p, all + at + 72, sizeof(p));
                if (p > *eboot)
                    *eboot = p;
            }
            at += (size_t)size;
        }
    free(all);
    return pid;
}

/* The bytes that end at the write position: how many, 0 if there is nothing new,
 * -1 if this is no such ring (any more). */
static int read_tail(uint64_t base, uint32_t *wp, uint8_t *buf)
{
    uint32_t h[4];
    uint32_t len;

    if (mdbg_copyout(audiod, (intptr_t)base, h, sizeof(h)) != 0)
        return -1;
    if (h[0] != HAPTICS_RING || h[1] > HAPTICS_RING || h[1] < 16)
        return -1;
    if (*wp == h[1])
        return 0;
    *wp = h[1];
    len = h[1] - 16 < HAPTICS_TAIL ? h[1] - 16 : HAPTICS_TAIL;
    if (len < HAPTICS_BLOCK)
        return 0;
    return mdbg_copyout(audiod, (intptr_t)(base + h[1] - len), buf, len) == 0 ? (int)len : -1;
}

/* The pad's ring that was written last: an old one can still be beside it. */
static Ring *ring_of(uint32_t device)
{
    Ring *best = NULL;

    for (int i = 0; i < n_rings; i++)
        if (rings[i].device == device && (!best || rings[i].fresh_at > best->fresh_at))
            best = &rings[i];
    return best;
}

static void game_is(pid_t pid, long now)
{
    games_at = now;
    if (pid > 0)
        games_known = true;
    if (pid == game)
        return;
    log_line("haptics: game process %d (was %d)", (int)pid, (int)game);
    game = pid;
    own = false;
    play_ms = 0;
    memset(own_at, 0, sizeof(own_at));
    memset(&sound_feel, 0, sizeof(sound_feel));
}

/* The memory map of the daemon, to be freed; without `n` only a look at which
 * processes there are. */
static uint8_t *memory_map(size_t *n, long now)
{
    pid_t eboot, d;
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, 0 };
    uint8_t caps[16], full[16], *map = NULL;
    pid_t me = getpid();
    uint64_t authid = kernel_get_ucred_authid(me);

    if (!authid || kernel_get_ucred_caps(me, caps) != 0)
        return NULL;
    memset(full, 0xFF, sizeof(full));
    kernel_set_ucred_authid(me, AUTHID);
    kernel_set_ucred_caps(me, full);
    d = processes(&eboot);
    if (n) {
        *n = 0;
        audiod = d;
    }
    mib[3] = audiod;
    if (n && audiod > 0 && sysctl(mib, 4, NULL, n, NULL, 0) == 0 && *n) {
        *n = *n * 2 + 16384;
        if ((map = malloc(*n)) != NULL && sysctl(mib, 4, map, n, NULL, 0) != 0) {
            free(map);
            map = NULL;
        }
    }
    kernel_set_ucred_authid(me, authid);
    kernel_set_ucred_caps(me, caps);
    if (d > 0)                      /* else the list was not read */
        game_is(eboot, now);
    return map;
}

/* A ring that is followed already goes on as it was. */
static void look(long now)
{
    static Ring was[RINGS];
    uint8_t tail[HAPTICS_TAIL], *map;
    float s[HAPTICS_N];
    int n_was = n_rings, regions = 0, sized = 0, last_len = -1, others = 0;
    Bus sounds[BUSES];
    size_t n = 0;

    memcpy(was, rings, sizeof(was));
    n_rings = 0;
    map = memory_map(&n, now);
    for (size_t at = 0; map && at + 64 <= n && n_rings < RINGS;) {
        bool pads = false;
        struct kinfo_vmentry e;
        uint32_t wp = 0, ids[4];
        int len;

        memset(&e, 0, sizeof(e));
        memcpy(&e, map + at, n - at < MAP_ENTRY ? n - at : MAP_ENTRY);
        if (e.kve_structsize <= 0)
            break;
        at += (size_t)e.kve_structsize;
        if (e.kve_end - e.kve_start != HAPTICS_RING || !(e.kve_protection & KVME_PROT_READ))
            continue;
        regions++;
        len = read_tail(e.kve_start, &wp, tail);
        sized += len >= 0;
        if (len > 0)
            last_len = len;
        for (int lane = 0; len > 0 && lane < 4 && n_rings < RINGS; lane++) {
            int k;
            if (haptics_blocks(tail, len, s, 1, lane, ids) < 1)
                break;
            pads = true;
            if (ids[lane] == HAPTICS_NONE)
                continue;
            for (k = 0; k < n_was; k++)
                if (was[k].base == e.kve_start && was[k].lane == lane && was[k].device == ids[lane])
                    break;
            if (k < n_was) {
                rings[n_rings++] = was[k];
                continue;
            }
            Ring *r = &rings[n_rings++];
            memset(r, 0, sizeof(*r));
            r->base = e.kve_start;
            r->wp = wp;
            r->lane = lane;
            r->device = ids[lane];
            r->fresh_at = now - T_QUIET - 1;
        }
        if (len >= 0 && !pads && others < BUSES) {
            Bus b = { .base = e.kve_start, .wp = wp };
            for (int k = 0; k < n_buses; k++)
                if (buses[k].base == b.base)
                    b = buses[k];
            sounds[others++] = b;
        }
    }
    free(map);
    if (others != n_buses || memcmp(sounds, buses, (size_t)others * sizeof(sounds[0])) != 0) {
        bus = -1;
        n_buses = others;
        memcpy(buses, sounds, (size_t)others * sizeof(sounds[0]));
    }
    in_vain = n_rings ? 0 : in_vain + 1;
    if (n_rings != said) {
        said = n_rings;
        log_line("haptics: %d pad(s) in the haptic rings (audiod %d, map %s, %d regions of the size, %d rings, tail %d)",
                 n_rings, (int)audiod, map ? "read" : "not read", regions, sized, last_len);
        for (int i = 0; i < n_rings; i++)
            log_line("haptics:   device %#x, lane %d", (unsigned)rings[i].device, rings[i].lane);
    }
}

/* ---- following them ------------------------------------------------------ */

/* What came since the last time. False: the ring is gone, or not written any more. */
static bool follow(Ring *r, long now)
{
    uint8_t tail[HAPTICS_TAIL];
    float s[HAPTICS_KEEP * HAPTICS_N];
    uint32_t was = r->wp, ids[4];
    int len = read_tail(r->base, &r->wp, tail), fresh, n;

    if (len < 0 || now - r->fresh_at > T_GONE)
        return false;
    if (!len)
        return true;
    fresh = r->wp > was ? (int)((r->wp - was + HAPTICS_BLOCK - 1) / HAPTICS_BLOCK) : 2;
    n = haptics_blocks(tail, len, s, fresh > HAPTICS_KEEP ? HAPTICS_KEEP : fresh, r->lane, ids);
    if (n < 0)
        return true;
    for (int k = 0; k < 4; k++)     /* one that joined since */
        look_again |= ids[k] != HAPTICS_NONE && !ring_of(ids[k]);
    if (ids[r->lane] != r->device)
        return true;
    for (int k = 0; k < n; k++)
        haptics_feed(&r->feel, s + k * HAPTICS_N);
    r->fresh_at = now;
    return true;
}

/* ---- a game's sound ------------------------------------------------------ */

static bool in_use(long now)
{
    return used_at && now - used_at < T_USED;
}

static bool sound_wanted(long now)
{
    if (blocked || !level || s_blocked || sound == SOUND_OFF || !in_use(now))
        return false;
    if (sound == SOUND_ALWAYS)
        return true;
    return !own && play_ms >= T_LEARN && (game > 0 || !games_known);
}

void haptics_own(long now)
{
    real_at = now;
    if (own || now - own_at[0] < T_EVENT)
        return;
    memmove(own_at + 1, own_at, (OWN - 1) * sizeof(own_at[0]));
    own_at[0] = now;
    if (own_at[OWN - 1] && now - own_at[OWN - 1] < T_OWN) {
        own = true;
        log_line("haptics: this game sends its own vibration");
    }
}

static bool bus_header(Bus *b, uint32_t *at)
{
    uint32_t h[4];

    if (mdbg_copyout(audiod, (intptr_t)b->base, h, sizeof(h)) != 0 || h[0] != HAPTICS_RING ||
        h[1] < 16 || h[1] > HAPTICS_RING)
        return false;
    *at = ((h[1] - 16) & ~7u) % BUS_DATA;
    return true;
}

/* The bytes of a ring's data from `at` on. */
static bool bus_read(const Bus *b, uint32_t at, void *to, uint32_t len)
{
    uint32_t first = BUS_DATA - at < len ? BUS_DATA - at : len;

    return mdbg_copyout(audiod, (intptr_t)(b->base + 16 + at), to, first) == 0 &&
           (first == len || mdbg_copyout(audiod, (intptr_t)(b->base + 16), (uint8_t *)to + first, len - first) == 0);
}

/* How loud, -1: these are no samples. */
static float loudness(const float *s, int n)
{
    float sum = 0;

    for (int i = 0; i < n; i++) {
        if (!(s[i] > -8.0f && s[i] < 8.0f))
            return -1;
        sum += s[i] * s[i];
    }
    return __builtin_sqrtf(sum / (float)n);
}

static void lost_sound(void)
{
    n_buses = 0;
    bus = -1;
    look_again = true;
}

/* Which of the outputs is the game's? They are looked at in turn; the loudest one
 * that goes on is it. The first will do until that is known. */
static void survey(long now)
{
    static float s[BUS_BLOCK / 4];
    static int turn;
    int best = -1;
    uint32_t at;
    float v;
    Bus *b;

    if (now - survey_at < T_SURVEY || !n_buses)
        return;
    survey_at = now;
    turn = (turn + 1) % n_buses;
    b = &buses[turn];
    if (!bus_header(b, &at) || !bus_read(b, (at + BUS_DATA - BUS_BLOCK) % BUS_DATA, s, BUS_BLOCK)) {
        lost_sound();
        return;
    }
    b->moves = b->wp != at;
    b->wp = at;
    v = loudness(s, BUS_BLOCK / 4);
    if (v < 0) {
        b->bad_until = now + 60000;
        v = 0;
    }
    b->loud += 0.25f * ((b->moves ? v : 0) - b->loud);
    for (int i = 0; i < n_buses; i++)
        if (buses[i].moves && now >= buses[i].bad_until && (best < 0 || buses[i].loud > buses[best].loud))
            best = i;
    if (best < 0 || best == bus)
        return;
    if (bus >= 0 && buses[bus].moves && now >= buses[bus].bad_until && buses[best].loud < 1.6f * buses[bus].loud + 0.003f)
        return;
    bus = best;
    s_rate_at = 0;
    s_at = buses[bus].wp;
    log_line("haptics: hits from sound %d of %d (loudness %d of 1000)", bus, n_buses, (int)(buses[bus].loud * 1000));
}

static void follow_sound(long now)
{
    static float s[BUS_RATE * 40 / 4];
    uint32_t at, len;

    if (now - s_read_at < T_SOUND)
        return;
    if (now - s_read_at > 200)              /* it was not followed for a while */
        s_rate_at = 0;
    s_read_at = now;
    if (!n_buses) {
        look_again = true;
        return;
    }
    if (!heard && !s_trying) {
        s_trying = true;
        s_first_at = now;
        save();
    }
    survey(now);
    if (bus < 0)
        return;
    if (!bus_header(&buses[bus], &at)) {
        lost_sound();
        return;
    }
    if (!s_rate_at) {
        s_rate_at = now;
        s_moved = 0;
        s_at = at;
        return;
    }
    len = (at + BUS_DATA - s_at) % BUS_DATA;
    s_moved += len;
    if (now - s_rate_at >= 1000) {
        long rate = s_moved / (now - s_rate_at);
        s_rate_at = now;
        s_moved = 0;
        if (rate && (rate < BUS_RATE * 7 / 10 || rate > BUS_RATE * 13 / 10)) {
            log_line("haptics: sound %d is something else (%ld bytes per ms)", bus, rate);
            buses[bus].bad_until = now + 3600000;
            bus = -1;
            return;
        }
        if (rate && s_trying && now - s_first_at > T_PROVEN) {
            s_trying = false;
            heard = true;
            save();
        }
    }
    if (len > sizeof(s)) {
        s_at = (at + BUS_DATA - (uint32_t)sizeof(s)) % BUS_DATA;
        len = sizeof(s);
    }
    if (!len)
        return;
    if (!bus_read(&buses[bus], s_at, s, len)) {
        lost_sound();
        return;
    }
    s_at = at;
    if (loudness(s, (int)(len / 4)) < 0) {
        buses[bus].bad_until = now + 60000;
        bus = -1;
        return;
    }
    heard_at = now;
    sound_feed(&sound_feel, s, (int)(len / 8));
}

void haptics_sound(long now, uint8_t *large, uint8_t *small)
{
    static long at;
    float dt = (float)(now - at);

    at = now;
    *large = *small = 0;
    if (!sound_wanted(now) || now - heard_at > 200)
        return;
    sound_drive(&sound_feel, GAIN, dt, large, small);
    if (sound == SOUND_AUTO && now - real_at < 1000)
        *large = *small = 0;        /* for once, the game does it itself */
}

const char *haptics_sound_status(void)
{
    return s_blocked ? "blocked" : sound == SOUND_OFF || blocked || !level ? "off" :
           sound == SOUND_AUTO && own ? "own" :
           sound == SOUND_AUTO && play_ms < T_LEARN ? "learn" :
           heard_at && poll_at - heard_at < 10000 ? "on" : in_use(poll_at) && n_buses == 0 ? "none" : "on";
}

void haptics_poll(long now, bool wanted, long touched)
{
    long dt = poll_at ? now - poll_at : 0;

    poll_at = now;
    used_at = touched;
    if (blocked || !level || !wanted)
        return;
    if ((!n_rings || look_again) && (!look_at || now - look_at >= (in_vain > MANY ? T_LOOK_2 : T_LOOK))) {
        if (!looked) {
            trying = true;
            save();
        }
        look_at = now;
        look_again = false;
        look(now);
        if (!looked || (n_rings && !proven && !trying)) {
            looked = true;
            trying = n_rings > 0;
            first_at = now;
            save();
        }
        return;
    }
    if (trying && now - first_at > T_PROVEN) {
        trying = false;
        proven = true;
        save();
    }
    if (sound != SOUND_OFF && !s_blocked && in_use(now)) {
        play_ms += dt > 100 ? 100 : dt;
        if (now - games_at > T_GAMES)
            memory_map(NULL, now);
        if (own && !games_known && now - real_at > T_FORGET)
            own = false;
        if (sound_wanted(now))
            follow_sound(now);
    }
    if (now - read_at < T_READ)
        return;
    read_at = now;
    for (int i = 0; i < n_rings; i++) {
        uint32_t device = rings[i].device;
        if (follow(&rings[i], now))
            continue;
        rings[i--] = rings[--n_rings];
        look_again |= !ring_of(device);     /* it may be in a new one */
    }
}

void haptics_get(int slot, uint32_t device, long now, uint8_t *large, uint8_t *small)
{
    static const HapticsFeel none;
    Ring *r;
    float dt;

    *large = *small = 0;
    if (slot < 0 || slot >= SLOTS || blocked || !level)
        return;
    dt = (float)(now - drive_at[slot]);
    drive_at[slot] = now;
    if (!(r = ring_of(device))) {
        static uint32_t missed;
        if (n_rings && device != missed) {
            missed = device;
            log_line("haptics: pad %d (device %#x) is not in a ring yet", slot, (unsigned)device);
        }
        return;
    }
    if (now - r->fresh_at > T_QUIET) {
        r->feel = none;
        return;
    }
    haptics_drive(&r->feel, GAIN, dt, now - r->fresh_at <= T_STALE, large, small);
    if (*large >= 60 || *small >= 60)
        haptics_own(now);
    if (!felt && (*large || *small)) {
        felt = true;
        log_line("haptics: first from a game (device %#x: %u, %u)", (unsigned)device, *large, *small);
    }
}
