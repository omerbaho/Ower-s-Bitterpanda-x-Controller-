#include "../include/battery_notice.h"
#include "../include/notice.h"

#include <stddef.h>
#include <string.h>

#define AGAIN_MS 60000      /* a loose cable says "charging" once */

static struct {
    bool greeted, charging, low_told;
    long charge_told;
} places[BATTERY_PLACES];

void battery_notice(int place, const char *name, int pct, bool charging, int low,
                    long now)
{
    if (place < 0 || place >= BATTERY_PLACES)
        return;
    if (!name) {
        memset(&places[place], 0, sizeof(places[place]));
        return;
    }
    if (!places[place].greeted) {
        /* That it connected is said elsewhere; this waits for the battery,
         * however late it is told. */
        if (pct < 0 && !charging)
            return;
        places[place].greeted = true;
        places[place].charging = charging;
        if (charging)
            places[place].charge_told = now;
        if (pct >= 0 && !charging && pct <= low) {
            places[place].low_told = true;
            notice("%s bağlandı, pil az (%%%d). Şarja tak", name, pct);
        } else if (pct >= 0) {
            notice("%s bağlandı, pil %%%d%s", name, pct, charging ? ", şarj alıyor" : "");
        } else {
            notice("%s şarj alıyor", name);
        }
        return;
    }
    if (charging && !places[place].charging) {
        places[place].low_told = false;
        if (!places[place].charge_told || now - places[place].charge_told >= AGAIN_MS) {
            places[place].charge_told = now;
            if (pct >= 0)
                notice("%s şarj alıyor, pil %%%d", name, pct);
            else
                notice("%s şarj alıyor", name);
        }
    }
    places[place].charging = charging;
    if (!charging && pct >= 0 && pct <= low && !places[place].low_told) {
        places[place].low_told = true;
        notice("%s: pil az (%%%d). Şarja tak", name, pct);
    }
}
