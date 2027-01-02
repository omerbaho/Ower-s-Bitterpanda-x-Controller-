/*
 * See trigger_fx.h.
 *
 * In the game: two small functions in the unused end of its code's last page, what they
 * share with us in the unused end of its data's last page, and the two entries of its
 * import table that lead to them. libScePad itself is not touched, other programs use it
 * too. Nothing is written unless all of this was found and is empty.
 */

#include "../include/trigger_fx.h"
#include "../include/tile.h"
#include "../include/trigger_fx_shared.h"
#include "trigger_fx_code.h"
#include "bluetooth/log.h"

#include <stdio.h>
#include <stddef.h>
#include <string.h>

#define CODE_SET   sizeof(fx_set_code)
#define CODE_GAP   ((CODE_SET + 15) & ~(size_t)15)
#define CODE_ALL   (CODE_GAP + sizeof(fx_get_code))
#define GUARD      32           /* empty bytes kept on each side */
#define PAGE       0x4000ull    /* the console's */

/* ---- what needs no console: the code for given addresses ------------------ */

static void fill_in(uint8_t *code, size_t n, uint64_t mark, uint64_t value)
{
    for (size_t i = 0; i + 8 <= n; i++)
        if (memcmp(code + i, &mark, 8) == 0)
            memcpy(code + i, &value, 8);
}

void trigger_fx_build(uint8_t *out, uint64_t shared, uint64_t set, uint64_t get)
{
    memset(out, 0xCC, CODE_ALL);
    memcpy(out, fx_set_code, CODE_SET);
    memcpy(out + CODE_GAP, fx_get_code, sizeof(fx_get_code));
    fill_in(out, CODE_ALL, 0x1111111111111111ull, shared);
    fill_in(out, CODE_ALL, 0x2222222222222222ull, set);
    fill_in(out, CODE_ALL, 0x3333333333333333ull, get);
}

size_t trigger_fx_size(void) { return CODE_ALL; }
size_t trigger_fx_get_at(void) { return CODE_GAP; }

/* Where `need` bytes, with a guard before them, are empty up to the end of the page. 16
 * bytes aligned; 0: no room. */
size_t trigger_fx_room(const uint8_t *page, size_t n, size_t need)
{
    size_t used = n, at;

    while (used > 0 && page[used - 1] == 0)
        used--;
    at = (used + GUARD + 15) & ~(size_t)15;
    return at + need + GUARD <= n ? at : 0;
}

#ifndef KBM_HOST_TEST

#include <fcntl.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <unistd.h>
#include <ps5/kernel.h>

int game_app_info(pid_t pid, void *info);               /* game_watch.c */

#define AUTHID     0x4800000000010003ull
#define T_LOOK     3000         /* ms between looks for the game */
#define T_EMPTY    700          /* ... and between looks whether the memory stays empty */
#define EMPTY      4
#define T_ALIVE    500
#define SCAN_STEP  (48 * 1024) /* of its data at a time: the main loop goes on meanwhile */
#define SCAN_MOST  (96ull << 20)
#define REGIONS    96
#define SLOTS_MAX  8
#define MAP_ENTRY (offsetof(struct kinfo_vmentry, kve_path))

/* These ask the triggers and are of no use without an answer. */
static const char *const known[] = { "PPSA21564", "PPSA21565", "PPSA21566", "PPSA21567", "PPSA21568", "PPSA01325" };

enum { OFF, LOOK, SCAN, WAIT, ON, FAILED, PLAIN };     /* PLAIN: a game for pad_sound_game.h alone */
static bool ps_wanted, ps_all = true;

static struct {
    int      step;
    pid_t    pid;
    char     title[12];
    uint64_t cr3, dmap;
    struct { uint64_t from, to; int prot; } r[REGIONS];
    int      n, m, at;                  /* of the program; and with its own libraries; being looked at */
    uint64_t pos, scanned, found_at;
    uint64_t native[2];                 /* set, get */
    struct { uint64_t slot; int which; } slot[SLOTS_MAX];
    int      slots;
    uint64_t code, shared, shared_pa;
    int      empty;
    long     next, alive;
    uint8_t  travel[2];
    uint32_t gets;
} g;
static bool allowed = true, blocked, trying;
static long since;
static char file[96];
static const char *why = "";

/* A note is left before the game is changed and taken back when it has gone well for a
 * while. Found at a start, something went wrong: then it stays off until it is chosen. */
static void note(char c)
{
    int fd = file[0] ? open(file, O_WRONLY | O_CREAT | O_TRUNC | O_SYNC, 0666) : -1;

    if (fd < 0)
        return;
    if (write(fd, &c, 1) != 1)
        log_line("trigger effects: the choice was not saved");
    close(fd);
}

void trigger_fx_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    char c = '1';

    if (f && fread(&c, 1, 1, f) != 1)
        c = '1';
    if (f)
        fclose(f);
    snprintf(file, sizeof(file), "%s", path);
    blocked = c == 't';
    allowed = c != '0' && !blocked;
    if (blocked)
        log_line("trigger effects: it did not end well last time: off");
}

static uint64_t tables_of(pid_t pid, uint64_t *dmap)
{
    intptr_t proc = kernel_get_proc(pid);
    uint64_t vms, d[2];

    if (!proc || !KERNEL_OFFSET_VMSPACE_VM_PMAP)
        return 0;
    vms = (uint64_t)kernel_getlong(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    if (!vms || kernel_copyout((intptr_t)(vms + KERNEL_OFFSET_VMSPACE_VM_PMAP + 32), d, sizeof(d)) ||
        !d[1] || (d[1] & 0xFFF) || d[0] <= d[1])
        return 0;
    if (dmap)
        *dmap = d[0] - d[1];
    return d[1];
}

/* The physical address, and how far it goes on from there. ~0: nothing is there. */
static uint64_t physical(uint64_t va, uint64_t *left)
{
    uint64_t e = g.cr3 & 0x000FFFFFFFFFF000ull;

    for (int sh = 39; sh >= 12; sh -= 9) {
        e = (uint64_t)kernel_getlong((intptr_t)(g.dmap + e + ((va >> sh) & 0x1FF) * 8));
        if (!(e & 1))
            return ~0ull;
        if ((e & 0x80) || sh == 12) {
            uint64_t size = 1ull << sh, off = va & (size - 1);
            *left = size - off;
            return ((e & 0x000FFFFFFFFFF000ull) & ~(size - 1)) | off;
        }
        e &= 0x000FFFFFFFFFF000ull;
    }
    return ~0ull;
}

static bool game_mem(uint64_t va, void *buf, size_t n, bool write)
{
    uint8_t *p = buf;

    while (n) {
        uint64_t left = 0, pa = physical(va, &left);
        size_t k = left < n ? (size_t)left : n;
        if (pa == ~0ull)
            return false;
        if (write ? kernel_copyin(p, (intptr_t)(g.dmap + pa), k) : kernel_copyout((intptr_t)(g.dmap + pa), p, k))
            return false;
        va += k;
        p += k;
        n -= k;
    }
    return true;
}

static bool title_of(pid_t pid, char out[12])
{
    uint8_t info[0x100] = { 0 };

    if (game_app_info(pid, info))
        return false;
    for (size_t i = 0; i + 9 <= sizeof(info); i++) {
        int k = 0;
        while (k < 9 && (k < 4 ? info[i + k] >= 'A' && info[i + k] <= 'Z' : info[i + k] >= '0' && info[i + k] <= '9'))
            k++;
        if (k == 9) {
            memcpy(out, info + i, 9);
            out[9] = 0;
            return true;
        }
    }
    return false;
}

/* A list out of the kernel, with the rights the system's own tools have. */
static uint8_t *list(int what, int arg, size_t *n)
{
    int mib[4] = { CTL_KERN, KERN_PROC, what, arg };
    pid_t me = getpid();
    uint64_t authid = kernel_get_ucred_authid(me);
    uint8_t caps[16], full[16], *all = NULL;

    *n = 0;
    if (!authid || kernel_get_ucred_caps(me, caps) != 0)
        return NULL;
    memset(full, 0xFF, sizeof(full));
    kernel_set_ucred_authid(me, AUTHID);
    kernel_set_ucred_caps(me, full);
    if (sysctl(mib, 4, NULL, n, NULL, 0) == 0 && *n) {
        *n = *n * 2 + 16384;
        if ((all = malloc(*n)) != NULL && sysctl(mib, 4, all, n, NULL, 0) != 0) {
            free(all);
            all = NULL;
        }
    }
    kernel_set_ucred_authid(me, authid);
    kernel_set_ucred_caps(me, caps);
    return all;
}

static pid_t find_game(char title[12], bool *plain)
{
    size_t n;
    uint8_t *all = list(KERN_PROC_PROC, 0, &n);
    static pid_t told;
    pid_t found = -1;

    for (size_t at = 0; all && at + sizeof(struct kinfo_proc) <= n;) {
        struct kinfo_proc ki;
        memcpy(&ki, all + at, sizeof(ki));
        if (ki.ki_structsize <= 0)
            break;
        at += (size_t)ki.ki_structsize;
        if (ki.ki_pid <= 0 || strncmp(ki.ki_comm, "eboot.bin", 9) != 0)
            continue;
        if (!title_of(ki.ki_pid, title))
            title[0] = 0;
        if (ki.ki_pid != told) {
            told = ki.ki_pid;
            log_line("trigger effects: process %d is the game %s", (int)told, title[0] ? title : "(title not known)");
        }
        for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
            if (strcmp(title, known[i]) == 0)
                found = ki.ki_pid;
        *plain = found <= 0;
        if (found <= 0 && ps_wanted && ps_all && title[0])
            found = ki.ki_pid;
        if (found > 0)
            break;
    }
    free(all);
    return found;
}

/* The pieces of the program itself, as they follow each other in memory. */
static bool regions(uint64_t base)
{
    size_t n;
    uint8_t *map = list(KERN_PROC_VMMAP, g.pid, &n);
    uint64_t end = base;

    g.n = 0;
    for (size_t at = 0; map && at + 64 <= n && g.n < REGIONS;) {
        struct kinfo_vmentry e;
        memset(&e, 0, sizeof(e));
        memcpy(&e, map + at, n - at < MAP_ENTRY ? n - at : MAP_ENTRY);
        if (e.kve_structsize <= 0)
            break;
        at += (size_t)e.kve_structsize;
        if (e.kve_start < base)
            continue;
        if (e.kve_start > end + (16ull << 20))
            break;
        end = e.kve_end;
        g.r[g.n].from = e.kve_start;
        g.r[g.n].to = e.kve_end;
        g.r[g.n++].prot = e.kve_protection;
    }
    free(map);
    return g.n > 0 && g.r[0].from == base;
}

/* ... and those of the libraries that came with the game. */
static void modules(void)
{
    uint64_t at = (uint64_t)kernel_getlong(kernel_get_proc(g.pid) + 0x3e8);
    size_t n;
    uint8_t *map;

    g.m = g.n;
    if (!at || !(map = list(KERN_PROC_VMMAP, g.pid, &n)))
        return;
    at = (uint64_t)kernel_getlong((intptr_t)at);
    for (int i = 0; at && i < 300 && g.m < REGIONS; i++) {
        uint64_t o[8];                                  /* next, path, ..., 6: where, 7: how long */
        char path[64];
        if (kernel_copyout((intptr_t)at, o, sizeof(o)) || kernel_copyout((intptr_t)o[1], path, sizeof(path)))
            break;
        at = o[0];
        path[sizeof(path) - 1] = 0;
        if (!strstr(path, "app0") || strstr(path, "eboot.bin") || !o[6] || o[7] > (1ull << 30))
            continue;
        for (size_t k = 0; k + 64 <= n && g.m < REGIONS;) {
            struct kinfo_vmentry e;
            memset(&e, 0, sizeof(e));
            memcpy(&e, map + k, n - k < MAP_ENTRY ? n - k : MAP_ENTRY);
            if (e.kve_structsize <= 0)
                break;
            k += (size_t)e.kve_structsize;
            if (e.kve_start < o[6] || e.kve_end > o[6] + ((o[7] + PAGE - 1) & ~(PAGE - 1)))
                continue;
            g.r[g.m].from = e.kve_start;
            g.r[g.m].to = e.kve_end;
            g.r[g.m++].prot = e.kve_protection;
        }
    }
    free(map);
}

static void fail(const char *reason)
{
    if (trying)
        note('1');
    trying = false;
    g.step = FAILED;
    why = reason;
    log_line("trigger effects: %s: not available (%s)", g.title, reason);
}

static void look(void)
{
    static const char *const lib[] = { "libScePad.sprx", "libScePad" };
    static int in_vain;
    char title[12] = "";
    uint32_t h = 0;
    intptr_t base;
    bool plain = false;
    pid_t pid = find_game(title, &plain);

    if (pid <= 0)
        return;
    memset(&g, 0, sizeof(g));
    g.step = LOOK;
    g.pid = pid;
    memcpy(g.title, title, sizeof(g.title));
    if (!(g.cr3 = tables_of(pid, &g.dmap)) || kernel_dynlib_handle(pid, "eboot.bin", &h) ||
        (base = kernel_dynlib_mapbase_addr(pid, h)) <= 0)
        return;                                         /* it is only starting */
    for (int i = 0; i < 2 && !g.native[0] && !plain; i++) {
        uint32_t pad = 0;
        intptr_t a, b;
        if (kernel_dynlib_handle(pid, lib[i], &pad))
            continue;
        a = kernel_dynlib_dlsym(pid, pad, "scePadSetTriggerEffect");
        b = kernel_dynlib_dlsym(pid, pad, "scePadGetTriggerEffectState");
        if (a > 0 && b > 0) {
            g.native[0] = (uint64_t)a;
            g.native[1] = (uint64_t)b;
        }
    }
    if (!g.native[0] && !plain) {
        if (++in_vain == 4)
            log_line("trigger effects: %s: libScePad's functions are not found", title);
        return;
    }
    in_vain = 0;
    if (!regions((uint64_t)base)) {
        fail("map");
        return;
    }
    g.m = g.n;
    if (plain) {
        g.step = PLAIN;
        return;
    }
    log_line("trigger effects: %s, process %d, %d pieces from %#lx", g.title, (int)pid, g.n, (unsigned long)base);
    for (int i = 0; i < g.n; i++)
        log_line("trigger effects:   %#lx + %#lx, %d", (unsigned long)(g.r[i].from - (uint64_t)base),
                 (unsigned long)(g.r[i].to - g.r[i].from), g.r[i].prot);
    g.step = SCAN;
    g.pos = g.r[0].from;
}

/* Our own code of an earlier run: `va` is where an entry leads to. */
static bool ours(uint64_t va, int which)
{
    uint8_t code[CODE_ALL], want[CODE_ALL];
    uint64_t at = va - (which ? CODE_GAP : 0), shared;
    size_t k = 0;
    FxShared s;

    while (k + 8 <= CODE_SET && memcmp(fx_set_code + k, "\x11\x11\x11\x11\x11\x11\x11\x11", 8) != 0)
        k++;
    if (!game_mem(at, code, sizeof(code), false))
        return false;
    memcpy(&shared, code + k, 8);
    trigger_fx_build(want, shared, g.native[0], g.native[1]);
    if (memcmp(code, want, sizeof(code)) != 0 || !game_mem(shared, &s, sizeof(s), false) || s.magic != FX_MAGIC)
        return false;
    g.code = at;
    g.shared = shared;
    return true;
}

static void scan(void)
{
    static uint64_t part[SCAN_STEP / 8];
    uint64_t to, n;
    int both = 0;

    while (g.at < g.n && ((g.r[g.at].prot & KVME_PROT_EXEC) || g.pos >= g.r[g.at].to))
        if (++g.at < g.n)
            g.pos = g.r[g.at].from;
    for (int i = 0; i < g.slots; i++)
        both |= 1 << g.slot[i].which;
    if (both == 3 && g.scanned - g.found_at > (4u << 20))
        g.at = g.n;                                     /* both, and no more behind them */
    if (g.at >= g.n || g.scanned >= SCAN_MOST) {
        int have = 0;
        for (int i = 0; i < g.slots; i++)
            have |= 1 << g.slot[i].which;
        log_line("trigger effects: entries: set %d, state %d of %d, %lu KB looked at", have & 1, have >> 1, g.slots, (unsigned long)(g.scanned >> 10));
        if (!(have & 2)) {
            fail("import");
            return;
        }
        log_line("trigger effects: %d entries, %s", g.slots, g.code ? "ours already" : "new");
        g.step = WAIT;
        return;
    }
    to = g.r[g.at].to;
    n = to - g.pos < sizeof(part) ? to - g.pos : sizeof(part);
    if (game_mem(g.pos, part, (size_t)n, false))
        for (uint64_t i = 0; i < n / 8; i++) {
            uint64_t v = part[i];
            int which = v == g.native[0] ? 0 : v == g.native[1] ? 1 : -1;
            if (which < 0 && v > g.r[0].from && v < g.r[g.n - 1].to && g.code && (v == g.code || v == g.code + CODE_GAP))
                which = v != g.code;
            /* An entry that an earlier run of this program changed leads into the code. */
            if (which < 0 && !g.code && v > g.r[0].from + 4096 && (v & 15) == 0)
                for (int k = 0; k < g.n && which < 0; k++)
                    if ((g.r[k].prot & KVME_PROT_EXEC) && v < g.r[k].to && g.r[k].to - v < PAGE) {
                        uint8_t head[8];
                        if (!game_mem(v, head, 8, false))
                            continue;
                        if (memcmp(head, fx_set_code, 8) == 0 && ours(v, 0)) which = 0;
                        else if (memcmp(head, fx_get_code, 8) == 0 && ours(v, 1)) which = 1;
                    }
            if (which >= 0 && g.slots < SLOTS_MAX) {
                g.slot[g.slots].slot = g.pos + i * 8;
                g.slot[g.slots++].which = which;
                g.found_at = g.scanned + 1;
            }
        }
    g.scanned += n;
    g.pos += n;
}

/* Room in the last page of the code, and in that of the data. */
static bool find_room(uint64_t *code, uint64_t *shared)
{
    static uint8_t page[PAGE];
    *code = *shared = 0;

    for (int i = 0; i < g.n; i++) {
        bool exec = g.r[i].prot & KVME_PROT_EXEC, write = g.r[i].prot & KVME_PROT_WRITE;
        uint64_t last = g.r[i].to - PAGE;
        size_t at;
        if ((!exec && !write) || (exec && *code) || g.r[i].to - g.r[i].from < PAGE || !game_mem(last, page, PAGE, false))
            continue;
        if (exec) {
            at = trigger_fx_room(page, PAGE, CODE_ALL);
            *code = at ? last + at : 0;
        } else {                                        /* the end of the page, as far off as possible */
            at = trigger_fx_room(page, PAGE, 1024);
            *shared = at ? g.r[i].to - GUARD - ((sizeof(FxShared) + 15) & ~(size_t)15) : *shared;
        }
    }
    return *code && *shared;
}

static void install(long now)
{
    uint8_t code[CODE_ALL], check[CODE_ALL];
    uint64_t at, shared, left = 0;
    FxShared s = { .magic = FX_MAGIC, .on = 1 };

    if (!g.code) {
        if (!find_room(&at, &shared)) {
            fail(g.empty ? "memory in use" : "no room");
            return;
        }
        if (g.empty++ < EMPTY) {
            g.next = now + T_EMPTY;
            return;
        }
        trying = true;
        note('t');
        trigger_fx_build(code, shared, g.native[0], g.native[1]);
        if (!game_mem(shared, &s, sizeof(s), true) || !game_mem(at, code, sizeof(code), true) ||
            !game_mem(at, check, sizeof(check), false) || memcmp(code, check, sizeof(code)) != 0) {
            fail("write");
            return;
        }
        g.code = at;
        g.shared = shared;
        for (int i = 0; i < g.slots; i++) {
            uint64_t v = 0, to = g.code + (g.slot[i].which ? CODE_GAP : 0);
            if (!game_mem(g.slot[i].slot, &v, 8, false) || v != g.native[g.slot[i].which] ||
                !game_mem(g.slot[i].slot, &to, 8, true)) {
                uint32_t no = 0;                        /* those already changed lead on to the library */
                game_mem(g.shared + offsetof(FxShared, on), &no, sizeof(no), true);
                fail("entry");
                return;
            }
        }
    }
    g.shared_pa = physical(g.shared, &left);
    if (g.shared_pa == ~0ull || left < sizeof(FxShared)) {
        fail("page");
        return;
    }
    kernel_copyin(&s.on, (intptr_t)(g.dmap + g.shared_pa + offsetof(FxShared, on)), sizeof(s.on));
    g.step = ON;
    since = now;
    g.alive = now;
    why = "";
    log_line("trigger effects: %s has them now", g.title);
}

static void put(size_t off, const void *v, size_t n)
{
    kernel_copyin(v, (intptr_t)(g.dmap + g.shared_pa + off), n);
}

#include "pad_sound_game.h"

void trigger_fx_poll(long now, bool wanted, uint8_t l2, uint8_t r2)
{
    uint8_t travel[2] = { l2, r2 };

    if (g.step == OFF || g.step == LOOK) {
        if (!allowed || !wanted || now < g.next || tile_busy())
            return;
        g.next = now + T_LOOK;
        look();
        g.next = now + T_LOOK;
        return;
    }
    if (now - g.alive >= T_ALIVE) {
        g.alive = now;
        if (trying && (g.step == ON || g.step == PLAIN) && now - since > 10000) {
            trying = false;
            note('1');
        }
        if (tables_of(g.pid, NULL) != g.cr3) {          /* the game was closed, or went down */
            memset(&g, 0, sizeof(g));
            memset(&a, 0, sizeof(a));
            why = "";
            return;
        }
        if (g.step == ON) {
            uint32_t n[2] = { 0, 0 };
            kernel_copyout((intptr_t)(g.dmap + g.shared_pa + offsetof(FxShared, sets)), n, sizeof(n));
            if (n[1] && !g.gets)
                log_line("trigger effects: the game asks (%u commands, %u questions)", n[0], n[1]);
            g.gets = n[1];
        }
    }
    if (g.step == SCAN) {
        scan();
    } else if (g.step == WAIT && now >= g.next) {
        install(now);
    } else if (g.step == ON && (travel[0] != g.travel[0] || travel[1] != g.travel[1])) {
        memcpy(g.travel, travel, 2);
        put(offsetof(FxShared, travel), travel, 2);
    }
    if ((g.step == ON || g.step == PLAIN || (g.step == FAILED && g.m)) && allowed)
        ps_poll(now);
}

void trigger_fx_allow(bool on)
{
    uint32_t v = on;

    allowed = on;
    blocked = trying = false;
    note(on ? '1' : '0');
    if (!on)
        ps_off();
    if (g.step == ON && tables_of(g.pid, NULL) == g.cr3)
        put(offsetof(FxShared, on), &v, sizeof(v));
    else if (g.step == FAILED && on)
        g.step = OFF;
}

bool trigger_fx_allowed(void) { return allowed; }

void trigger_fx_stop(void)
{
    uint32_t no = 0;

    if (trying)
        note('1');
    trying = false;
    ps_off();

    if (g.step == ON && tables_of(g.pid, NULL) == g.cr3)
        put(offsetof(FxShared, on), &no, sizeof(no));
    memset(&g, 0, sizeof(g));
}

const char *trigger_fx_status(void)
{
    return blocked ? "blocked" : !allowed ? "off" : g.step == ON ? (g.gets ? "used" : "on") : g.step == FAILED ? "failed" :
           g.step == SCAN || g.step == WAIT ? "wait" : "none";
}
const char *trigger_fx_why(void) { return why; }

#endif
