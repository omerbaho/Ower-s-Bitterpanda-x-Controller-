/*
 * The console's sound (see sound_source.h).
 *
 * The library asks the PS5's capture service over IPC, which can take a while and
 * has no place in the main loop: the thread does all of that. What needs the kernel,
 * finding the functions, is done once by the main loop, like everything else that
 * does.
 */
#include "../include/sound_source.h"
#include "bluetooth/log.h"
#include "bluetooth/util.h"
#include "sound_fir.h"

#include <string.h>
#include <unistd.h>

#define RING        32768u              /* frames, 0.68 s; a power of two */
#define T_IDLE_STOP 4000                /* ms the thread goes on with nobody listening */

struct SoundRing {
    float    data[2 * RING];
    uint32_t end;                       /* frames written so far */
};
static struct SoundRing console, speaker;
static bool shared;
static long heard_at;                   /* on the speaker */

static float put(struct SoundRing *r, const float *stereo, int frames)
{
    uint32_t at = r->end;               /* one writer */
    float most = 0;

    for (int i = 0; i < frames; i++) {
        uint32_t k = 2 * ((at + (uint32_t)i) % RING);
        for (int c = 0; c < 2; c++) {
            float v = stereo[2 * i + c];
            v = v > -4.0f && v < 4.0f ? v : 0;                  /* no NaN either */
            r->data[k + (uint32_t)c] = v;
            most = v > most ? v : -v > most ? -v : most;
        }
    }
    __atomic_store_n(&r->end, at + (uint32_t)frames, __ATOMIC_RELEASE);
    return most;
}

void sound_ring_put(const float *stereo, int frames) { put(&console, stereo, frames); }

void sound_speaker_put(const float *stereo, int frames, long now)
{
    if (put(&speaker, stereo, frames) > (shared ? 0.025f : 0.002f))
        heard_at = now;
}

bool sound_speaker_heard(long now) { return heard_at && now - heard_at < (shared ? 250 : 400); }

void sound_speaker_shared(bool on) { shared = on; }

static uint32_t end(const SoundTap *t) { return __atomic_load_n(&t->from->end, __ATOMIC_ACQUIRE); }

/* ---- a listener ---------------------------------------------------------- */

static void tap_open(SoundTap *t, const struct SoundRing *from, int rate)
{
    memset(t, 0, sizeof(*t));
    t->from = from;
    t->rate = rate;
    t->step = ((uint64_t)SOUND_RATE << 32) / (uint64_t)rate;
    t->fir = rate == SOUND_RATE ? NULL : rate > 36000 ? fir_44 : rate > 28000 ? fir_32 : fir_24;
    t->at = t->seen = end(t);
    t->seen_ms = now_ms();
}

void sound_tap_open(SoundTap *t, int rate) { tap_open(t, &console, rate); }

void sound_tap_speaker(SoundTap *t, int rate)
{
    tap_open(t, &speaker, rate);
    t->at -= t->at < SOUND_RATE / 25 ? t->at : SOUND_RATE / 25;
}

/* Frames of the ring it has not used. */
static uint32_t behind(SoundTap *t)
{
    uint32_t n = end(t) - t->at;

    if ((int32_t)n < 0) {               /* it had to look ahead: not yet there */
        return 0;
    }
    if (n > RING - 4096) {              /* overtaken */
        t->at = end(t) - SOUND_RATE / 50;
        t->skipped++;
        n = SOUND_RATE / 50;
    }
    return n;
}

int sound_tap_ready(SoundTap *t)
{
    uint32_t n = behind(t);

    if (!t->fir)
        return (int)n;
    if (n <= FIR_TAPS)
        return 0;
    return (int)(((uint64_t)(n - FIR_TAPS) << 32) / t->step);
}

void sound_tap_hurry(SoundTap *t, int most_ms, int keep_ms)
{
    uint32_t n = behind(t);

    if (n > (uint32_t)(most_ms * (SOUND_RATE / 1000))) {
        t->at = end(t) - (uint32_t)(keep_ms * (SOUND_RATE / 1000));
        t->skipped++;
    }
}

bool sound_tap_idle(SoundTap *t, long now, int ms)
{
    if (t->seen != end(t)) {
        t->seen = end(t);
        t->seen_ms = now;
    }
    return now - t->seen_ms >= ms;
}

static float bounded(float v) { return v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v; }

int sound_tap_read(SoundTap *t, float *out, int frames, float gain)
{
    int have = sound_tap_ready(t), n = have < frames ? have : frames;

    for (int i = 0; i < n; i++) {
        if (!t->fir) {
            uint32_t k = 2 * (t->at++ % RING);
            out[2 * i] = bounded(t->from->data[k] * gain);
            out[2 * i + 1] = bounded(t->from->data[k + 1] * gain);
            continue;
        }
        uint32_t phase = t->frac >> 27;                     /* of FIR_PHASES */
        float part = (float)(t->frac & 0x7FFFFFF) / 134217728.0f, l = 0, r = 0;
        const float *a = t->fir + phase * FIR_TAPS, *b = a + FIR_TAPS;
        for (uint32_t k = 0; k < FIR_TAPS; k++) {
            float h = a[k] + (b[k] - a[k]) * part;
            uint32_t at = 2 * ((t->at + k) % RING);
            l += h * t->from->data[at];
            r += h * t->from->data[at + 1];
        }
        out[2 * i] = bounded(l * gain);
        out[2 * i + 1] = bounded(r * gain);
        uint64_t next = (uint64_t)t->frac + t->step;
        t->at += (uint32_t)(next >> 32);
        t->frac = (uint32_t)next;
    }
    memset(out + 2 * n, 0, (size_t)(frames - n) * 2 * sizeof(*out));
    return n;
}

/* ---- the capture service ------------------------------------------------- */

#ifndef SOUND_HOST_TEST

#include <dlfcn.h>
#include <pthread.h>
#include <ps5/kernel.h>

#define NOTHING_YET  0x81950002u
#define OVERTAKEN    0x81950004u        /* the library goes on with what is new by itself */
#define RETRY_MS     500                /* it can only be had while something plays */
#define SILENT_MS    6000               /* no word from it: asked anew */
#define AUTHID_CAPTURE 0x4900000000000002ull

/* As Remote Play fills it in. Source 0 would be the recording's sound, which is
 * silent whenever the PS menu is open. */
typedef struct {
    uint64_t size, unk08;
    uint32_t unk10, source, mode, unk1c;
    uint64_t unk20;
    uint32_t bitrate, pad;
    uint64_t unk30;
} OpenAudio;
_Static_assert(sizeof(OpenAudio) == 0x38, "the size is part of the call");

static struct {
    int (*init)(void), (*term)(void);
    int (*open)(void **h, const void *param, uint8_t kind);
    int (*start)(void *h), (*stop)(void *h), (*close)(void *h);
    int (*read)(void *h, void *to, size_t size, void *info, uint32_t flags);
} lib;

static pthread_t thread;
static bool      running;               /* the thread has to be joined */
static bool      quit, playing;         /* between the two threads */
static int       failures;              /* in a row */
static int       last_error;            /* told by the main loop, which has the log */
static int       last_step;
static bool      loaded, missing;
static long      wanted_ms;
static const char *status = "off";

static bool load(void)
{
    static const char *const files[] = { "libSceIpmi.sprx", "libSceAvcap2.sprx" };   /* the second needs the first */
    static const struct { const char *nid; void **to; } calls[] = {
        { "svzPXluOz8U", (void **)&lib.init },  { "gojqghDU+1Y", (void **)&lib.term },
        { "3nHpE7Dp5SE", (void **)&lib.open },  { "8CGNCwBsItI", (void **)&lib.start },
        { "Z5dKK0xnQ8g", (void **)&lib.stop },  { "tR7gPe1i8hw", (void **)&lib.close },
        { "WhsHggqdwcg", (void **)&lib.read },
    };
    uint32_t handle = 0;
    int found = 0, n = (int)(sizeof(calls) / sizeof(calls[0]));

    for (int i = 0; i < 2; i++) {
        char path[64] = "/system/common/lib/";
        strcat(path, files[i]);
        handle = 0;
        if (kernel_dynlib_handle(-1, files[i], &handle) != 0 || !handle) {
            if (!dlopen(path, RTLD_NOW | RTLD_GLOBAL))
                log_line("sound: %s does not load", files[i]);
            if (kernel_dynlib_handle(-1, files[i], &handle) != 0 || !handle)
                return false;
        }
    }
    for (int i = 0; i < n; i++) {
        *calls[i].to = (void *)kernel_dynlib_resolve(-1, handle, calls[i].nid);
        found += *calls[i].to != NULL;
    }
    log_line("sound: capture library, %d of %d functions", found, n);
    return found == n;
}

static int begin(void **h)
{
    OpenAudio p;
    int r, step = 1;

    *h = NULL;
    r = lib.init();
    if (r >= 0) {
        step = 2;
        memset(&p, 0, sizeof(p));
        p.size = sizeof(p);
        p.unk08 = 0x18;
        p.source = 2;
        p.unk1c = 0xFFFFFFFFu;
        r = lib.open(h, &p, 0);
        if (r >= 0 && !*h)
            r = -1;
        if (r >= 0) {
            step = 3;
            r = lib.start(*h);
            if (r < 0)
                lib.close(*h);
        }
        if (r < 0) {
            *h = NULL;
            lib.term();
        }
    }
    __atomic_store_n(&last_step, r < 0 ? step : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&last_error, r < 0 ? r : 0, __ATOMIC_RELAXED);
    return r;
}

static void finish(void **h)
{
    if (!*h)
        return;
    lib.stop(*h);
    lib.close(*h);
    lib.term();
    *h = NULL;
}

static void *capture(void *unused)
{
    static float buf[2048];             /* it comes 1024 frames at a time */
    void *h = NULL;
    long next = 0, heard = 0;

    (void)unused;
    while (!__atomic_load_n(&quit, __ATOMIC_ACQUIRE)) {
        long now = now_ms();
        if (!h) {
            if (now >= next) {
                if (begin(&h) >= 0) {
                    heard = now;
                    __atomic_store_n(&failures, 0, __ATOMIC_RELAXED);
                } else {
                    __atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);
                }
                next = now_ms() + RETRY_MS;
            }
            if (!h)
                usleep(20000);
            continue;
        }
        uint8_t info[16] = { 16 };
        int r = lib.read(h, buf, sizeof(buf), info, 1);
        if (r > 0 && r <= (int)sizeof(buf)) {
            sound_ring_put(buf, r / 8);
            heard = now_ms();
            __atomic_store_n(&playing, true, __ATOMIC_RELAXED);
            continue;
        }
        if ((r == 0 || (uint32_t)r == NOTHING_YET || (uint32_t)r == OVERTAKEN) && now_ms() - heard < SILENT_MS) {
            usleep(3000);
            continue;
        }
        /* The service ends it when the game is closed, and gives a new one with the next. */
        finish(&h);
        __atomic_store_n(&playing, false, __ATOMIC_RELAXED);
        next = now_ms() + RETRY_MS;
    }
    finish(&h);
    __atomic_store_n(&playing, false, __ATOMIC_RELAXED);
    return NULL;
}

/* Not every loader gives a payload the right to ask for it. The games' vibration goes by
 * the same identity of this process and wants another one, so it is lent for a moment
 * only; longer if the sound turns out to end without it. For the main loop alone. */
#define T_LENT       1800               /* three tries */
#define T_LEND_AGAIN 15000
#define T_PROVES     8000

static struct {
    bool     up, keep;
    uint64_t id;
    uint8_t  caps[16];
    long     since, next, given_back;
} lent;

static void lend(long now)
{
    uint8_t caps[16];

    lent.id = kernel_get_ucred_authid(getpid());
    if (!lent.id || kernel_get_ucred_caps(getpid(), lent.caps) != 0)
        return;
    memset(caps, 0xFF, sizeof(caps));
    if (!lent.next)
        log_line("sound: refused, asking as the system does");
    kernel_set_ucred_authid(getpid(), AUTHID_CAPTURE);
    kernel_set_ucred_caps(getpid(), caps);
    lent.up = true;
    lent.since = now;
}

static void give_back(void)
{
    /* Somebody else may have asked for another one meanwhile: that one stays. */
    if (lent.up && kernel_get_ucred_authid(getpid()) == AUTHID_CAPTURE) {
        kernel_set_ucred_authid(getpid(), lent.id);
        kernel_set_ucred_caps(getpid(), lent.caps);
    }
    lent.up = false;
}

static void rights(long now, bool on)
{
    if (lent.up && !lent.keep && (on || now - lent.since > T_LENT)) {
        give_back();
        lent.given_back = on ? now : 0;
    } else if (!lent.up && lent.given_back && !on) {
        lent.keep = now - lent.given_back < T_PROVES;
        lent.given_back = 0;
        if (lent.keep) {
            log_line("sound: it ends without the rights, they stay");
            lend(now);
        }
    } else if (!lent.up && !on && now >= lent.next && __atomic_load_n(&failures, __ATOMIC_RELAXED) >= 8) {
        lend(now);
        lent.next = now + T_LEND_AGAIN;
    }
}

void sound_source_poll(long now, bool wanted)
{
    static int said_error, said_step;
    static bool said_playing;

    if (wanted)
        wanted_ms = now;
    if (!running) {
        if (!wanted || missing)
            return;
        if (!loaded && !(loaded = load())) {
            missing = true;
            status = "none";
            return;
        }
        quit = playing = false;
        failures = 0;
        running = pthread_create(&thread, NULL, capture, NULL) == 0;
        status = running ? "wait" : "none";
        return;
    }
    if (!wanted && now - wanted_ms > T_IDLE_STOP) {
        sound_source_stop();
        return;
    }
    bool on = __atomic_load_n(&playing, __ATOMIC_RELAXED);
    int error = __atomic_load_n(&last_error, __ATOMIC_RELAXED), step = __atomic_load_n(&last_step, __ATOMIC_RELAXED);
    if (on != said_playing)
        log_line("sound: %s", on ? "it comes" : "ended, waiting for the next");
    said_playing = on;
    if (error && (error != said_error || step != said_step)) {
        said_error = error;
        said_step = step;
        log_line("sound: step %d says %#x, tried again", step, (unsigned)error);
    }
    rights(now, on);
    status = on ? "on" : "wait";
}

void sound_source_stop(void)
{
    if (!running)
        return;
    __atomic_store_n(&quit, true, __ATOMIC_RELEASE);
    pthread_join(thread, NULL);
    running = false;
    give_back();
    lent.keep = false;
    lent.given_back = 0;
    status = "off";
}

const char *sound_source_status(void) { return status; }

#endif
