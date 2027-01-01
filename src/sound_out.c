/*
 * Headphones (see sound_out.h).
 */
#include "../include/sound_out.h"
#include "bluetooth/crc32.h"
#include "bluetooth/log.h"
#include "bluetooth/sbc.h"
#include "bluetooth/util.h"

#include <stdio.h>
#include <string.h>

#define T_HEARD     300                 /* ms somebody counts as listening */
#define NAMES       6

static struct {
    int bt, high, volume, jacks, usb;
} cfg = { .volume = 60, .jacks = 1 };
static struct { unsigned char addr[6]; char name[32]; } names[NAMES];   /* the last pair first */
static int      n_names;
static char     file[128];
static long     heard_ms = -T_HEARD;
static SoundTap bt;
static bool     bt_on;
static bool     asked[3];
static struct { const char *kind; char name[40]; } places[SOUND_PLACES];

/* ---- what was chosen ------------------------------------------------------ */

static void save(void)
{
    FILE *f = file[0] ? fopen(file, "wb") : NULL;

    if (!f)
        return;
    fprintf(f, "bt %d high %d volume %d jacks %d usb %d\n", cfg.bt, cfg.high, cfg.volume, cfg.jacks, cfg.usb);
    for (int i = 0; i < n_names; i++) {
        const unsigned char *a = names[i].addr;
        fprintf(f, "%02X%02X%02X%02X%02X%02X %s\n", a[5], a[4], a[3], a[2], a[1], a[0], names[i].name);
    }
    fclose(f);
}

void sound_out_load(const char *path)
{
    char line[96];
    FILE *f;

    snprintf(file, sizeof(file), "%s", path);
    if (!(f = fopen(path, "rb")))
        return;
    if (fgets(line, sizeof(line), f) &&
        sscanf(line, "bt %d high %d volume %d jacks %d usb %d", &cfg.bt, &cfg.high, &cfg.volume, &cfg.jacks, &cfg.usb) < 3)
        cfg.volume = 60;
    cfg.volume = cfg.volume < 0 ? 0 : cfg.volume > 100 ? 100 : cfg.volume;
    while (n_names < NAMES && fgets(line, sizeof(line), f)) {
        unsigned a[6];
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n')
            line[--n] = 0;
        if (n < 13 || sscanf(line, "%2x%2x%2x%2x%2x%2x", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6)
            continue;
        for (int i = 0; i < 6; i++)
            names[n_names].addr[5 - i] = (unsigned char)a[i];
        snprintf(names[n_names++].name, sizeof(names[0].name), "%s", line + 13);
    }
    fclose(f);
}

/* Louder by the ear's measure: 50 is about half as loud. */
float sound_out_gain(void) { return (float)(cfg.volume * cfg.volume) / 10000.0f; }
bool  sound_out_jacks(void) { return cfg.jacks; }
bool  sound_out_usb(void) { return cfg.usb; }
bool  sound_out_bluetooth(void) { return cfg.bt; }
bool  sound_out_high(void) { return cfg.high; }

bool sound_out_command(const char *arg)
{
    int v;

    if (strcmp(arg, "search") == 0) { cfg.bt = 1; asked[0] = true; save(); return true; }
    if (strcmp(arg, "call") == 0)   { asked[1] = true; return true; }
    if (strcmp(arg, "end") == 0)    { asked[2] = true; return true; }
    if (sscanf(arg, "bt=%d", &v) == 1)          cfg.bt = v != 0;
    else if (sscanf(arg, "high=%d", &v) == 1)   cfg.high = v != 0;
    else if (sscanf(arg, "jacks=%d", &v) == 1)  cfg.jacks = v != 0;
    else if (sscanf(arg, "usb=%d", &v) == 1)    cfg.usb = v != 0;
    else if (sscanf(arg, "volume=%d", &v) == 1 && v >= 0 && v <= 100) cfg.volume = v;
    else return false;
    save();
    return true;
}

bool sound_out_asked(char what)
{
    int i = what == 's' ? 0 : what == 'c' ? 1 : 2;
    bool was = asked[i];

    asked[i] = false;
    return was;
}

/* ---- the source ----------------------------------------------------------- */

void sound_out_listens(long now) { heard_ms = now; }
void sound_out_poll(long now) { sound_source_poll(now, now - heard_ms < T_HEARD); }
void sound_out_stop(void) { sound_source_stop(); }

/* ---- Bluetooth headphones --------------------------------------------------- */

void sound_out_bt_begin(int rate)
{
    bt_on = rate > 0;
    if (bt_on)
        sound_tap_open(&bt, rate);
}

int sound_out_bt(float *stereo, int frames)
{
    if (!bt_on)
        return 0;
    if (!stereo) {
        sound_out_listens(now_ms());
        sound_tap_hurry(&bt, 120, 40);          /* it stays with the picture */
        return sound_tap_ready(&bt);
    }
    return sound_tap_read(&bt, stereo, frames, sound_out_gain());
}

const unsigned char *sound_out_bt_addr(void) { return n_names ? names[0].addr : NULL; }

const char *sound_out_bt_name(const unsigned char addr[6])
{
    for (int i = 0; i < n_names; i++)
        if (memcmp(names[i].addr, addr, 6) == 0)
            return names[i].name;
    return "";
}

void sound_out_bt_is(const unsigned char addr[6], const char *name)
{
    char clean[32];
    int i = 0, n = 0;

    /* It goes into a file and a page: nothing but text. */
    for (; name && *name && n < (int)sizeof(clean) - 1; name++)
        if ((unsigned char)*name >= 0x20 && *name != '"' && *name != '\\' && *name != '<')
            clean[n++] = *name;
    clean[n] = 0;
    while (i < n_names && memcmp(names[i].addr, addr, 6) != 0)
        i++;
    if (i == 0 && n_names && (!n || strcmp(names[0].name, clean) == 0))
        return;
    if (i < n_names && !n)
        snprintf(clean, sizeof(clean), "%s", names[i].name);
    if (i == NAMES)
        i--;
    else if (i == n_names)
        n_names++;
    memmove(names + 1, names, (size_t)i * sizeof(names[0]));
    memcpy(names[0].addr, addr, 6);
    snprintf(names[0].name, sizeof(names[0].name), "%s", clean);
    save();
}

/* ---- the panel ------------------------------------------------------------- */

void sound_out_shows(int place, const char *kind, const char *name)
{
    if (place < 0 || place >= SOUND_PLACES)
        return;
    places[place].kind = kind;
    snprintf(places[place].name, sizeof(places[place].name), "%s", name ? name : "");
    for (char *p = places[place].name; *p; p++)
        if ((unsigned char)*p < 0x20 || *p == '"' || *p == '\\')
            *p = ' ';
}

size_t sound_out_state(char *out, size_t max)
{
    size_t n = 0;
    bool first = true;

#define PUT(...) do { int k_ = snprintf(out + n, max - n, __VA_ARGS__); \
                      if (k_ > 0) n += (size_t)k_ < max - n ? (size_t)k_ : max - n - 1; } while (0)
    PUT(",\"hp\":{\"bt\":%d,\"high\":%d,\"volume\":%d,\"jacks\":%d,\"usb\":%d,\"source\":\"%s\",\"last\":\"%s\",\"on\":[",
        cfg.bt, cfg.high, cfg.volume, cfg.jacks, cfg.usb, sound_source_status(), n_names ? names[0].name : "");
    for (int i = 0; i < SOUND_PLACES; i++)
        if (places[i].kind) {
            PUT("%s{\"kind\":\"%s\",\"name\":\"%s\"}", first ? "" : ",", places[i].kind, places[i].name);
            first = false;
        }
    PUT("]");
#undef PUT
    return n;
}

/* ---- a DualShock 4's jack over Bluetooth ------------------------------------
 *
 * Report 0x17 holds four frames of SBC at 32 kHz, 16 ms, as the PS4 sends it (found out
 * by ds4drv's people, SensePost and DS4AudioStreamer): [1] 0x40, [2] 0xA2, [3..4] a
 * count of frames, [5] 0x24 the jack (0x02 the pad's speaker), the frames, a CRC. */

#define DS4_RATE     32000
#define DS4_BITPOOL  48
#define DS4_FRAMES   4
_Static_assert(sizeof(sbc_t) <= sizeof(((Ds4Sound *)0)->coder), "room for the coder");

int ds4_sound(Ds4Sound *s, long now, uint8_t out[DS4_SOUND_REPORT])
{
    float pcm[2 * SBC_FRAMES];
    sbc_t *c = (sbc_t *)(void *)s->coder;
    bool real;
    int at = 6;

    if (!s->open) {
        memset(s, 0, sizeof(*s));
        sound_tap_open(&s->tap, DS4_RATE);
        sbc_start(c, DS4_RATE, DS4_BITPOOL);
        s->open = true;
        s->sent = now;
    }
    sound_out_listens(now);
    sound_tap_hurry(&s->tap, 110, 35);
    real = sound_tap_ready(&s->tap) >= DS4_FRAMES * SBC_FRAMES;
    if (!real && now - s->sent < 90)
        return 0;
    memset(out, 0, DS4_SOUND_REPORT);
    out[0] = 0x17;
    out[1] = 0x40;
    out[2] = 0xA2;
    out[3] = (uint8_t)s->count;
    out[4] = (uint8_t)(s->count >> 8);
    out[5] = 0x24;
    for (int i = 0; i < DS4_FRAMES; i++) {
        if (real)
            sound_tap_read(&s->tap, pcm, SBC_FRAMES, sound_out_gain());
        else
            memset(pcm, 0, sizeof(pcm));
        at += sbc_encode(c, pcm, out + at);
    }
    s->count = (uint16_t)(s->count + DS4_FRAMES);
    s->sent = real ? now : s->sent + 16;
    crc32_seal_output(out, DS4_SOUND_REPORT);
    return DS4_SOUND_REPORT;
}
