/*
 * Pads whose extra buttons (M1, M2, L4, ...) only come over an interface of the
 * maker's own, beside the Xbox one they are played through. That one is read as
 * well, where the device has it; the Xbox one goes on working if it stays silent.
 */
#ifndef CONTROLLERS_VENDOR_PAD_H
#define CONTROLLERS_VENDOR_PAD_H

#include "../controller.h"

enum { VENDOR_NONE, VENDOR_FLYDIGI_1, VENDOR_FLYDIGI_2, VENDOR_FLYDIGI_2U, VENDOR_GAMESIR };

int vendor_kind(uint16_t vid, uint16_t pid);
/* The USB interface number its own reports come from, -1: any HID one. */
int vendor_interface(int kind);
/* A whole state out of one of its own reports. False: it is none. */
bool vendor_parse(int kind, const uint8_t *r, int len, NormalizedInput *out);
/* Command k that asks for those reports, unasked they may not come. 0: no more. */
int vendor_command(int kind, int k, uint8_t out[64]);

#endif
