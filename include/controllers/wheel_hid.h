/* Racing wheels read by where their controls sit in the report: the well-known ones
 * from a table, any other through its HID report descriptor, with what cannot be told
 * from that taught by the person who holds it. The wheels that the Control Hub knows
 * (G29, G923, T300 RS in PS4 position, Hori Apex) are read in hub/kbm_wheel.c.
 *
 * Ids, axes, buttons and commands come from Linux (hid-lg4ff, hid-lg, hid-thrustmaster),
 * berarma/new-lg4ff and oversteer, Kimplul/hid-tmff2, scarburato/t150_driver, her001/
 * tmdrv, gotzl/hid-fanatecff, JacKeTUs/linux-steering-wheels, sonik-br/
 * lgff_wheel_adapter and SDL. See NOTICE.md in src/controllers. No device was at hand. Pure C, host-tested. */
#ifndef WHEEL_HID_H
#define WHEEL_HID_H

#include "../../src/hub/kbm_wheel.h"

#include <stdbool.h>
#include <stdint.h>

/* KbmWheelId.mode beyond those of the hub. */
enum {
    WHEEL_HID = 100,        /* read here */
    WHEEL_PS_ANY,           /* another wheel in PlayStation mode: hub's reader, or its sticks */
    /* These are told to change their mode, and come back as another device. */
    WHEEL_TO_TM,            /* Thrustmaster at power-on, or in Xbox mode */
    WHEEL_TO_LOGI_HID,      /* Logitech for Xbox: to its PC mode */
    WHEEL_TO_LOGI_OWN,      /* an older Logitech posing as a Driving Force */
};
bool wheel_changes(int mode);

/* KbmWheelId.ffb beyond those of the hub: how range and spring are set. */
enum {
    WHEEL_FFB_TM_PC = 100,  /* as KBM_FFB_TM, in long reports */
    WHEEL_FFB_T150,
    WHEEL_FFB_DFP,          /* Driving Force Pro: its own range command */
    WHEEL_FFB_LOGI_FIX,     /* spring only: Momo, Driving Force */
};

/* What a button does: 1..18 as in KBM_BTN order of wheel_button_bit(), 0 nothing. */
enum { WB_NONE, WB_CROSS, WB_CIRCLE, WB_SQUARE, WB_TRIANGLE, WB_L1, WB_R1, WB_L2, WB_R2, WB_L3, WB_R3,
       WB_CREATE, WB_OPTIONS, WB_PS, WB_TOUCH, WB_UP, WB_DOWN, WB_LEFT, WB_RIGHT, WB_GEAR = 32 /* + 1..7, 7: R */ };

#define WHEEL_AXES    20
#define WHEEL_BUTTONS 64
enum { WR_STEER, WR_GAS, WR_BRAKE, WR_CLUTCH, WR_N };

typedef struct {
    uint16_t off;               /* bits, after the report's id */
    uint8_t  size, rid;
    int32_t  min, max;
    uint32_t usage;             /* page << 16 | usage */
} WheelField;

typedef struct {
    int8_t  axis;               /* -1: none */
    uint8_t rest, full;         /* where it is let go of (steering: turned left) and pressed (right), 0..255 */
    bool    guess;              /* rest is taken from the first report */
} WheelRole;

typedef struct {
    char       name[40];
    int        deg;
    bool       has_ids;
    bool       sure;            /* who does what is known, not supposed */
    bool       taught;
    uint8_t    n_axes, n_btn;
    WheelField axis[WHEEL_AXES], hat, btn[WHEEL_BUTTONS];
    WheelRole  role[WR_N];
    uint8_t    does[WHEEL_BUTTONS];
    /* as of the last reports */
    uint16_t   now[WHEEL_AXES]; /* 0..65535 */
    uint32_t   seen;            /* axes that have been reported */
    uint64_t   held;
    int        hat_now;         /* 0..7, -1 */
} WheelHid;

/* Whether this device is a wheel to be read (or first changed) here, and how. desc: of
 * the interface looked at, may be empty. xbox: it has an Xbox controller's interface. */
bool wheel_hid_identify(uint16_t vid, uint16_t pid, uint16_t bcd, const char *product, bool xbox,
                        const uint8_t *desc, int len, KbmWheelId *out);
const char *wheel_hid_name(uint16_t vid, uint16_t pid);     /* NULL: not in the table */
/* 0: nothing in it that could be steered with. */
int  wheel_hid_setup(WheelHid *w, uint16_t vid, uint16_t pid, const char *product, const uint8_t *desc, int len);
/* One report. False: none of ours. */
bool wheel_hid_feed(WheelHid *w, const uint8_t *r, int len);
void wheel_hid_raw(const WheelHid *w, KbmWheelRaw *out);
uint32_t wheel_button_bit(int does);

/* A line of the file that keeps what was taught, and back. */
int  wheel_hid_save(const WheelHid *w, char *out, int max);
bool wheel_hid_load(WheelHid *w, const char *line);

/* Teaching: one step after the other, each waits for a movement or a button. */
enum { WL_STEER, WL_GAS, WL_BRAKE, WL_CLUTCH, WL_R1, WL_L1, WL_CROSS, WL_CIRCLE, WL_SQUARE, WL_TRIANGLE,
       WL_OPTIONS, WL_CREATE, WL_PS, WL_STEPS };
typedef struct {
    int       step;             /* WL_STEPS: done */
    bool      release;          /* waits for that to be let go of */
    WheelHid  made;
    uint16_t  base[WHEEL_AXES];
    uint64_t  held;
    long      since;            /* of the movement seen now, 0: none */
    int       at;               /* its axis or button */
    long      touched;
} WheelLearn;
void wheel_learn_start(WheelLearn *l, const WheelHid *w, long now);
void wheel_learn_feed(WheelLearn *l, const WheelHid *w, long now);
void wheel_learn_skip(WheelLearn *l, const WheelHid *w, long now);
void wheel_learn_back(WheelLearn *l, const WheelHid *w, long now);
const char *wheel_learn_name(int step);

/* Commands. */
int  wheel_cmd_logi_own(uint16_t bcd, uint8_t out[2][7]);           /* count, 0: a real Driving Force */
int  wheel_tm_switch(uint16_t pid, const uint8_t answer[16], int len, int next);    /* value to send, -1: unknown */
#endif
