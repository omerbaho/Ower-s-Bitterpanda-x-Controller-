/*
 * The headphone jack of an Xbox pad on a cable. Its headset is a second client of the
 * pad, with a number of its own: it is asked what it plays, woken and turned up; the
 * samples go another way (usb_sound.c). From xone (GPL-2.0-or-later).
 */
#ifndef GIP_SOUND_H
#define GIP_SOUND_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int      client;            /* its number, 0: nothing is plugged in */
    int      step;
    int      tries;
    long     t_step;
    uint8_t  in, out;           /* formats: microphone, headphones */
    int      rate;
    uint8_t  seq;
    uint16_t total, got;        /* of the long answer that is coming in */
    uint8_t  about[512];
    /* 0..64 bytes to the pad */
    void   (*send)(void *ud, const uint8_t *r, int len);
    void   (*way)(void *ud);    /* its interface for sound is to be opened */
    void    *ud;
} GipSound;

/* A message of the pad's (its whole packet). False: it is the pad's own. */
bool gip_sound_message(GipSound *g, const uint8_t *r, int len, long now);
/* Now and then. The client's number once it can be played to, else 0. */
int  gip_sound_ready(GipSound *g, long now);

#endif
