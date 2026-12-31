/*
 * The panel's tile in Media on the PS5's home screen: an app without a program,
 * whose link the PS5 opens in its browser.
 */
#ifndef TILE_H
#define TILE_H

#include <stdbool.h>

/* Puts the tile there, unless it is already, on a thread of its own: the PS5
 * may take its time. `again`: even if it failed or crashed before. */
void tile_install(bool again);

/* From the main loop: says on the screen how it went. */
void tile_poll(void (*notify)(const char *fmt, ...));

/* True while that thread works. */
bool tile_busy(void);

/* For the panel: "busy", "ok", "failed" or "" (nothing known). */
const char *tile_status(void);

#endif
