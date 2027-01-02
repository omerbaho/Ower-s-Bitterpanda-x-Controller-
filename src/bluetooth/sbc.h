/*
 * SBC, the sound codec that every Bluetooth headphone knows. One setting only:
 * joint stereo, 16 blocks of 8 subbands, loudness allocation, which every
 * headphone has to take.
 */
#ifndef SBC_H
#define SBC_H

#include <stdint.h>

#define SBC_BLOCKS  16
#define SBC_FRAMES  128             /* samples a frame holds, of each channel */
#define SBC_MAX     164             /* bytes of a frame, with bitpool 75 */

typedef struct {
    float x[2][80];
    int   rate, bitpool;
    int   dual;                     /* each channel for itself, with that bitpool each */
} sbc_t;

void sbc_start(sbc_t *s, int rate, int bitpool);
int  sbc_frame_bytes(int bitpool);
/* What a DualShock 4 takes: 32 kHz, two channels for themselves, 112 bytes a frame. */
void sbc_start_ds4(sbc_t *s, int rate);     /* 32000, or 16000: half the air */
/* SBC_FRAMES pairs of samples, -1..1. How many bytes it wrote. */
int  sbc_encode(sbc_t *s, const float *stereo, uint8_t *out);

#endif
