/* Controller profiles: which pads are known by vendor and product id, how
 * their input reports read, and how to talk back to them.
 *
 * Adding a controller means adding one profile: an id table, a parser and,
 * if it has rumble, lights or needs waking up, the output builders.
 * Controllers with no profile go to the generic one (generic.c), which
 * reads the pad's own HID descriptor.
 */
#ifndef PH_PROFILES_H
#define PH_PROFILES_H

#include "pad.h"

#include <stddef.h>

/* Per-pad working memory a profile may use (packet counters, the generic
 * profile's report layout). */
#define PROFILE_CTX_MAX 2048

/* parse() results. */
#define PARSE_NONE  0       /* not a report this profile reads */
#define PARSE_OK    1
#define PARSE_FULL  2       /* the full report the init sequence asks for */
#define PARSE_REINIT 3      /* the pad dropped its report mode: send the wake-up sequence again */

typedef struct pad_profile {
    const char *name;
    const uint16_t (*ids)[2];       /* {vid, pid} pairs */
    int nids;

    /* Reads one input report (report id first, HID header stripped). */
    int (*parse)(void *ctx, const uint8_t *rep, int len, pad_state *st);

    /* Writes the output report for *out (report id first, HID header not
     * included) and returns its length, or 0 if there is none. */
    int (*build_output)(void *ctx, const pad_output *out, uint8_t *buf, int max);

    /* Writes step `step` of the pad's wake-up sequence, or returns 0 once
     * there are no more steps. NULL: the pad needs none. */
    int (*init_report)(void *ctx, int step, const pad_output *out, uint8_t *buf, int max);

    /* Repeat the wake-up sequence until parse() returns PARSE_FULL. */
    int needs_full;

    /* Resend a non-zero rumble this often (ms), for pads whose rumble
     * stops by itself. 0: never. */
    int rumble_refresh_ms;

    /* Prepares ctx for the exact model, when the profile covers several
     * that differ. NULL: nothing to prepare. */
    void (*setup)(void *ctx, uint16_t vid, uint16_t pid);
    /* Feature report asked for (HID GET_REPORT on the control channel) in
     * the repeat rounds, for pads that only switch to their full report
     * then, as some DualShock 4 clones do. 0: none. */
    uint8_t wake_feature;

    /* No new motor levels sooner than this after the last (ms): the newest one
     * waits. 0: at once. */
    int rumble_gap_ms;
    /* It takes its reports as HID SET_REPORT on the control channel: 0xF4 as a
     * feature report, all others as output reports. */
    int by_control;
} pad_profile;

/* A DualShock 4's input takes a third of the air at its usual 125 reports a second: with
 * sound for its speaker and for headphones beside it there is not enough. Half as many
 * then. Returns whether that is news: the pads have to be told. */
int ds4_share_air(int on);

const pad_profile *profile_find(uint16_t vid, uint16_t pid);

/* Whether this very model has motors that can be driven here. */
int profile_rumbles(const pad_profile *prof, const void *ctx, uint16_t pid);

/* A DualShock 3 is never found by a search: it is introduced by cable. */
#define DS3_VID 0x054C
#define DS3_PID 0x0268

/* Switch 2 vibration: one block of 6 bytes for both motor levels. */
void switch_rumble_block(uint8_t strong, uint8_t weak, uint8_t out[4]);
void ns2_rumble_block(uint8_t strong, uint8_t weak, int count, uint8_t out[6]);

/* AnyController: writes the report that switches the pad off, or returns 0 if
 * the profile knows none (most pads switch off when their link ends). */
int profile_power_off(const pad_profile *prof, void *ctx, uint8_t *buf, int max);

/* AnyController: writes the report that sets the player lights, for pads that
 * have one apart from their output report. Otherwise returns 0. */
int profile_lights(const pad_profile *prof, void *ctx, int player, uint8_t *buf, int max);

/* AnyController: a Switch 2 report is read from its first this many bytes on. */
#define NS2_CONTROLS 16

/* AnyController: stick calibration read from a Switch 2 controller (centre,
 * range up, range down, each two 12-bit values). One made by the user wins
 * over the factory's. */
void ns2_calibration(void *ctx, int stick, const uint8_t d[9], int user);

/* Major class 5 (peripheral) with a gamepad or joystick minor class. */
int profile_class_is_gamepad(uint32_t class_of_device);

/* ---- generic HID (generic.c) ---- */

extern const pad_profile generic_profile;

/* Prepares ctx for a pad with no profile from its HID report descriptor,
 * and the mapping file for vid:pid in map_dir if there is one (else the
 * default mapping). Returns 0 if the descriptor shows no usable gamepad. */
int generic_setup(void *ctx, const uint8_t *desc, int len,
                  uint16_t vid, uint16_t pid, const char *map_dir);

/* What a generic pad sends, before any mapping, and the mapping itself: for
 * learn.c, which makes one with the person who holds the pad. */
#define GENERIC_AXES    10      /* x y z rx ry rz slider dial brake accel */
#define GENERIC_BUTTONS 32
#define GENERIC_ROLES   6       /* lx ly rx ry l2 r2 */
#define GENERIC_NO_AXIS 0xFF
#define GENERIC_KEYS    24      /* controls that are no numbered button: Home, Menu, ... */

typedef struct {
    uint32_t buttons;               /* bit n - 1: button n */
    uint8_t  axis[GENERIC_AXES];    /* 0..255 */
    uint16_t axes;                  /* bit per axis that the pad has */
    int8_t   hat;                   /* 0..7 clockwise, -1: at rest */
    uint32_t keys;                  /* bit per slot of the pad's keys */
} generic_raw;

typedef struct {
    uint8_t  role[GENERIC_ROLES], invert[GENERIC_ROLES];
    uint32_t button[GENERIC_BUTTONS];   /* PAD_* */
    uint32_t key[GENERIC_KEYS];         /* PAD_* */
    uint8_t  hat_up;                /* the hat's value for up */
} generic_map;

void generic_raw_get(const void *ctx, generic_raw *out);
void generic_map_get(const void *ctx, generic_map *out);
void generic_map_set(void *ctx, const generic_map *map);
/* Writes the pad's mapping file, or deletes it and goes back to the built-in
 * mapping. 0 if that failed. */
int  generic_map_save(void *ctx, const char *map_dir);
int  generic_map_forget(void *ctx, const char *map_dir);
int  generic_map_is_own(const void *ctx);       /* it came from a file */
int  generic_rumbles(const void *ctx);          /* always: unknown ones are tried as Xbox */

/* ---- keyboards and mice (kbm_hid.c), AnyController ---- */

#define KBM_HID_KEYS  1
#define KBM_HID_MOUSE 2
extern const pad_profile kbm_profile;

/* Prepares ctx from the report descriptor. Returns which it is, 0: neither. */
int kbm_hid_setup(void *ctx, const uint8_t *desc, int len);
int kbm_hid_has(const void *ctx);
int hid_is_pad(const uint8_t *desc, int len);   /* it has a gamepad or a joystick in it */
/* One report. What it holds is written as a boot keyboard report, and as a mouse
 * report with 16-bit movement: buttons, 0, 0, wheel, X, Y. Returns which of them. */
int kbm_hid_read(void *ctx, const uint8_t *rep, int len, uint8_t key[8], uint8_t mouse[8]);
/* These devices report changes only, and a report that the system's driver gets is
 * lost here: a key would stay down. So the device is asked now and then what it holds. */
int kbm_hid_held(const void *ctx, int *rid);    /* a key or button is down, in report *rid (0: it has no ids) */
int kbm_hid_asked(const void *ctx, int i);      /* the i-th report that has any, -1: no more */
int kbm_hid_has_ids(const void *ctx);
int kbm_hid_same(const void *ctx, const uint8_t *rep, int len);    /* it says what is known already */
/* Class of device: a keyboard, a mouse, or both in one. */
int profile_class_is_kbm(uint32_t class_of_device);

#endif
