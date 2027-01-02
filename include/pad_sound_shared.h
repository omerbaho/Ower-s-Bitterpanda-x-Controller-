/* What src/pad_sound.h and the code it puts into a game share: see there. */
#ifndef PAD_SOUND_SHARED_H
#define PAD_SOUND_SHARED_H

#include <stdint.h>

#define PS_MAGIC  0x33444E53u           /* "SND3" */
#define PS_PORTS  64
#define PS_BLOCKS 16
#define PS_BYTES  4096                  /* 512 frames, two floats each */

typedef struct {                        /* in the game's own data */
    uint32_t magic, on;
    uint64_t area;                      /* asked for by the game itself, 0: not yet */
    uint32_t tried, pad;
} PsShared;

typedef struct {
    uint64_t handle;                    /* 0: free */
    uint32_t type, format;              /* 0xFFFFFFFF: not known, it was there before */
    uint32_t calls, seen;               /* seen: which attributes were set, by bit */
    uint32_t volume[2];                 /* floats; counts if bit 1 of seen is set */
    uint8_t  state[64];                 /* as sceAudioOut2PortGetState says */
    uint8_t  sample[64];                /* the beginning of every fourth block */
} PsPort;

typedef struct {
    uint32_t magic, wanted;             /* the port that is copied, from 1 */
    uint32_t written, pad;
    PsPort   port[PS_PORTS];
    struct { uint32_t seq, bytes, volume[2], seen, pad; uint8_t d[PS_BYTES]; } block[PS_BLOCKS];
} PsArea;
/* Ports of the older library (sceAudioOutOutput): PS_OLD and its handle, type 0x200 + its own. */
#define PS_OLD     0x100000000ull
#define PS_AREA_SIZE 0x14000            /* whole pages */
_Static_assert(sizeof(PsArea) <= PS_AREA_SIZE, "room for it");

#endif
