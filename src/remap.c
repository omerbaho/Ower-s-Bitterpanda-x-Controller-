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
