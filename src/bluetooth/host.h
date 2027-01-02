/* Bluetooth HID host for game controllers, on a controller shared with the
 * console's own driver.
 *
 * Runs on one thread: host_poll() pumps the transport, dispatches what
 * arrived and advances every link's state machine. Every step that needs a
 * reply is retried or timed out, since a few packets go to the system's
 * driver instead of here.
 *
 *   pairing:    host_search() looks for a pad in pairing mode, connects,
 *               pairs, reads its vendor/product id over SDP and opens the
 *               HID channels. The link key and ids are stored.
 *   reconnect:  a stored pad that is switched on connects by itself; it is
 *               accepted, authenticated with the stored key and its HID
 *               channels accepted or opened.
 */
#ifndef PH_HOST_H
#define PH_HOST_H

#include "hci.h"
#include "pad.h"

#define HOST_MAX_PADS 6     /* AnyController: 6, so that Joy-Con pairs leave room for others */

typedef struct host host_t;

typedef enum {
    SYSTEM_CALL_LEFT,           /* a controller called the system: left to it */
    SYSTEM_CALL_AGAIN,          /* the system does not have it: its PS button has to be pressed again */
    SYSTEM_REFUSED,             /* the call was handed to the system, which did not take the controller */
    SYSTEM_FULL,                /* a controller called, but the PS5 has no room for another */
    SYSTEM_LEAVING,             /* it disconnects one */
    SYSTEM_PAIRING,             /* the PS5 is searching: nothing is searched for here */
    SYSTEM_ASKED,               /* host_make_room() */
} host_system_news;

typedef struct {
    void (*on_connect)(void *ud, int slot, const pad_info *info);
    void (*on_state)(void *ud, int slot, const pad_state *st);
    void (*on_disconnect)(void *ud, int slot);
    void *ud;
    /* Called every time the host waits (at least every 50 ms), including
     * while it waits for the controller to answer at start-up. Must be quick
     * and must not call into the host. NULL: nothing to do. */
    void (*idle)(void *ud);
    /* AnyController: about controllers that are not ours. NULL: ignored. */
    void (*on_system)(void *ud, host_system_news what);
    /* AnyController: what a keyboard or mouse holds now, in place of on_state (see
     * kbm_hid_read(); NULL: nothing new of that). */
    void (*on_kbm)(void *ud, int slot, const uint8_t *key, const uint8_t *mouse);
    /* A keyboard being paired: this has to be typed on it, then Enter. */
    void (*on_code)(void *ud, const char *code);
    /* AnyController: headphones begin to play, at this rate. */
    void (*on_headset)(void *ud, int rate);
    /* The sound for them: into `stereo` this many pairs, silence where there are none.
     * With NULL only how many there are. From within the host's waits too. */
    int  (*sound)(void *ud, float *stereo, int frames);
    /* AnyController: every report of a pad as it came, before on_state. Not 0: on_state
     * is wanted even if the pad's profile finds nothing in it. */
    int  (*on_raw)(void *ud, int slot, const uint8_t *rep, int len);
} host_events;

/* Prepares the controller and loads the paired pads from db_path. Returns
 * NULL if the controller does not answer. */
host_t *host_open(hci_t hci, const char *db_path, const host_events *ev);
void    host_close(host_t *h);

void host_poll(host_t *h, int timeout_ms);

/* AnyController: one short search, meant to be repeated. Returns 0 if it cannot
 * start now: a pad is being linked, or the system is being left alone. */
int  host_search(host_t *h, int ms);

/* AnyController: whether keyboards and mice are looked for and let in too. Those
 * that are connected stay: see host_power_off(). */
void host_accept_kbm(host_t *h, int on);

/* AnyController: headphones (a2dp.c). One pair at a time, and never found by the search
 * for pads: they have one of their own. high: more bits for the sound, and more air. */
void host_headset_allow(host_t *h, int on, int high);
int  host_headset_search(host_t *h, int ms);                    /* as host_search() */
void host_headset_call(host_t *h, const unsigned char addr[6]); /* paired ones */
void host_headset_end(host_t *h);
enum { HEADSET_NONE, HEADSET_CALLING, HEADSET_PAIRING, HEADSET_SETUP, HEADSET_PLAYS };
typedef struct {
    int stage;
    unsigned char addr[6];
    const char *name;           /* NULL or "" if not known */
    const char *why;            /* the last try failed: "none", "format", "setup", else "" */
    unsigned packets, silent, lost, stalls;
    int bitpool;
    int battery;                /* per cent, -1: not known */
    int calm;                   /* seconds its sound still waits for a controller to connect */
} host_headset;
void host_headset_get(const host_t *h, host_headset *out);

/* AnyController: what the PS5's log tells. It has a new controller: its link is
 * set up. It disconnects one of its own: the events of that are for the system. */
void host_system_has_pad(host_t *h);
void host_system_leaves_pad(host_t *h);
/* The PS5 has checked the controller it got last: it is genuine, or that could not
 * be found out. Until then nothing is read here. */
void host_system_checked(host_t *h, int good);
/* How many controllers of its own the PS5 has, and whether that and ours are all
 * it takes. Nobody is let in then. */
void host_system_count(host_t *h, int others, int full);

/* AnyController: the process is about to end without host_close(), from a signal
 * handler maybe: the system gets its calls back. */
void host_emergency(void);

/* Game rumble: changes the motors only, and sends nothing if they are the same. */
void host_rumble(host_t *h, int slot, uint8_t strong, uint8_t weak);

/* AnyController: sound for a pad's own jack, a whole output report. 0: not now. */
int  host_sound_report(host_t *h, int slot, const unsigned char *r, int n);
/* Headphones play and a pad's speaker as well: see ds4_share_air(). */
void host_share_air(host_t *h, int on);

/* For how long no controller of the PS5's own could have called, ms. Searching and
 * pairing shut the door on them; one that is not heard gives up after some 5 s. */
long host_deaf_ms(const host_t *h);

/* Leaves the chip to the PS5 for a while, so that a DualSense can connect. Pads that
 * are connected pause, and one that is just being linked is dropped. 0: not yet. */
int  host_make_room(host_t *h);
/* ... and how much of any such while is left, ms. */
long host_room_left(const host_t *h);

/* This console's Bluetooth address, lowest byte first. */
void host_address(const host_t *h, unsigned char out[6]);

/* A DualShock 3 (address lowest byte first) was given that address over the
 * cable: from now on its call is taken. It knows no pairing, so its link has no
 * key. `clone`: one that takes its reports on the other channel. */
void host_adopt_ds3(host_t *h, const unsigned char addr[6], int clone);

/* For the panel: the pad that is being connected now, if any. */
enum { HOST_NOTHING, HOST_FOUND, HOST_PAIRING, HOST_SETUP };
typedef struct {
    int stage;                  /* HOST_* */
    int known;                  /* paired before: it reconnects */
    int kbm;                    /* a keyboard or mouse */
    unsigned tries;             /* which try this is */
} host_progress;
void host_progress_get(const host_t *h, host_progress *out);

/* A pad without a profile of its own: its context for the generic_* calls of
 * profiles.h, NULL if `slot` has none. Good until the next host_poll(). */
void *host_generic(host_t *h, int slot);
const char *host_map_dir(const host_t *h);
/* Nothing is pressed on this pad until it says so again. */
void host_release_all(host_t *h, int slot);

/* Why the last pad was lost on the way: "timeout", "refused", "connect",
 * "silent", "" if nobody knows. "keylost" for one that works, but was not stored. */
const char *host_failure(void);

/* Paired pads, 0 <= i < host_saved_count(). */
typedef struct {
    unsigned char addr[6];
    uint16_t vid, pid;
    int slot;                   /* where it is connected, -1: it is not */
    int kbm;                    /* a keyboard or mouse */
    int audio;                  /* headphones */
} host_saved;
int  host_saved_count(const host_t *h);
int  host_saved_get(const host_t *h, int i, host_saved *out);
void host_forget(host_t *h, const unsigned char addr[6]);

/* A pad was lost while it was being paired: search again at once. */
int  host_retry_soon(host_t *h);

/* How many LE adverts came in since the start, and how many looked like pads. */
void host_le_seen(unsigned *adverts, unsigned *pads, int *scan_status);

/* AnyController: switches the pad in `slot` off and ends its link. It stays
 * paired: switched on again, it reconnects. */
void host_power_off(host_t *h, int slot);

/* AnyController: shows on the pad which player it is, 1 to 4, or 0 for none
 * yet. */
void host_set_player(host_t *h, int slot, int player);

/* The controller went away (rest mode): close and open again. */
int  host_transport_lost(const host_t *h);

#endif
