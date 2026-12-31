/* Racing wheels on the cable. Steering is the left stick, the pedals are the triggers.
 * Only while switched on in the panel. The well-known ones are read by their layout,
 * others by their HID descriptor (wheel_hid.h), and which pedal and button is which
 * can be taught in the panel. */
#ifndef WHEEL_H
#define WHEEL_H

#include "../controller.h"
#include "wheel_hid.h"

const ControllerDriver *wheel_get_driver(void);

/* Which wheel a device is and how it is read; false: none, or nothing is known. */
bool wheel_identify(uint16_t vid, uint16_t pid, uint16_t bcd, const char *product, bool xbox,
                    const uint8_t *desc, int len, KbmWheelId *out);

/* What was taught is kept in this file. */
void wheel_load(const char *path);
/* How far it is turned, in degrees from the middle, for driving to be noticed. */
int  wheel_angle(void);
/* While a pedal or button is being taught, the game gets nothing of it. */
bool wheel_teaching(void);
/* "teach", "skip", "back", "leave", "forget". */
bool wheel_command(const char *what);
/* ,"wheel":{...} for the panel, nothing without a wheel. Returns the length written. */
size_t wheel_state(char *out, size_t max);
/* Said by main.c: the pad it plays with ("" for its own), and whether it is driving. */
void wheel_plays_with(const char *pad, bool driving);

#endif
