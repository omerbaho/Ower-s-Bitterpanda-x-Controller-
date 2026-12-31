/* What the PS5's notifications say about a controller's battery. */
#ifndef BATTERY_NOTICE_H
#define BATTERY_NOTICE_H

#include <stdbool.h>

#define BATTERY_PLACES 16

/* Call often for every place a controller can sit in. name: NULL while nothing
 * is there. pct: 0..100, -1: not told. low: at or under this it is running out.
 */
void battery_notice(int place, const char *name, int pct, bool charging, int low,
                    long now);

#endif
