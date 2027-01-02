/*
 * Headphones (see sound_out.h).
 */
#include "../include/sound_out.h"
#include "../include/haptics.h"
#include "bluetooth/crc32.h"
#include "bluetooth/log.h"
#include "bluetooth/sbc.h"
#include "bluetooth/util.h"

#include <stdio.h>
#include <string.h>

#define T_HEARD     300                 /* ms somebody counts as listening */
#define NAMES       6

static struct {
    int bt, high, volume, jacks, usb, spk, spkvol, spklow, all;
} cfg = { .volume = 60, .jacks = 1, .spk = SPEAKER_AUTO, .spkvol = 80, .all = 1 };
static long     tone_from;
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
    fprintf(f, "bt %d high %d volume %d jacks %d usb %d spk %d spkvol %d low %d all %d\n", cfg.bt, cfg.high, cfg.volume, cfg.jacks, cfg.usb,
            cfg.spk >= SPEAKER_FIRST ? SPEAKER_AUTO : cfg.spk, cfg.spkvol, cfg.spklow, cfg.all);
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
        sscanf(line, "bt %d high %d volume %d jacks %d usb %d spk %d spkvol %d low %d all %d", &cfg.bt, &cfg.high, &cfg.volume, &cfg.jacks,
               &cfg.usb, &cfg.spk, &cfg.spkvol, &cfg.spklow, &cfg.all) < 3)
        cfg.volume = 60;
    cfg.volume = cfg.volume < 0 ? 0 : cfg.volume > 100 ? 100 : cfg.volume;
    cfg.spk = cfg.spk < SPEAKER_OFF || cfg.spk > SPEAKER_ALL ? SPEAKER_AUTO : cfg.spk;
    cfg.spkvol = cfg.spkvol < 0 ? 0 : cfg.spkvol > 100 ? 100 : cfg.spkvol;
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
    else if (sscanf(arg, "spk=%d", &v) == 1 && v >= SPEAKER_OFF && v < SPEAKER_FIRST + 8) cfg.spk = v;
    else if (sscanf(arg, "spkvol=%d", &v) == 1 && v >= 0 && v <= 100) cfg.spkvol = v;
    else if (sscanf(arg, "spkall=%d", &v) == 1 && (v == 0 || v == 1)) cfg.all = v;
    else if (sscanf(arg, "spklow=%d", &v) == 1 && (v == 0 || v == 1)) cfg.spklow = v;
    else if (strcmp(arg, "tone") == 0) { tone_from = now_ms(); return true; }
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

/* ---- a controller's speaker ------------------------------------------------- */

int   sound_out_speaker(void) { return cfg.spk; }
bool  sound_out_speaker_all(void) { return cfg.all; }
float sound_out_speaker_gain(void) { return (float)(cfg.spkvol * cfg.spkvol) / 10000.0f; }

bool sound_out_speaker_plays(long now)
{
    if (sound_speaker_heard(now))
        return true;
    if (cfg.spk != SPEAKER_ALL)
        return false;
    sound_out_listens(now);
    return strcmp(sound_source_status(), "on") == 0;
}

void sound_out_speaker_tap(SoundTap *t, int rate)
{
    if (cfg.spk == SPEAKER_ALL && !tone_from)
        sound_tap_open(t, rate);
    else
        sound_tap_speaker(t, rate);
}

/* Two notes, half a second each. */
bool sound_out_tone(long now)
{
    static long done;
    static float turn;
    float pcm[2 * 480];

    if (!tone_from)
        return false;
    if (now - tone_from > 1200 || now < tone_from) {
        tone_from = done = 0;
        return false;
    }
    for (; done < now - tone_from && done < 1000; done += 10) {
        float step = done < 500 ? 0.1151917f : 0.1727876f;      /* 880 and 1320 Hz */
        for (int i = 0; i < 480; i++) {
            float x = turn, s;
            turn += step;
            if (turn > 3.14159265f) turn -= 6.2831853f;
            s = 1.27323954f * x - 0.405284735f * x * (x < 0 ? -x : x);      /* close to a sine */
            pcm[2 * i] = pcm[2 * i + 1] = 0.35f * s;
        }
        sound_speaker_put(pcm, 480, now);
    }
    return true;
}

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
        sound_tap_hurry(&bt, 200, 60);          /* it stays with the picture */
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
    PUT("],\"spk\":%d,\"spkvol\":%d,\"spklow\":%d,\"spkall\":%d,\"spkOn\":%s", cfg.spk, cfg.spkvol, cfg.spklow, cfg.all, sound_speaker_heard(now_ms()) ? "true" : "false");
    n += haptics_speaker_state(out + n, max - n);
#undef PUT
    return n;
}

/* ---- a DualShock 4's jack over Bluetooth ------------------------------------
 *
 * Report 0x17 holds four frames of SBC at 32 kHz, 16 ms, as the PS4 sends it (found out
 * by ds4drv's people, SensePost and DS4AudioStreamer): [1] 0x40, [2] 0xA2, [3..4] a
 * count of frames, [5] 0x24 the jack (0x02 the pad's speaker), the frames, a CRC. */

#define DS4_RATE     32000
#define DS4_FRAMES   4
#define DS4_LEAD     4                  /* 16 ms each: what the pad has in hand when one is late */
_Static_assert(sizeof(sbc_t) <= sizeof(((Ds4Sound *)0)->coder), "room for the coder");

/* One speaker, and a tiny one: both sides together, without the bass that only makes it rattle. */
static void small_speaker(Ds4Sound *s, float *pcm)
{
    for (int i = 0; i < SBC_FRAMES; i++) {
        float v = (pcm[2 * i] + pcm[2 * i + 1]) * 0.5f;
        for (int k = 0; k < 2; k++) {           /* 300 Hz, twice */
            s->low[k] += (s->rate == DS4_RATE ? 0.057f : 0.111f) * (v - s->low[k]);
            v -= s->low[k];
        }
        pcm[2 * i] = pcm[2 * i + 1] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
    }
}

static int ds4_report(Ds4Sound *s, long now, uint8_t out[DS4_SOUND_REPORT], bool speaker)
{
    float pcm[2 * SBC_FRAMES];
    sbc_t *c = (sbc_t *)(void *)s->coder;
    bool real;
    int at = 6;

    if (!s->open) {
        memset(s, 0, sizeof(*s));
        s->rate = speaker && cfg.spklow ? 16000 : DS4_RATE;
        if (speaker)
            sound_out_speaker_tap(&s->tap, s->rate);
        else
            sound_tap_open(&s->tap, DS4_RATE);
        sbc_start_ds4(c, s->rate);
        s->open = true;
        s->sent = now;
        s->lead = s->rate == DS4_RATE ? DS4_LEAD : DS4_LEAD / 2;
    }
    if (speaker && s->rate != (cfg.spklow ? 16000 : DS4_RATE))
        s->open = false;                /* chosen anew: from the next one on */
    if (s->kept) {
        s->kept = false;
        memcpy(out, s->last, DS4_SOUND_REPORT);
        return DS4_SOUND_REPORT;
    }
    if (!speaker)
        sound_out_listens(now);
    sound_tap_hurry(&s->tap, 160, 60);
    real = !s->lead && sound_tap_ready(&s->tap) >= DS4_FRAMES * SBC_FRAMES;
    if (s->lead)
        s->lead--;
    else if (!real && now - s->sent < 90)
        return 0;
    memset(out, 0, DS4_SOUND_REPORT);
    out[0] = 0x17;
    out[1] = 0x40;
    out[2] = 0xA0;
    out[3] = (uint8_t)s->count;
    out[4] = (uint8_t)(s->count >> 8);
    out[5] = speaker ? 0x02 : 0x24;
    for (int i = 0; i < DS4_FRAMES; i++) {
        if (real)
            sound_tap_read(&s->tap, pcm, SBC_FRAMES, speaker ? sound_out_speaker_gain() : sound_out_gain());
        else
            memset(pcm, 0, sizeof(pcm));
        if (speaker)
            small_speaker(s, pcm);
        at += sbc_encode(c, pcm, out + at);
    }
    s->count = (uint16_t)(s->count + DS4_FRAMES);
    s->sent = real ? now : s->sent + 512 * 1000L / s->rate;
    crc32_seal_output(out, DS4_SOUND_REPORT);
    return DS4_SOUND_REPORT;
}

void ds4_sound_keep(Ds4Sound *s, const uint8_t r[DS4_SOUND_REPORT])
{
    memcpy(s->last, r, DS4_SOUND_REPORT);
    s->kept = true;
}

int ds4_sound(Ds4Sound *s, long now, uint8_t out[DS4_SOUND_REPORT]) { return ds4_report(s, now, out, false); }

/* Only while there is something to hear: the packets take a good part of the air. */
int ds4_speaker(Ds4Sound *s, long now, uint8_t out[DS4_SOUND_REPORT])
{
    if (!sound_out_speaker_plays(now)) {
        s->open = false;
        return 0;
    }
    return ds4_report(s, now, out, true);
}

/* ---- a Wii Remote's speaker ---------------------------------------------------
 *
 * As wiibrew and Dolphin describe it: 0x14 switches it on, 0x19 mutes it, its registers
 * are at 0xA20000 (format 0: 4 bits a sample as in Yamaha's chips, the high half first;
 * the rate as 6000000 / Hz; how loud, up to 0x40), and 0x18 brings 20 bytes of sound. */

#define WII_RATE 3000
#define WII_IN   24000                  /* what is read, eight for each of its samples */

static uint8_t yamaha(WiiSound *s, int sample)
{
    static const int scale[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
    int delta = sample - s->predicted, size = delta < 0 ? -delta : delta;
    int n = size * 4 / s->width, step;

    if (n > 7)
        n = 7;
    step = s->width * (2 * n + 1) / 8;
    s->predicted += delta < 0 ? -step : step;
    s->predicted = s->predicted > 32767 ? 32767 : s->predicted < -32768 ? -32768 : s->predicted;
    s->width = s->width * scale[n] >> 8;
    s->width = s->width < 127 ? 127 : s->width > 24576 ? 24576 : s->width;
    return (uint8_t)(n | (delta < 0 ? 8 : 0));
}

int wii_speaker(WiiSound *s, long now, bool motor, uint8_t out[23])
{
    static const struct { uint8_t reg, n, v[7]; } set[] = {
        { 0x09, 1, { 0x01 } }, { 0x01, 1, { 0x08 } },
        { 0x01, 7, { 0x00, 0x00, 6000000 / WII_RATE & 0xFF, 6000000 / WII_RATE >> 8, 0x40, 0x00, 0x00 } },
        { 0x08, 1, { 0x01 } },
    };
    bool plays = sound_out_speaker_plays(now);

    if (plays)
        s->heard = now;
    if (!s->open && !plays)
        return 0;
    if (now < s->next)
        return 0;
    memset(out, 0, 23);
    if (!s->open) {
        memset(s, 0, sizeof(*s));
        s->open = true;
        s->heard = now;
    }
    if (s->step < 7) {
        int k = s->step++;
        s->next = now + 8;
        if (k == 6) {
            sound_out_speaker_tap(&s->tap, WII_IN);
            s->width = 127;
        }
        if (k < 2 || k == 6) {
            out[0] = k == 0 ? 0x14 : 0x19;
            out[1] = (uint8_t)((k < 2 ? 0x04 : 0) | motor);
            return 2;
        }
        out[0] = 0x16;                          /* write, a register */
        out[1] = (uint8_t)(0x04 | motor);
        out[2] = 0xA2;
        out[4] = set[k - 2].reg;
        out[5] = set[k - 2].n;
        memcpy(out + 6, set[k - 2].v, set[k - 2].n);
        return 22;
    }
    if (!plays && now - s->heard < 8000)        /* more will come soon */
        return 0;
    if (!plays) {                               /* off: it uses up the batteries */
        s->open = false;
        out[0] = 0x14;
        out[1] = motor;
        return 2;
    }
    sound_tap_hurry(&s->tap, 120, 40);
    if (sound_tap_ready(&s->tap) < 40 * 8)
        return 0;
    out[0] = 0x18;
    out[1] = (uint8_t)(20 << 3 | motor);
    for (int i = 0; i < 40; i++) {
        float pcm[16], sum = 0;
        uint8_t n;
        sound_tap_read(&s->tap, pcm, 8, sound_out_speaker_gain());
        for (int k = 0; k < 16; k++)
            sum += pcm[k];
        n = yamaha(s, (int)(sum / 16 * 32000));
        out[2 + i / 2] |= (uint8_t)(i & 1 ? n : n << 4);
    }
    s->next = now + 10;                         /* it is 13.3 ms long */
    return 22;
}
