/*
 * Headphones: which ones there are, what the person chose, and the sound for them.
 *
 *   Bluetooth headphones          src/bluetooth/a2dp.c
 *   the jack of a pad, wireless   a DualShock 4 takes sound in its own reports
 *   the jack of a pad, on a cable its USB sound interface (DualShock 4, Switch 2 Pro
 *                                 and others), or Xbox's own way (gip_sound.c)
 *   USB headphones                the PS5 plays on most by itself; taken over only
 *                                 when that is chosen in the panel
 *
 * Everything here is for the main loop.
 */
#ifndef SOUND_OUT_H
#define SOUND_OUT_H

#include "sound_source.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void sound_out_load(const char *path);
void sound_out_poll(long now);              /* starts and stops the source */
void sound_out_stop(void);
void sound_out_listens(long now);           /* somebody hears it: said again and again */
float sound_out_gain(void);
bool sound_out_jacks(void);                 /* pads' jacks are used */
bool sound_out_usb(void);                   /* USB headphones are taken over */
bool sound_out_bluetooth(void);
bool sound_out_high(void);                  /* more bits */

/* The headphones of a2dp.c. */
void sound_out_bt_begin(int rate);          /* 0: over */
int  sound_out_bt(float *stereo, int frames);
const unsigned char *sound_out_bt_addr(void);       /* the last pair, NULL: none */
void sound_out_bt_is(const unsigned char addr[6], const char *name);
const char *sound_out_bt_name(const unsigned char addr[6]);

/* What the panel shows of the others. kind: "ds4", "xbox", "pad", "usb". */
void sound_out_shows(int place, const char *kind, const char *name);    /* kind NULL: gone */
#define SOUND_PLACES 12         /* 0..3 pads on the cable, 4 USB headphones, 5.. wireless pads */

bool sound_out_command(const char *arg);
/* True once after each: search, call, end. */
bool sound_out_asked(char what);
size_t sound_out_state(char *out, size_t max);

/* ---- a DualShock 4's jack over Bluetooth ---- */
#define DS4_SOUND_REPORT 462
typedef struct {
    SoundTap tap;
    bool     open;
    uint16_t count;
    long     sent;
    uint8_t  coder[700];                    /* an sbc_t */
} Ds4Sound;
/* The next report, 0: not yet. */
int  ds4_sound(Ds4Sound *s, long now, uint8_t out[DS4_SOUND_REPORT]);

#endif
