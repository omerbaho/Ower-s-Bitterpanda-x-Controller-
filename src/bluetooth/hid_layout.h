/* Where the controls sit in a device's input reports, from its HID report
 * descriptor: for keyboards and mice (kbm_hid.c) and racing wheels
 * (controllers/wheel_hid.c). Gamepads have their own reader (generic.c).
 *
 * Controls that follow one another in number and place are kept as one run, so
 * the 100 and more keys of a keyboard take one entry. */
#ifndef PH_HID_LAYOUT_H
#define PH_HID_LAYOUT_H

#include <stdint.h>

#define HID_RUNS 40

#define HID_APP_POINTER  0x10001u
#define HID_APP_MOUSE    0x10002u
#define HID_APP_JOYSTICK 0x10004u
#define HID_APP_GAMEPAD  0x10005u
#define HID_APP_KEYBOARD 0x10006u
#define HID_APP_KEYPAD   0x10007u

typedef struct {
    uint32_t app;               /* the collection it is in: page << 16 | usage */
    uint16_t page, usage;       /* of the first one */
    uint16_t off, count;        /* bits from the start of the report, after its id */
    uint8_t  size, rid;
    uint8_t  array;             /* each says which control is down, not whether its own is */
    uint8_t  relative;
    int32_t  min, max;
} hid_run;

typedef struct {
    uint8_t  n, has_ids;
    uint16_t bits;              /* of the longest report, without its id */
    hid_run  run[HID_RUNS];
} hid_layout;

/* 0: no usable descriptor. Pages other than desktop (1), simulation (2), keys (7)
 * and buttons (9) are left out. */
int hid_layout_read(hid_layout *l, const uint8_t *desc, int len);

/* Splits a report as it came into its id (0: it has none) and the rest. NULL: too short. */
const uint8_t *hid_report(const hid_layout *l, const uint8_t *rep, int *len, uint8_t *rid);

/* Control k of a run, in the report without its id. 0 if the report ends before it: *ok. */
int32_t hid_value(const hid_run *r, int k, const uint8_t *d, int len, int *ok);

#endif
