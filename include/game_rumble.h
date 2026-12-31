/*
 * Game rumble for Bluetooth controllers: what a game asks of a virtual
 * DualSense, read with scePadVirtualDeviceGetRemoteSetting. Found out by
 * padbridge (sub0x00001) and OmniPad CE's rumble fork (Spaced1127), GPL-3.0.
 */
#ifndef GAME_RUMBLE_H
#define GAME_RUMBLE_H

#include <stdbool.h>
#include <stdint.h>

/* The motors asked of the virtual pad `handle`, shaped for spinning-weight
 * motors. `slot` 0..5 keeps the shaping apart. False: nothing to be read. */
bool game_rumble_read(int slot, int32_t handle, long now, uint8_t *strong, uint8_t *weak);

/* For the panel: 0 not asked yet, 1 the PS5 answers, 2 a game has sent some,
 * -1 it cannot be read. */
int game_rumble_status(void);

/* A new controller in `slot`: no hold left over from the one before. */
void game_rumble_reset(int slot);

#endif
