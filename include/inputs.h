/* Keyboard and mouse as one controller, on the cable or from a PC, with the keys
 * of each game; and the settings for racing wheels. Everything is off until
 * switched on in the panel: the PS5 and some games use such devices by
 * themselves, and cannot while this program holds them. */
#ifndef INPUTS_H
#define INPUTS_H

#include "controller.h"
#include "../src/hub/kbm_wheel.h"

/* How the panel tells the keyboard and mouse from a pad: vendor 0 and this. */
#define KBM_PID 0x4B4D

/* dir: where the settings are kept. */
void inputs_load(const char *dir);
void inputs_shutdown(void);

bool inputs_kbm_on(void);           /* anyone's keyboard and mouse are to be used now */
bool inputs_cable_on(void);         /* those on the cable: not while the game uses them by itself */
bool inputs_bt_on(void);            /* those on Bluetooth: they are this program's alone */
bool inputs_net_on(void);
bool inputs_wheel_on(void);
void inputs_wheel_cfg(KbmWheelCfg *cfg, int *spring);
/* What is driven now (KBM_LAYER_*). *axes: false where a wheel is no wheel, on
 * foot in GTA VI. */
int  inputs_vehicle(bool *axes);
bool inputs_wheel_joins(void);      /* it plays along with a controller, instead of being one more */
int  inputs_drive_known(void);      /* 1 driving, 0 on foot, as the game itself says; -1: it does not */
bool inputs_in_menu(void);          /* the PS5's own menu is in front */
/* Driving begins or ends: the keyboard's keys follow, where the game has some for it. */
void inputs_driving(bool on);
/* The pedals, which come as triggers, become what this game drives and brakes with. */
void inputs_pedals(NormalizedInput *in);

/* The game that runs: its title id, "" for none, NULL: not known. focus: 1 it is
 * in front, 0 the PS5's menu is, -1 not known. */
bool inputs_watch(void);            /* whether anyone wants to know */
void inputs_game(const char *title, int focus);

/* A setting or a button of the page, "name=value". */
bool inputs_command(const char *arg);
/* ,"inputs":{...} for the panel; returns the length written. */
size_t inputs_state(char *out, size_t max);
/* "profile" with arg "id=...", or "profiles": all of them. 0: no such thing. */
size_t inputs_read(const char *what, const char *arg, char *out, size_t max);

/* What F6, F8 and the panel ask for, once: the devices to be opened anew, or the
 * pad to make way for a real DualSense and come back. */
enum { INPUT_RECONNECT = 1, INPUT_PAUSE = 2 };
int  inputs_asked(void);
bool inputs_paused(void);
void inputs_set_paused(bool paused);
/* Something to be shown on the screen, once, or NULL. */
const char *inputs_say(void);

/* Reports of device `owner` (0..INPUT_OWNERS-1). has_mouse: it has a mouse interface
 * too. The mouse of INPUT_NET and those from INPUT_BT on move in 16 bits: buttons, 0,
 * 0, wheel, X, Y. */
#define INPUT_NET 4                 /* a PC on the network */
#define INPUT_BT  5                 /* Bluetooth, one for each slot there */
#define INPUT_OWNERS (INPUT_BT + 6)
void inputs_attach(int owner, uint16_t vid, uint16_t pid);
void inputs_detach(int owner);
void inputs_release_far(void);      /* nothing is held on those that are not on the cable */
void inputs_keyboard(int owner, const uint8_t *r, int len, bool has_mouse);
void inputs_mouse(int owner, const uint8_t *r, int len, uint64_t now_us);
int  inputs_devices(void);
/* What the keys and the mouse hold now. True while a key or button is down. */
bool inputs_frame(uint64_t now_us, NormalizedInput *out);
/* Instead of that while the keyboard and mouse are not in use. */
void inputs_idle(uint64_t now_us);

#endif
