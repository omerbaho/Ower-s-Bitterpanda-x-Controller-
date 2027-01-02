/*
 * Bluetooth transport (see bluetooth.h).
 */

#include "../../include/transport/bluetooth.h"
#include "../../include/console_log.h"
#include "../../include/controller.h"
#include "../../include/game_rumble.h"
#include "../../include/remap.h"
#include "../../include/inputs.h"
#include "../../include/controllers/wheel.h"
#include "../../include/battery_notice.h"
#include "../../include/haptics.h"
#include "../../include/trigger_fx.h"
#include "../../include/sound_out.h"
#include "../../include/tile.h"
#include "../../include/pad_convert.h"
#include "../../include/players.h"
#include "../../include/vpad.h"
#include "../../include/web.h"

#include "../bluetooth/hci_usb.h"
#include "../bluetooth/host.h"
#include "../bluetooth/learn.h"
#include "../bluetooth/log.h"
#include "../bluetooth/profiles.h"
#include "../bluetooth/util.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define STATE_DIR      "/data/anycontroller"
#define PS5_LOG_PATH   STATE_DIR "/ps5.log"    /* test versions only */
#define LOG_PATH       STATE_DIR "/bluetooth.log"
#define DB_PATH        STATE_DIR "/pads.db"
#define OFF_FLAG       STATE_DIR "/no_bluetooth"
#define HAPTICS_PATH   STATE_DIR "/haptics.txt"
#define TRIGGER_PATH   STATE_DIR "/trigger.txt"
#define REMAP_PATH     STATE_DIR "/buttons.txt"
#define EXTRAS_PATH    STATE_DIR "/extras.txt"
#define PHONES_PATH    STATE_DIR "/headphones.txt"
#define PLAYERS_BUSY   STATE_DIR "/players_busy"

#define OPEN_TRIES     5
#define OPEN_RETRY_MS  3000
#define OPEN_LATER_MS  300000   /* after OPEN_TRIES failures */

/* Looking for pads in pairing mode. A search takes air time from every pad
 * that is connected, and makes this process read events the system may need,
 * so it runs in short bursts: longer ones for a while after starting or losing
 * a pad, when someone is likely to be pairing. */
#define SEARCH_KEEN_MS       180000
#define SEARCH_KEEN_BURST    2200
#define SEARCH_BURST         1300    /* next to connected controllers, the PS5's too */
#define SEARCH_KEEN_EVERY_MS 13000
#define SEARCH_EVERY_MS      30000
/* A search shuts the PS5's own controllers out, and so does each try to pair a
 * pad. However keen it is, no other search begins before a DualSense that calls
 * could just be heard: it calls for some 5 s, and a search and what goes
 * before it take 5. Next to a controller that the PS5 has already, it is less urgent. */
#define RETRY_LATER_MS       5000
#define DEAF_MS              2000
#define DEAF_NEXT_MS         12000
/* With pads connected, it goes on for a minute after the last one, for the
 * others of a group, while nobody touches those. After that only once they have
 * all been put down for longer, and not for ever: a game in progress is never
 * disturbed. */
#define GROUP_MS             60000
#define GROUP_EVERY_MS       8000
#define GROUP_UNTOUCHED_MS   3000
#define UNTOUCHED_MS         10000
#define UNTOUCHED_MAX_MS     300000

/* Joy-Cons: SL and SR held this long split a pair, L + ZL and R + ZR held on
 * the two halves join it again. */
#define SPLIT_MS       1000
#define JOIN_MS        2000
/* A Joy-Con by itself waits for its other half. SL and SR held this long, as on
 * the Switch, and it is used alone. */
#define ALONE_MS       300
/* - and + held this long: the PS5 asks again who is playing. */
#define REPICK_MS      2000

/* Which player a controller is. The PS5 does not say who picked a virtual
 * DualSense, so it is worked out from what follows a button of that very
 * controller, and from nothing else: other controllers sign users in and bring
 * them to the front too.
 * - PS brings its user to the front;
 * - Cross in the user picker signs a user in, or brings one to the front;
 * - if neither happens, Cross picked the user who was in front already. */
#define PLAYERS_EVERY_MS  500
#define PS_MS             2500      /* from PS to its user in front */
#define SIGN_IN_MS        15000     /* from Cross to a new user signed in */
#define PICKED_MS         4000      /* from Cross to its user in front, if that is a change */

/* Better than all of that is the PS5's own log, where it says to whom it gives
 * a controller. Once it has, nothing is worked out any more. A controller that
 * had a user and is left without one for this long was switched off from the
 * PS5's menu, or its user signed out. */
#define ORPHAN_MS         1500
#define PS5_LOG_EVERY_MS  50

/* Circle in the user picker switches a DualSense off, so it does the same
 * here: the PS5 gets this long to see the button first. */
#define CANCEL_MS         200

/* A virtual DualSense that refuses input for this long is gone: disconnected
 * from the PS5's own menu. */
#define VPAD_GONE_MS   1000

#define BUZZ_MS          400
#define RUMBLE_EVERY_MS  16
#define STEP             12
#define KBM_ASLEEP_MS    120000  /* a keyboard not touched for this long goes without a word */
#define SOUND_FOR_MS     4000    /* hits from a game's sound: after a pad's last press */
#define FORCE_MS         60000
#define DS3_SHOWN_MS     40000
#define ROOM_TRY_MS      8000

typedef enum {
    BT_OFF,         /* disabled, or the console is not awake */
    BT_OPENING,     /* next try due at next_try_ms */
    BT_OPEN,
} BtState;

static BtHooks   hooks;
static BtState   state;
static host_t   *host;
static bool      disabled;
static int       tries;
static bool      failure_notified;
static long      next_try_ms;
static long      next_search_ms;
static long      keen_until_ms;
static long      force_until_ms;    /* asked for on the panel: search without a pause until then */
static int       failed_tries;      /* to pair, since the last pad connected or was asked for */
static bool      asked_room;        /* the PS5 has the chip because of that */
static long      room_until_ms;     /* ... and room for a DualSense: tried until then, 0: not asked for */

typedef struct {
    bool      used;             /* a controller is connected in this slot */
    bool      rumbles;          /* gets the game's rumble */
    bool      generic;          /* read by its own description: its buttons can be taught */
    long      buzz_until;       /* a short one says that it is connected */
    uint8_t   strong, weak;     /* its motors now, for the panel */
    uint16_t  vid, pid;
    char      name[32];
    Vpad     *vpad;             /* NULL for the half of a pair that has none */
    long      refused_since;    /* 0: input is accepted */
    long      connected_ms;
    long      touched_ms;       /* last time a control was away from rest */
    long motion_ms;                 /* when its sensors were last noted in the log */
    int motion_said;
    pad_state state;

    /* Joy-Cons. A left and a right one are played as one controller, on the
     * virtual pad of the half that connected first. */
    int       side;             /* JOYCON_LEFT, JOYCON_RIGHT, 0: not one */
    int       partner;          /* slot of the other half, -1: used alone */
    bool      alone;            /* split on purpose: not joined by itself */
    bool      waiting;          /* for its other half: not a controller yet */
    bool      typed;            /* its first report has been looked at */
    long      gesture_since;
    int32_t   user;             /* PS5 user who plays with it, 0: not known yet */
    int       light;            /* player its lights show */
    long      repick_since;     /* - and + are held, -1: done */
    bool      sure;             /* user is known, not supposed */
    long      orphan_ms;        /* the PS5 took its user away, 0: no */
    bool      gone;             /* the PS5 disconnected it */
    long      ps_ms;            /* last pressed, 0: never */
    long      picked_ms, cross_ms;  /* Cross: first and last time since the picker, 0: not yet */
    long      cancel_ms;        /* Circle in the picker, 0: no */
    uint32_t  held;             /* buttons of the last input */

    int       kbm;              /* no pad: a keyboard or mouse, KBM_HID_*; inputs.c plays with it */
} Pad;

static Pad pads[HOST_MAX_PADS];
static char typed_code[12];             /* what is to be typed on a keyboard that is being paired */
_Static_assert(INPUT_BT + HOST_MAX_PADS <= INPUT_OWNERS, "a keyboard in every slot");

/* ---- pads ---------------------------------------------------------------- */

static bool off_center(uint8_t v)
{
    return v < 128 - 40 || v > 128 + 40;
}

static bool in_use(const pad_state *st)
{
    return st->buttons || st->l2 > 30 || st->r2 > 30 ||
           off_center(st->lx) || off_center(st->ly) ||
           off_center(st->rx) || off_center(st->ry);
}

static void give_vpad(int slot)
{
    Pad *p = &pads[slot];

    p->refused_since = 0;
    p->user = 0;                /* a new one belongs to nobody: the PS5 asks */
    p->sure = false;
    p->ps_ms = p->picked_ms = p->cross_ms = p->cancel_ms = p->orphan_ms = 0;
    p->gone = false;
    p->vpad = vpad_create(VPAD_DEFAULT_USER);
    if (!p->vpad) {
        log_line("slot %d: the PS5 refused a virtual DualSense (errno %d)", slot, errno);
        hooks.notify("%s bağlandı ama PS5'te boş yer yok. Önce başka bir kolu kapat", p->name);
        return;
    }
    log_line("slot %d: virtual DualSense %d created for %s", slot, (int)p->vpad->handle, p->name);
    hooks.notify("%s kolu bağlandı. PS5'te kullanıcını seç", p->name);
}

/* Virtual pads that are gone: the PS5's log still speaks of them for a moment. */
static uint32_t old_vpads[8];

static bool was_ours(uint32_t device)
{
    for (size_t i = 0; i < sizeof(old_vpads) / sizeof(old_vpads[0]); i++)
        if (old_vpads[i] == device)
            return true;
    return false;
}

static void take_vpad(int slot)
{
    static unsigned next;

    if (pads[slot].vpad)
        old_vpads[next++ % (sizeof(old_vpads) / sizeof(old_vpads[0]))] = (uint32_t)pads[slot].vpad->handle;
    vpad_destroy(pads[slot].vpad);
    pads[slot].vpad = NULL;
}

static void join(int a, int b)
{
    int owner = pads[a].vpad ? a : b, other = owner == a ? b : a;

    take_vpad(other);
    pads[a].partner = b;
    pads[b].partner = a;
    pads[a].alone = pads[b].alone = false;
    pads[a].waiting = pads[b].waiting = false;
    pads[a].gesture_since = pads[b].gesture_since = 0;
    log_line("slots %d and %d: Joy-Cons joined", a, b);
    if (!pads[owner].vpad)
        give_vpad(owner);
    hooks.notify("Joy-Con çifti tek kol olarak hazır");
}

/* Ends a pair. The virtual pad stays with the half that is kept. */
static void part(int slot, int keep)
{
    int other = pads[slot].partner, gone = keep == slot ? other : slot;

    if (!pads[keep].vpad) {
        pads[keep].vpad = pads[gone].vpad;
        pads[keep].refused_since = pads[gone].refused_since;
        pads[keep].user = pads[gone].user;
        pads[keep].sure = pads[gone].sure;
        pads[keep].orphan_ms = pads[gone].orphan_ms;
        pads[keep].gone = pads[gone].gone;
        pads[keep].ps_ms = pads[gone].ps_ms;
        pads[keep].picked_ms = pads[gone].picked_ms;
        pads[keep].cross_ms = pads[gone].cross_ms;
        pads[gone].vpad = NULL;
    }
    pads[slot].partner = pads[other].partner = -1;
}

/* Its first report says whether it is a Joy-Con, and which. */
static void place(int slot)
{
    Pad *p = &pads[slot];

    p->typed = true;
    p->side = p->state.joycon;
    if (p->side) {
        snprintf(p->name + strlen(p->name), sizeof(p->name) - strlen(p->name), " (%c)",
                 p->side == JOYCON_LEFT ? 'L' : 'R');
        for (int i = 0; i < HOST_MAX_PADS; i++) {
            const Pad *q = &pads[i];
            if (i != slot && q->used && q->side && q->side != p->side && q->partner < 0 && !q->alone) {
                join(i, slot);
                return;
            }
        }
        p->waiting = true;
        log_line("slot %d: %s waits for its other half", slot, p->name);
        hooks.notify("%s bağlandı. Şimdi %s olanı eşleştir ya da tek kullanmak için SL + SR'yi basılı tut", p->name,
                     p->side == JOYCON_LEFT ? "sağ" : "sol");
        return;
    } else if (strcmp(p->name, "Joy-Con") == 0) {
        snprintf(p->name, sizeof(p->name), "NES Controller");   /* same ids */
        p->rumbles = false;
    }
    give_vpad(slot);
}

/* Held long enough? Fires once per hold. */
static bool gesture(Pad *p, bool held, long hold_ms, long now)
{
    if (!held) {
        p->gesture_since = 0;
        return false;
    }
    if (!p->gesture_since)
        p->gesture_since = now;
    if (p->gesture_since < 0 || now - p->gesture_since < hold_ms)
        return false;
    p->gesture_since = -1;
    return true;
}

static bool both_shoulders(const Pad *p)
{
    uint32_t want = p->side == JOYCON_LEFT ? PAD_L1 | PAD_L2 : PAD_R1 | PAD_R2;
    return (p->state.half_buttons & want) == want;
}

static void joycon_gestures(int slot, long now)
{
    Pad *p = &pads[slot];

    if (p->partner >= 0) {
        if (gesture(p, p->state.half_rail, SPLIT_MS, now)) {
            int other = p->partner;
            int keep = p->vpad ? slot : other;
            part(slot, keep);
            p->alone = pads[other].alone = true;
            log_line("slots %d and %d: Joy-Cons split", slot, other);
            give_vpad(keep == slot ? other : slot);
        }
        return;
    }
    if (p->waiting) {
        if (gesture(p, p->state.half_rail, ALONE_MS, now)) {
            p->waiting = false;
            p->alone = true;
            give_vpad(slot);
        }
        return;
    }
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        Pad *q = &pads[i];
        if (i == slot || !q->used || !q->side || q->side == p->side || q->partner >= 0 || q->waiting)
            continue;
        if (!both_shoulders(q))
            continue;
        if (gesture(p, both_shoulders(p), JOIN_MS, now))
            join(slot, i);
        return;
    }
    p->gesture_since = 0;
}

/* The two halves, held upright, as one controller. */
static void merge(const Pad *a, const Pad *b, pad_state *out)
{
    const pad_state *l = &(a->side == JOYCON_LEFT ? a : b)->state;
    const pad_state *r = &(a->side == JOYCON_LEFT ? b : a)->state;

    pad_state_reset(out);
    out->buttons = l->half_buttons | r->half_buttons;
    out->lx = l->half_x;
    out->ly = l->half_y;
    out->rx = r->half_x;
    out->ry = r->half_y;
    out->l2 = out->buttons & PAD_L2 ? 255 : 0;
    out->r2 = out->buttons & PAD_R2 ? 255 : 0;
    /* The emptier of the two halves that told theirs. */
    const pad_state *low = !r->has_battery || (l->has_battery && l->battery_pct < r->battery_pct) ? l : r;
    out->has_battery = low->has_battery;
    out->battery_pct = low->battery_pct;
    out->charging = l->charging || r->charging;
    /* One of the two aims: the right one, as on the Switch. */
    const pad_state *aims = r->has_motion ? r : l;
    out->has_motion = aims->has_motion;
    memcpy(out->gyro, aims->half_gyro, sizeof(out->gyro));
    memcpy(out->accel, aims->half_accel, sizeof(out->accel));
    out->extras = l->extras;
    for (int i = 0; i < r->extras.n; i++)
        extras_add(&out->extras, r->extras.code[i]);
}

/* A keyboard or mouse is connected, or gone. */
static void kbm_here(int slot, const pad_info *info, long now)
{
    static bool explained;
    Pad *p = &pads[slot];

    p->used = p->typed = true;
    p->partner = -1;
    p->connected_ms = p->touched_ms = now;
    p->kbm = info->kbm;
    p->vid = info->vid;
    p->pid = info->pid;
    snprintf(p->name, sizeof(p->name), "%s", p->kbm == KBM_HID_KEYS ? "Klavye" : p->kbm == KBM_HID_MOUSE ? "Fare" : "Klavye ve fare");
    force_until_ms = 0;
    failed_tries = 0;
    inputs_attach(INPUT_BT + slot, p->vid, p->pid);
    log_line("slot %d: %s (%04x:%04x)", slot, p->name, p->vid, p->pid);
    hooks.notify("Bluetooth %s bağlandı%s", p->kbm == KBM_HID_KEYS ? "klavye" : p->kbm == KBM_HID_MOUSE ? "fare" : "klavye ve fare",
                 explained ? "" : p->kbm & KBM_HID_KEYS ? ". Bir tuşa bas" : ". Bir düğmesine bas");
    explained = true;
}

static void kbm_gone(int slot, bool tell)
{
    Pad *p = &pads[slot];

    inputs_detach(INPUT_BT + slot);
    if (tell)
        hooks.notify("Bluetooth %s ayrıldı", p->kbm == KBM_HID_KEYS ? "klavye" : p->kbm == KBM_HID_MOUSE ? "fare" : "klavye ve fare");
    p->used = false;
    p->kbm = 0;
}

static uint64_t time_us(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000;
}

static void on_kbm(void *ud, int slot, const uint8_t *key, const uint8_t *mouse)
{
    long now = now_ms();

    (void)ud;
    if (!pads[slot].used || !pads[slot].kbm)
        return;
    pads[slot].touched_ms = now;
    if (key)
        inputs_keyboard(INPUT_BT + slot, key, 8, false);
    if (mouse)
        inputs_mouse(INPUT_BT + slot, mouse, 8, time_us());
}

static void on_code(void *ud, const char *code)
{
    (void)ud;
    snprintf(typed_code, sizeof(typed_code), "%s", code);
    hooks.notify("Klavyede %s yaz, sonra Enter'a bas", code);
}

static void on_connect(void *ud, int slot, const pad_info *info)
{
    Pad *p = &pads[slot];

    (void)ud;
    memset(p, 0, sizeof(*p));
    typed_code[0] = 0;
    if (info->kbm) {
        kbm_here(slot, info, now_ms());
        return;
    }
    p->used = true;
    p->partner = -1;
    p->connected_ms = p->touched_ms = now_ms();
    p->generic = strcmp(info->profile, generic_profile.name) == 0;
    snprintf(p->name, sizeof(p->name), "%s", p->generic ? "Bluetooth" : info->profile);
    p->rumbles = info->rumbles;
    p->buzz_until = p->connected_ms + BUZZ_MS;
    p->vid = info->vid;
    p->pid = info->pid;
    force_until_ms = 0;         /* found what was searched for */
    failed_tries = 0;
    game_rumble_reset(slot);
    log_line("slot %d: %s (%04x:%04x)", slot, info->profile, info->vid, info->pid);
}

/* Set once the PS5 has said who its players are. Without that, a controller
 * never gets a user, and Circle must stay an ordinary button. */
static bool players_known;

static void note_buttons(Pad *p, uint32_t buttons, long now)
{
    uint32_t pressed = buttons & ~p->held;

    p->held = buttons;
    if (pressed & PAD_PS)
        p->ps_ms = now;
    if (pressed & PAD_CROSS) {
        p->cross_ms = now;
        if (!p->picked_ms)
            p->picked_ms = now;
    }
    if ((pressed & PAD_CIRCLE) && players_known && !p->user && !p->picked_ms && !p->cancel_ms)
        p->cancel_ms = now;
}

/* The PS5 keeps a virtual DualSense with the user it was given to. A new one
 * makes it ask again. */
static void repick(int slot, uint32_t buttons, long now)
{
    Pad *p = &pads[slot];
    const uint32_t both = PAD_CREATE | PAD_OPTIONS;

    if ((buttons & both) != both) {
        p->repick_since = 0;
    } else if (!p->repick_since) {
        p->repick_since = now;
    } else if (p->repick_since > 0 && now - p->repick_since >= REPICK_MS) {
        log_line("slot %d: asking again who is playing", slot);
        take_vpad(slot);
        give_vpad(slot);
        p->repick_since = -1;
    }
}

/* ---- teaching a pad's buttons -------------------------------------------- */

#define LESSON_IDLE_MS  120000      /* nobody goes on with it: given up */
#define LESSON_DONE_MS  9000        /* the page says for this long that it worked */

static learn_t lesson;
static int     lesson_slot = -1;
static long    taught_ms;           /* when the last one ended well, 0: none lately */
static int     taught_slot;
static bool    taught_saved;

static void lesson_end(const char *why)
{
    if (lesson_slot >= 0) {
        log_line("slot %d: teaching its buttons: %s", lesson_slot, why);
        host_release_all(host, lesson_slot);
    }
    lesson_slot = -1;
}

static void lesson_begin(int slot, long now)
{
    generic_map map;
    NormalizedInput idle;
    pad_state st;
    void *ctx = host_generic(host, slot);

    if (!ctx)
        return;
    lesson_end("another one begins");
    generic_map_get(ctx, &map);
    learn_start(&lesson, &map, now);
    lesson_slot = slot;
    taught_ms = 0;
    /* The PS5 sees none of it: what was pressed is let go. */
    pad_state_reset(&st);
    pad_to_normalized(&st, &idle);
    if (pads[slot].vpad)
        vpad_submit_input(pads[slot].vpad, &idle);
    log_line("slot %d: teaching its buttons", slot);
}

static void lesson_feed(long now)
{
    generic_raw raw;
    void *ctx = host_generic(host, lesson_slot);

    if (!ctx) {
        lesson_slot = -1;
        return;
    }
    generic_raw_get(ctx, &raw);
    learn_feed(&lesson, &raw, now);
}

static void lesson_poll(long now)
{
    generic_raw raw;
    void *ctx;

    if (taught_ms && now - taught_ms > LESSON_DONE_MS)
        taught_ms = 0;
    if (lesson_slot < 0)
        return;
    lesson_feed(now);
    if (!(ctx = host_generic(host, lesson_slot)) || !pads[lesson_slot].used) {
        lesson_slot = -1;
        return;
    }
    if (lesson.state != LEARN_DONE) {
        if (now - lesson.touched_at > LESSON_IDLE_MS)
            lesson_end("given up");
        return;
    }
    /* The last button is let go of first: the PS5 would take it for a press. */
    generic_raw_get(ctx, &raw);
    if ((raw.buttons != lesson.rest.buttons || raw.keys != lesson.rest.keys) &&
        now - lesson.touched_at < 1500)
        return;
    generic_map_set(ctx, &lesson.map);
    taught_saved = generic_map_save(ctx, host_map_dir(host));
    taught_slot = lesson_slot;
    taught_ms = now;
    lesson_end("done");
}

/* The PAD_ bits in the order of remap.h. */
static const uint32_t pad_order[REMAP_N] = {
    PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3, PAD_UP, PAD_DOWN,
    PAD_LEFT, PAD_RIGHT, PAD_OPTIONS, PAD_CREATE, PAD_PS, PAD_TOUCHPAD,
};

static int on_raw(void *ud, int slot, const uint8_t *rep, int len)
{
    (void)ud;
    return pads[slot].used && !pads[slot].kbm &&
           extras_raw(slot, pads[slot].vid, pads[slot].pid, rep, len, true, now_ms());
}

/* The extra buttons that were taught on the panel. */
static void taught_extras(int slot, long now)
{
    Pad *p = &pads[slot];
    pad_state *st = &p->state;
    uint32_t down = 0, gone;

    for (int b = 0; b < REMAP_N; b++)
        if (st->buttons & pad_order[b]) down |= 1u << b;
    gone = extras_taught(slot, p->vid, p->pid, p->side ? 0 : down, &st->extras, now);
    for (int b = 0; b < REMAP_N; b++)
        if (gone >> b & 1) st->buttons &= ~pad_order[b];
    if (gone >> 6 & 1) st->l2 = 0;
    if (gone >> 7 & 1) st->r2 = 0;
}

static void on_state(void *ud, int slot, const pad_state *st)
{
    Pad *p = &pads[slot], *owner = p;
    NormalizedInput input;
    uint32_t buttons;
    long now = now_ms();

    (void)ud;
    if (!p->used)
        return;
    p->state = *st;
    if (p->kbm)
        return;                     /* its battery */
    taught_extras(slot, now);
    st = &p->state;
    if (st->has_motion && p->motion_said < 2 && (!p->motion_said || now - p->motion_ms > 10000)) {
        /* Lying on a table: about 0, 1000, 0 and next to no turning. */
        p->motion_said++;
        p->motion_ms = now;
        log_line("slot %d: motion sensors: pull %d %d %d (of 1000), turning %d %d %d degrees a second", slot,
                 st->accel[0] * 1000 / 8192, st->accel[1] * 1000 / 8192, st->accel[2] * 1000 / 8192,
                 st->gyro[0] / 16, st->gyro[1] / 16, st->gyro[2] / 16);
    }
    if (in_use(st))
        p->touched_ms = now;
    if (!p->typed)
        place(slot);
    if (p->side)
        joycon_gestures(slot, now);
    if (slot == lesson_slot) {
        lesson_feed(now);
        return;
    }

    if (p->partner >= 0) {
        pad_state both;
        merge(p, &pads[p->partner], &both);
        pad_to_normalized(&both, &input);
        if (!p->vpad)
            owner = &pads[p->partner];
        buttons = both.buttons;
    } else {
        pad_to_normalized(st, &input);
        buttons = st->buttons;
    }
    extras_note(owner->vid, owner->pid, &input.extras);
    if (!owner->vpad)
        return;
    note_buttons(owner, buttons, now);
    repick((int)(owner - pads), buttons, now);
    if (!owner->vpad)
        return;
    remap_apply((int)(owner - pads), owner->vid, owner->pid, &input);
    extras_apply(owner->vid, owner->pid, &input);
    if (vpad_submit_input(owner->vpad, &input) == 0) {
        owner->refused_since = 0;
    } else if (!owner->refused_since) {
        owner->refused_since = now;
        log_line("slot %d: the virtual DualSense refused input (errno %d)", slot, errno);
    }
}

static void phones_drop(int slot);

static void on_disconnect(void *ud, int slot)
{
    Pad *p = &pads[slot];
    bool had_vpad;

    (void)ud;
    keen_until_ms = now_ms() + SEARCH_KEEN_MS;
    if (!p->used)
        return;
    phones_drop(slot);
    extras_forget_place(slot);
    if (p->kbm) {                   /* asleep after a while: no news */
        kbm_gone(slot, now_ms() - p->touched_ms < KBM_ASLEEP_MS);
        return;
    }
    if (p->partner >= 0) {          /* the other half plays on by itself */
        part(slot, p->partner);
        hooks.notify("%s kolunun bağlantısı kesildi", p->name);
    }
    had_vpad = p->vpad != NULL;
    take_vpad(slot);
    if (had_vpad)
        hooks.notify("%s kolunun bağlantısı kesildi", p->name);
    p->used = false;
}

static void on_idle(void *ud)
{
    (void)ud;
    if (hooks.idle)
        hooks.idle();
    web_poll();
}

static void on_system(void *ud, host_system_news what)
{
    static long full_said_ms;

    (void)ud;
    switch (what) {
    case SYSTEM_CALL_LEFT:
        break;                      /* nothing to say if it connects at once */
    case SYSTEM_CALL_AGAIN:
        hooks.notify("DualSense'in PS tuşuna bir kez daha bas");
        break;
    case SYSTEM_REFUSED:
        hooks.notify("PS5 DualSense'i almadı. PS tuşuna basıp tekrar dene");
        break;
    case SYSTEM_FULL:
        if (!full_said_ms || now_ms() - full_said_ms > 5000)
            hooks.notify("PS5'e zaten 4 kol bağlı, en fazlası bu. Önce birini kapat");
        full_said_ms = now_ms();
        break;
    case SYSTEM_ASKED:
        asked_room = true;
        hooks.notify("Şimdi DualSense'in PS tuşuna bas");
        break;
    case SYSTEM_PAIRING:
        hooks.notify("PS5 kendisi kol arıyor. Program bir dakika bekleyecek");
        break;
    case SYSTEM_LEAVING:
        break;
    }
}

/* Switches a controller off, both halves of a pair. */
static void switch_off(int slot)
{
    int other = pads[slot].partner;

    if (pads[slot].kbm)
        kbm_gone(slot, false);
    if (other >= 0) {
        part(slot, slot);
        pads[other].used = false;
        host_power_off(host, other);
    }
    take_vpad(slot);
    pads[slot].used = false;
    host_power_off(host, slot);
}

/* The PS5 disconnected a virtual DualSense, or its user picker was left with
 * Circle: the controller is switched off too, as a DualSense would be. */
static void follow_removed_pads(long now)
{
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        Pad *p = &pads[i];

        if (!p->used || !p->vpad)
            continue;
        if (p->cancel_ms && now - p->cancel_ms >= CANCEL_MS) {
            log_line("slot %d: no user picked, switching the controller off", i);
            hooks.notify("%s kapatıldı: kullanıcı seçilmedi. Açmak için bir tuşuna bas",
                         p->partner >= 0 ? "Joy-Con pair" : p->name);
            switch_off(i);
        } else if (p->gone || (p->orphan_ms && now - p->orphan_ms >= ORPHAN_MS)) {
            log_line("slot %d: %s, switching the controller off", i,
                     p->gone ? "disconnected by the PS5" : "left without a user by the PS5");
            hooks.notify("%s kolu kapatıldı", p->partner >= 0 ? "Joy-Con pair" : p->name);
            switch_off(i);
        } else if (p->refused_since && now - p->refused_since >= VPAD_GONE_MS) {
            log_line("slot %d: disconnected by the console, switching the controller off", i);
            switch_off(i);
        }
    }
}

static void remove_pads(void)
{
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        if (pads[i].kbm)
            kbm_gone(i, false);
        take_vpad(i);
        pads[i].used = false;
    }
}

/* Keyboards and mice are let in while they are switched on in the panel. */
static void follow_kbm(void)
{
    bool on = inputs_bt_on();

    host_accept_kbm(host, on);
    for (int i = 0; i < HOST_MAX_PADS && !on; i++)
        if (pads[i].used && pads[i].kbm)
            switch_off(i);
}

/* ---- players ------------------------------------------------------------- */

static void set_user(int slot, int32_t user, bool sure, const char *why)
{
    pads[slot].sure = sure;
    if (pads[slot].user == user)
        return;
    pads[slot].user = user;
    log_line("slot %d: user %#x (%s)", slot, (unsigned)user, why);
}

static bool told_by_ps5;        /* its log names the owners */

/* Controllers of the PS5's own that are connected, as far as it is known. */
static int others(void)
{
    int n = console_log_controllers();

    for (int i = 0; i < HOST_MAX_PADS; i++)
        n -= pads[i].used && pads[i].vpad;
    return n > 0 ? n : 0;
}

static void read_console_log(long now)
{
    static const char *source;
    static bool told;
    static long next_ms;
    static uint32_t last_added;
    uint32_t devices[HOST_MAX_PADS];
    int slots[HOST_MAX_PADS], n = 0;
    ConsoleNews news;

    if (now < next_ms)
        return;
    next_ms = now + PS5_LOG_EVERY_MS;
    for (int i = 0; i < HOST_MAX_PADS; i++)
        if (pads[i].used && pads[i].vpad) {
            devices[n] = (uint32_t)pads[i].vpad->handle;
            slots[n++] = i;
        }
    while (console_log_next(devices, n, &news)) {
        if (news.event == CONSOLE_UNKNOWN) {
            log_show("the PS5 got no answer from a controller that connected to it");
            hooks.notify("PS5 bu kolu okuyamadı. Tekrarlarsa konsolu tamamen kapatıp aç");
        } else if (was_ours(news.device)) {
            continue;
        } else if (news.event == CONSOLE_ADDED) {
            last_added = news.device;
            host_system_has_pad(host);
        } else if (news.event == CONSOLE_CHECKED || news.event == CONSOLE_UNCHECKED) {
            bool good = news.event == CONSOLE_CHECKED;
            log_show("the PS5 has checked its DualSense %#x: %s", (unsigned)news.device, good ? "good" : "FAILED");
            if (news.device == last_added)
                host_system_checked(host, good);
            if (!good)
                hooks.notify("PS5 DualSense'i doğrulayamadı. Kolu kapat, sonra PS tuşuna yeniden bas");
        } else if (news.event == CONSOLE_LEAVING) {
            host_system_leaves_pad(host);
        }
        for (int i = 0; i < n; i++) {
            Pad *p = &pads[slots[i]];

            if (devices[i] != news.device)
                continue;
            if (news.event == CONSOLE_GONE) {
                p->gone = true;
                continue;
            }
            told_by_ps5 = true;
            if (news.user) {
                p->orphan_ms = 0;
                set_user(slots[i], news.user, true, "says the PS5");
            } else if (p->user && !p->orphan_ms) {
                p->orphan_ms = now;
            }
        }
    }
    host_system_count(host, others(), console_log_controllers() >= CONSOLE_MAX);
    if (!console_log_source())
        told_by_ps5 = false;        /* back to working it out */
    if (!told || source != console_log_source()) {
        told = true;
        source = console_log_source();
        if (source)
            log_line("the PS5's log: %s", source);
        else
            log_line("the PS5's log cannot be read: turning off from its menu goes unnoticed");
    }
}

/* Which of our controllers a change comes from: the one that pressed the button
 * for it last, not too long ago. -1: none, so another controller did it. */
static int by_ps(long now)
{
    int slot = -1;

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        if (p->used && p->vpad && p->ps_ms && now - p->ps_ms <= PS_MS &&
            (slot < 0 || p->ps_ms > pads[slot].ps_ms))
            slot = i;
    }
    return slot;
}

static int by_cross(long now, long within)
{
    int slot = -1;
    long latest = 0;

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        /* Once it is supposed to have a user, its Cross is part of a game. */
        long pressed = p->user ? p->picked_ms : p->cross_ms;
        if (p->used && p->vpad && !p->sure && pressed && now - pressed <= within && pressed > latest) {
            slot = i;
            latest = pressed;
        }
    }
    return slot;
}

/* The first question to the PS5 leaves a file behind until it is answered. If
 * the payload did not survive it, this version does not ask again. */
static bool first_question(Players *cur)
{
    char seen[32] = "";
    FILE *f;
    bool ok;

    f = fopen(PLAYERS_BUSY, "r");
    if (f) {
        if (!fgets(seen, sizeof(seen), f))
            seen[0] = '\0';
        fclose(f);
        if (strcmp(seen, ANYCONTROLLER_VERSION) == 0) {
            log_line("player lights are off: asking the PS5 for its players failed before");
            return false;
        }
    }
    f = fopen(PLAYERS_BUSY, "w");
    if (f) {
        fputs(ANYCONTROLLER_VERSION, f);
        fclose(f);
    }
    ok = players_read(cur);
    unlink(PLAYERS_BUSY);
    if (!ok)
        log_line("the PS5 does not say who its players are: no player lights");
    return ok;
}

static void show_players(long now)
{
    static Players last;
    static long next_ms;
    static enum { UNASKED, ANSWERED, REFUSED } answer;
    Players cur;
    int slot;
    int32_t joined = 0;
    bool playing = false;

    if (now < next_ms || answer == REFUSED)
        return;
    next_ms = now + PLAYERS_EVERY_MS;
    /* Not before a controller is in use: pairing never depends on this. */
    for (int i = 0; i < HOST_MAX_PADS; i++)
        playing |= pads[i].used && pads[i].vpad;
    if (!playing)
        return;
    if (answer == UNASKED) {
        answer = first_question(&last) ? ANSWERED : REFUSED;
        players_known = answer == ANSWERED;
        return;
    }
    if (!players_read(&cur))
        return;
    for (int i = 0; i < PLAYERS_MAX; i++)
        if (cur.user[i] && !player_number(&last, cur.user[i]))
            joined = cur.user[i];
    if (told_by_ps5) {
        joined = 0;
        last = cur;
    }
    if (joined && (slot = by_cross(now, SIGN_IN_MS)) >= 0)
        set_user(slot, joined, true, "signed in");
    if (cur.front != last.front && player_number(&cur, cur.front)) {
        if ((slot = by_ps(now)) >= 0)
            set_user(slot, cur.front, true, "came to the front with PS");
        else if (!joined && (slot = by_cross(now, PICKED_MS)) >= 0)
            set_user(slot, cur.front, true, "came to the front with Cross");
    }
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        Pad *p = &pads[i];
        if (!p->used || !p->vpad || told_by_ps5)
            continue;
        if (p->user && !player_number(&cur, p->user))
            set_user(i, 0, false, "signed out");
        else if (!p->user && p->picked_ms && now - p->picked_ms > PICKED_MS && player_number(&cur, cur.front))
            set_user(i, cur.front, false, "in front already");
    }
    last = cur;

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        Pad *p = &pads[i];
        const Pad *owner = p->partner >= 0 && !p->vpad ? &pads[p->partner] : p;
        int player = player_number(&cur, owner->user);

        if (!p->used || !p->typed || p->light == player)
            continue;
        p->light = player;
        host_set_player(host, i, player);
    }
}

/* ---- pads on the cable ---------------------------------------------------- */

static struct {
    bool            used, rumbles;
    int32_t         handle;
    char            name[24];
    uint16_t        vid, pid;
    NormalizedInput in;
    long            touched_ms, buzz_until;
    uint8_t         large, small;
} cable[BT_USB_PADS];

void bt_usb_pad(int u, int32_t handle, const char *name, uint16_t vid, uint16_t pid,
                bool rumbles, const NormalizedInput *in)
{
    if (u < 0 || u >= BT_USB_PADS)
        return;
    if (handle < 0) {
        memset(&cable[u], 0, sizeof(cable[u]));
        extras_forget_place(HOST_MAX_PADS + u);
        return;
    }
    if (!cable[u].used || cable[u].handle != handle) {
        memset(&cable[u], 0, sizeof(cable[u]));
        cable[u].used = true;
        cable[u].handle = handle;
        cable[u].in.left_stick_x = cable[u].in.left_stick_y = 128;
        cable[u].in.right_stick_x = cable[u].in.right_stick_y = 128;
        game_rumble_reset(HOST_MAX_PADS + u);
    }
    snprintf(cable[u].name, sizeof(cable[u].name), "%s", name);
    cable[u].vid = vid;
    cable[u].pid = pid;
    cable[u].rumbles = rumbles;
    if (in) {
        cable[u].in = *in;
        extras_note(vid, pid, &in->extras);
        if (in->cross || in->circle || in->square || in->triangle || in->l1 || in->r1 ||
            in->dpad_up || in->dpad_down || in->dpad_left || in->dpad_right || in->options ||
            in->l2_analog > 30 || in->r2_analog > 30 ||
            off_center(in->left_stick_x) || off_center(in->left_stick_y) ||
            off_center(in->right_stick_x) || off_center(in->right_stick_y))
            cable[u].touched_ms = now_ms();
    }
}

void bt_usb_raw(int u, uint16_t vid, uint16_t pid, const uint8_t *r, int len)
{
    extras_raw(HOST_MAX_PADS + u, vid, pid, r, len, false, now_ms());
}

void bt_usb_taught(int u, uint16_t vid, uint16_t pid, NormalizedInput *in)
{
    extras_release(in, extras_taught(HOST_MAX_PADS + u, vid, pid, extras_buttons(in), &in->extras, now_ms()));
}

void bt_usb_remap(int u, uint16_t vid, uint16_t pid, NormalizedInput *in)
{
    remap_apply(HOST_MAX_PADS + u, vid, pid, in);
    extras_apply(vid, pid, in);
}

const char *bt_pad_name(int32_t handle)
{
    for (int i = 0; i < HOST_MAX_PADS; i++)
        if (pads[i].used && pads[i].vpad && pads[i].vpad->handle == handle)
            return pads[i].partner >= 0 ? "Joy-Con" : pads[i].name;
    for (int u = 0; u < BT_USB_PADS; u++)
        if (cable[u].used && cable[u].handle == handle)
            return cable[u].name;
    return "Kol";
}

void bt_usb_motors(int u, uint8_t *large, uint8_t *small)
{
    *large = u >= 0 && u < BT_USB_PADS ? cable[u].large : 0;
    *small = u >= 0 && u < BT_USB_PADS ? cable[u].small : 0;
}

/* ---- rumble -------------------------------------------------------------- */

static uint8_t in_steps(uint8_t v)
{
    unsigned r = (v + STEP / 2) / STEP * STEP;

    return (uint8_t)(r > 255 ? 255 : r);
}

/* Since when each place has been charging, 0: it is not. */
static long charge_since[HOST_MAX_PADS + BT_USB_PADS];

static void charge_note(int slot, bool charging, long now)
{
    if (!charging)
        charge_since[slot] = 0;
    else if (!charge_since[slot])
        charge_since[slot] = now;
}

/* Minutes on charge as far as the program has seen, -1: not charging. */
static long charge_min(int slot)
{
    return charge_since[slot] ? (now_ms() - charge_since[slot]) / 60000 : -1;
}

/* Notifications: the battery once told, running out, charging, full. */
static void battery_tell(long now)
{
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        /* A pair of Joy-Cons is one controller. */
        bool here = p->used && (p->vpad || p->kbm) && !(p->partner >= 0 && p->partner < i);
        const char *name = !here ? NULL : p->generic ? "Kol" : p->name;
        int pct = here && p->state.has_battery && p->state.battery_pct <= 100 ? p->state.battery_pct : -1;
        /* An Xbox pad tells four levels only: 33 is its last but one. */
        battery_notice(i, name, pct, here && p->state.charging, p->vid == 0x045E ? 33 : 25, now);
    }
    for (int u = 0; u < BT_USB_PADS; u++) {
        const NormalizedInput *in = &cable[u].in;
        bool here = cable[u].used;
        int pct = here && in->has_battery && in->battery_level <= 100 ? in->battery_level : -1;
        battery_notice(HOST_MAX_PADS + u, here ? cable[u].name : NULL, pct, here && in->charging, cable[u].vid == 0x045E ? 33 : 25, now);
    }
}

static void speakers_tick(long now);

static void rumble(long now)
{
    battery_tell(now);
    for (int i = 0; i < HOST_MAX_PADS; i++)
        charge_note(i, pads[i].used && pads[i].state.charging, now);
    for (int u = 0; u < BT_USB_PADS; u++)
        charge_note(HOST_MAX_PADS + u, cable[u].used && cable[u].in.charging, now);
    static long next_ms;
    bool wanted = false;
    long touched = 0;
    uint8_t hit = 0, edge = 0;

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        if (!pads[i].used)
            continue;
        wanted |= pads[i].vpad && (pads[i].rumbles || (pads[i].partner >= 0 && pads[pads[i].partner].rumbles));
        if (pads[i].touched_ms > touched)
            touched = pads[i].touched_ms;
    }
    for (int u = 0; u < BT_USB_PADS; u++) {
        wanted |= cable[u].used && cable[u].rumbles;
        if (cable[u].touched_ms > touched)
            touched = cable[u].touched_ms;
    }
    speakers_tick(now);
    haptics_poll(now, wanted, touched);
    if (now < next_ms)
        return;
    next_ms = now + RUMBLE_EVERY_MS;
    struct { uint8_t strong, weak; } game[HOST_MAX_PADS] = { 0 };

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        bool any = p->rumbles || (p->partner >= 0 && pads[p->partner].rumbles);

        uint8_t large, small;

        if (!p->used || !p->vpad || !any)
            continue;
        if (!game_rumble_read(i, p->vpad->handle, now, &game[i].strong, &game[i].weak))
            game[i].strong = game[i].weak = 0;
        else if (game[i].strong || game[i].weak)
            haptics_own(now);
        /* PS5 games. In steps: a level that only trembles is no news to a pad. */
        haptics_get(i, (uint32_t)p->vpad->handle, now, &large, &small);
        large = in_steps(large);
        small = in_steps(small);
        if (large > game[i].strong)
            game[i].strong = large;
        if (small > game[i].weak)
            game[i].weak = small;
    }
    /* Hits from the sound of a game that sends none: for whoever is playing. */
    if (wanted)
        haptics_sound(now, &hit, &edge);
    hit = in_steps(hit);
    edge = in_steps(edge);
    for (int i = 0; i < HOST_MAX_PADS && (hit || edge); i++) {
        long used = pads[i].touched_ms;

        if (pads[i].partner >= 0 && pads[pads[i].partner].touched_ms > used)
            used = pads[pads[i].partner].touched_ms;
        if (!pads[i].used || !pads[i].vpad || now - used > SOUND_FOR_MS)
            continue;
        if (hit > game[i].strong)
            game[i].strong = hit;
        if (edge > game[i].weak)
            game[i].weak = edge;
    }
    for (int u = 0; u < BT_USB_PADS; u++) {
        uint8_t strong = 0, weak = 0, large, small;

        cable[u].large = cable[u].small = 0;
        if (!cable[u].used || !cable[u].rumbles)
            continue;
        if (!game_rumble_read(HOST_MAX_PADS + u, cable[u].handle, now, &strong, &weak))
            strong = weak = 0;
        else if (strong || weak)
            haptics_own(now);
        haptics_get(HOST_MAX_PADS + u, (uint32_t)cable[u].handle, now, &large, &small);
        if (in_steps(large) > strong)
            strong = in_steps(large);
        if (in_steps(small) > weak)
            weak = in_steps(small);
        if (now - cable[u].touched_ms <= SOUND_FOR_MS) {
            strong = hit > strong ? hit : strong;
            weak = edge > weak ? edge : weak;
        }
        cable[u].large = haptics_scale(now < cable[u].buzz_until ? 200 : strong);
        cable[u].small = haptics_scale(now < cable[u].buzz_until ? 200 : weak);
    }
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        Pad *p = &pads[i];
        int from = p->vpad || p->partner < 0 ? i : p->partner;  /* one virtual pad for two Joy-Cons */

        if (!p->used || !p->rumbles)
            continue;
        p->strong = haptics_scale(now < p->buzz_until ? 200 : game[from].strong);
        p->weak = haptics_scale(now < p->buzz_until ? 200 : game[from].weak);
        host_rumble(host, i, p->strong, p->weak);
    }
}

/* ---- the DualShock 3 ------------------------------------------------------ */

/* What came in from the USB side, which may not call into the host. */
static struct { bool due, taken, clone; unsigned char addr[6]; } ds3;
static long ds3_shown_ms;           /* the panel says it for a while */
static bool ds3_shown_ok;

bool bt_address(unsigned char out[6])
{
    if (disabled)
        return memset(out, 0, 6), false;
    if (state != BT_OPEN || ds3.due)
        return false;
    host_address(host, out);
    return true;
}

void bt_ds3_introduced(const unsigned char addr[6], bool clone)
{
    ds3.due = true;
    ds3.taken = addr != NULL;
    ds3.clone = clone;
    if (addr)
        memcpy(ds3.addr, addr, 6);
}

static void ds3_poll(long now)
{
    for (int i = 0; i < HOST_MAX_PADS; i++)
        if (pads[i].used && pads[i].vid == DS3_VID && pads[i].pid == DS3_PID && pads[i].connected_ms > ds3_shown_ms)
            ds3_shown_ms = 0;
    if (ds3_shown_ms && now - ds3_shown_ms > DS3_SHOWN_MS)
        ds3_shown_ms = 0;
    if (!ds3.due)
        return;
    ds3.due = false;
    ds3_shown_ms = now;
    ds3_shown_ok = ds3.taken;
    if (ds3.taken) {
        host_adopt_ds3(host, ds3.addr, ds3.clone);
        hooks.notify("DualShock 3 tanıtıldı. Kabloyu çıkar, sonra kolun PS tuşuna bas");
    } else {
        log_line("a DualShock 3 on the cable did not take this console's address");
        hooks.notify("DualShock 3 tanıtılamadı. Kabloyu çıkarıp yeniden tak");
    }
}

/* Its cable is being unplugged: it calls when PS is pressed. */
static bool ds3_waits(long now)
{
    return ds3_shown_ms && ds3_shown_ok && now - ds3_shown_ms <= DS3_SHOWN_MS;
}

/* ---- headphones ------------------------------------------------------------ */

#define PHONES_SEARCH_MS   60000
#define PHONES_BURST_MS    2200
#define PHONES_LOOSE_MS    600
#define PHONES_FIRST       5            /* the wireless pads' places in sound_out_shows() */

static host_headset phones;             /* as of the last round; its texts are the host's */
static char  phones_name[32];
static long  phones_until_ms;           /* searching until then, 0: no */
static long  phones_next_ms;
static bool  phones_played, phones_tried;
static struct { Ds4Sound s; long there_ms; } jacks[HOST_MAX_PADS];
static union { Ds4Sound ds4; WiiSound wii; } speakers[HOST_MAX_PADS];
static unsigned spk_sent, spk_waited;

static void on_headset(void *ud, int rate)
{
    (void)ud;
    sound_out_bt_begin(rate);
}

static int phones_sound(void *ud, float *stereo, int frames)
{
    (void)ud;
    return sound_out_bt(stereo, frames);
}

static void phones_drop(int slot)
{
    if (jacks[slot].s.open)
        sound_out_shows(PHONES_FIRST + slot, NULL, NULL);
    memset(&jacks[slot], 0, sizeof(jacks[slot]));
}

/* Controllers with a speaker: the DualShock 4 and the Wii Remote, of which the Wii U Pro
 * (it tells its battery) has none. A DualSense's is the PS5's own. */
static int speaker_kind(const Pad *p)
{
    if (p->vid == 0x054C && (p->pid == 0x05C4 || p->pid == 0x09CC))
        return 1;
    return p->vid == 0x057E && (p->pid == 0x0306 || p->pid == 0x0330) && !p->state.has_battery ? 2 : 0;
}

static void speakers_tick(long now)
{
    uint8_t r[DS4_SOUND_REPORT];
    bool any = false, ds4 = false;
    uint32_t device = 0;

    for (int i = 0; i < HOST_MAX_PADS; i++)
        if (pads[i].used && pads[i].vpad && speaker_kind(&pads[i])) {
            device = any ? device : (uint32_t)pads[i].vpad->handle;
            any = true;
            ds4 |= speaker_kind(&pads[i]) == 1;
        }
    for (int u = 0; u < BT_USB_PADS; u++)
        if (cable[u].used && cable[u].vid == 0x054C && (cable[u].pid == 0x05C4 || cable[u].pid == 0x09CC)) {
            device = any ? device : (uint32_t)cable[u].handle;
            any = true;
        }
    bool tone = any && sound_out_tone(now);
    /* Bluetooth headphones and the speaker share the air. The headphones go first: one
     * packet at a time for the speaker, and none for a while after the air was full. */
    static unsigned stalls;
    static long rest_until;
    bool shared = phones.stage == HEADSET_PLAYS;
    if (shared && phones.stalls > stalls) {
        rest_until = now + 5000;
        log_line("the air is full: the controller's speaker rests for the headphones");
    }
    stalls = shared ? phones.stalls : 0;
    /* Not back and forth with every sound: until it has been still for a while. */
    static long played_at;
    if (sound_speaker_heard(now))
        played_at = now;
    sound_speaker_shared(shared);
    host_share_air(host, shared && ds4 && played_at && now - played_at < 20000);
    /* Nothing that takes time while headphones are being connected. */
    bool linking = phones_until_ms || (phones.stage != HEADSET_NONE && phones.stage != HEADSET_PLAYS);
    pad_sound_all(sound_out_speaker_all());
    pad_sound_want(any && sound_out_speaker() == SPEAKER_AUTO);
    haptics_speaker(now, any && !linking && !(pad_sound_has() && sound_out_speaker() == SPEAKER_AUTO), sound_out_speaker(), device);
    if (!tone && sound_out_speaker() == SPEAKER_OFF)
        return;
    if (shared && now < rest_until) {
        memset(speakers, 0, sizeof(speakers));
        return;
    }
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        int kind = p->used && p->vpad ? speaker_kind(p) : 0, n;

        if (!kind || (kind == 1 && p->state.phones))
            memset(&speakers[i], 0, sizeof(speakers[i]));
        else if (kind == 1)
            for (int k = 0; k < (shared ? 1 : 3) && (n = ds4_speaker(&speakers[i].ds4, now, r)) > 0; k++) {
                if (host_sound_report(host, i, r, n)) {
                    spk_sent++;
                    continue;
                }
                spk_waited++;
                ds4_sound_keep(&speakers[i].ds4, r);
                break;
            }
        else if (kind == 2 && (n = wii_speaker(&speakers[i].wii, now, p->strong >= 40 || p->weak >= 60, r)) > 0)
            host_sound_report(host, i, r, n);
    }
}

static bool phones_paired(const unsigned char *addr)
{
    host_saved d;

    for (int i = 0; addr && i < host_saved_count(host); i++)
        if (host_saved_get(host, i, &d) && d.audio && memcmp(d.addr, addr, 6) == 0)
            return true;
    return false;
}

static void phones_bluetooth(long now)
{
    static long last, from, worst, late;

    /* For the log: a pause of this program is one in the sound. */
    if (phones.stage == HEADSET_PLAYS && last) {
        if (now - last > worst)
            worst = now - last;
        late += now - last > 40;
        if (now - from > 30000) {
            static unsigned sent, silent, lost;
            if (late || spk_sent || phones.silent > silent + 20 || phones.lost != lost)
                log_line("headphones, 30 s: %u packets, %u silent, %u lost; speaker %u, waited %u; late %ld times, %ld ms at most",
                         phones.packets - sent, phones.silent - silent, phones.lost - lost, spk_sent, spk_waited, late, worst);
            sent = phones.packets;
            silent = phones.silent;
            lost = phones.lost;
            spk_sent = spk_waited = 0;
            from = now;
            worst = late = 0;
        }
    }
    last = now;
    int was = phones.stage;

    host_headset_allow(host, sound_out_bluetooth(), sound_out_high());
    if (sound_out_asked('e')) {
        phones_until_ms = 0;
        host_headset_end(host);
    }
    if (sound_out_asked('c')) {
        if (phones_paired(sound_out_bt_addr())) {
            phones_until_ms = 0;
            phones_tried = true;
            host_headset_call(host, sound_out_bt_addr());
        } else {
            phones_until_ms = now + PHONES_SEARCH_MS;
        }
    }
    if (sound_out_asked('s')) {
        force_until_ms = 0;
        phones_until_ms = now + PHONES_SEARCH_MS;
        phones_next_ms = 0;
    }
    host_headset_get(host, &phones);
    if (phones.name && phones.name[0])
        snprintf(phones_name, sizeof(phones_name), "%s", phones.name);
    if (phones.stage == HEADSET_PLAYS && was != HEADSET_PLAYS) {
        sound_out_bt_is(phones.addr, phones.name);
        snprintf(phones_name, sizeof(phones_name), "%s", sound_out_bt_name(phones.addr));
        phones_until_ms = 0;
        phones_tried = false;
        hooks.notify("%s bağlandı. Oyunun sesi kulaklıkta", phones_name[0] ? phones_name : "Kulaklık");
        phones_played = true;
    } else if (phones.stage != HEADSET_PLAYS && was == HEADSET_PLAYS) {
        sound_out_bt_begin(0);
    }
    {
        static bool calm;
        if (phones.calm && !calm)
            hooks.notify("Kulaklığın sesi 20 saniye bekliyor. Şimdi kolunu aç");
        calm = phones.calm > 0;
    }
    if (phones.stage == HEADSET_NONE && phones_played) {
        phones_played = false;
        hooks.notify("Kulaklık ayrıldı");
    }
    if (phones.stage == HEADSET_NONE && phones.why[0] && (phones_tried || (phones_until_ms && was != HEADSET_NONE))) {
        phones_tried = false;
        hooks.notify(strcmp(phones.why, "none") == 0 ? "Kulaklığa ulaşılamadı. Açık ve yakında mı?"
                                                     : "Kulaklık bağlanamadı, tekrar dene");
    }
    if (phones_until_ms && now >= phones_until_ms) {
        phones_until_ms = 0;
        hooks.notify("Kulaklık bulunamadı. Eşleştirme moduna alıp tekrar ara");
    }
    if (phones_until_ms && phones.stage == HEADSET_NONE && now >= phones_next_ms)
        phones_next_ms = now + (host_headset_search(host, PHONES_BURST_MS) ? PHONES_BURST_MS + 300 : 400);
}

/* Those in a wireless DualShock 4. An Xbox pad has no such way over Bluetooth, and a
 * DualSense's jack is the PS5's own. */
static void phones_wireless(long now)
{
    uint8_t r[DS4_SOUND_REPORT];

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        if (p->used && p->state.phones && sound_out_jacks())
            jacks[i].there_ms = now;
        if (!p->used || !jacks[i].there_ms || now - jacks[i].there_ms > PHONES_LOOSE_MS) {
            phones_drop(i);
            continue;
        }
        if (!jacks[i].s.open) {
            sound_out_shows(PHONES_FIRST + i, "ds4", p->name);
            hooks.notify("Kulaklık kolda bulundu. Ses oradan da gelecek");
        }
        for (int k = 0; k < 3 && ds4_sound(&jacks[i].s, now, r); k++)
            if (!host_sound_report(host, i, r, sizeof(r))) {
                ds4_sound_keep(&jacks[i].s, r);
                break;
            }
    }
}

static void phones_closed(void)
{
    sound_out_bt_begin(0);
    memset(&phones, 0, sizeof(phones));
    phones.why = "";
    phones_until_ms = 0;
    phones_played = phones_tried = false;
    for (int i = 0; i < HOST_MAX_PADS; i++)
        phones_drop(i);
}

static size_t phones_state(char *out, size_t max, long now)
{
    size_t n = sound_out_state(out, max);
    int k = snprintf(out + n, max - n, ",\"stage\":%d,\"why\":\"%s\",\"name\":\"%s\",\"left\":%ld,\"known\":%s,\"battery\":%d}",
                     state == BT_OPEN ? phones.stage : 0, state == BT_OPEN && phones.why ? phones.why : "",
                     phones.stage && sound_out_bt_name(phones.addr)[0] ? sound_out_bt_name(phones.addr) : "",
                     phones_until_ms > now ? (phones_until_ms - now + 999) / 1000 : 0,
                     state == BT_OPEN && phones_paired(sound_out_bt_addr()) ? "true" : "false",
                     state == BT_OPEN && phones.stage == HEADSET_PLAYS ? phones.battery : -1);

    return n + (k > 0 ? (size_t)k < max - n ? (size_t)k : max - n - 1 : 0);
}

/* ---- looking for pads ---------------------------------------------------- */

static void search(long now)
{
    bool connected = false, half = false;
    long touched = 0, latest = 0;

    if (host_retry_soon(host)) {
        /* At once, twice. If that does not help, the next tries can wait for a
         * DualSense: they shut it out for longer than it calls. */
        failed_tries++;
        next_search_ms = now + (failed_tries > 2 ? RETRY_LATER_MS : 0);
    }
    if (now < next_search_ms)
        return;
    if (ds3_waits(now) && now >= force_until_ms)
        return;                     /* a search would not hear its call */
    if (phones_until_ms)
        return;                     /* the search for headphones is another one */
    if (room_until_ms || host_deaf_ms(host) > (others() ? DEAF_NEXT_MS : DEAF_MS))
        return;

    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        if (!p->used)
            continue;
        connected = true;
        if (p->touched_ms > touched)
            touched = p->touched_ms;
        if (p->connected_ms > latest)
            latest = p->connected_ms;
        if (p->side && p->partner < 0 && !p->alone)
            half = true;            /* its other half needs no virtual pad */
    }
    if ((!vpad_available() || console_log_controllers() >= CONSOLE_MAX) && !half)
        return;                     /* no room for another */

    bool force = now < force_until_ms;
    bool group = connected && now - latest < GROUP_MS;
    /* While headphones play, a search is heard: only if there is no controller at all. */
    if (!force && phones.stage && (connected || others()))
        return;
    if (!force && connected && !half && now - touched < (group ? GROUP_UNTOUCHED_MS : UNTOUCHED_MS))
        return;
    if (!force && connected && !group && now - touched > UNTOUCHED_MAX_MS)
        return;

    if (host_search(host, force || (!connected && !others()) ? SEARCH_KEEN_BURST : SEARCH_BURST))
        next_search_ms = now + (force ? SEARCH_KEEN_BURST + 300 : group ? GROUP_EVERY_MS : now < keen_until_ms ? SEARCH_KEEN_EVERY_MS : SEARCH_EVERY_MS);
    else
        next_search_ms = now + 500;     /* busy with a pad, or standing aside */
}

/* ---- the panel ----------------------------------------------------------- */

/* What the page tells the person to do now. */
typedef enum { UI_OPENING, UI_ERROR, UI_SEARCH, UI_FOUND, UI_PAIRING, UI_SETUP, UI_FAILED, UI_CONNECTED, UI_IDLE } UiPhase;

#define UI_FOUND_MS       1500
#define UI_AGAIN_MS       3500
#define UI_CONNECTED_MS   12000
#define UI_FAILED_MS      20000
#define NOTE_FAILED_MS    15000

static UiPhase       ui = UI_OPENING;
static long          ui_since_ms;
static host_progress ui_progress;
static int           ui_slot = -1;      /* the pad that connected last */
static bool          off_by_file;

/* Commands wait for bt_poll(): the page is also served while the host is busy. */
typedef struct { char name[12]; int slot; unsigned char addr[6]; bool has_addr; } Command;
static Command commands[8];
static int     n_commands;

static int pads_in_use(void)
{
    int n = 0;

    for (int i = 0; i < HOST_MAX_PADS; i++)
        n += pads[i].used && (pads[i].vpad || pads[i].kbm);
    return n;
}

static void set_ui(UiPhase phase, long now)
{
    static long failed_note_ms;

    if (ui == phase)
        return;
    if (phase == UI_FOUND && !ui_progress.known && ui != UI_FAILED)
        hooks.notify("%s bulundu, eşleştirme tuşunu bırak", ui_progress.kbm ? "Klavye ya da fare" : "Kol");
    if (phase == UI_FAILED && !ui_progress.known && (!failed_note_ms || now - failed_note_ms > NOTE_FAILED_MS)) {
        failed_note_ms = now;
        hooks.notify("Eşleşemedi, tekrar deniyorum. %s eşleştirme modunda tut", ui_progress.kbm ? "Klavyeyi ya da fareyi" : "Kolu");
    }
    ui = phase;
    ui_since_ms = now;
}

static void follow_progress(long now)
{
    static int last_pads;
    static bool active;
    static long lost_ms;                /* a try failed then, and no other has begun */
    host_progress p;
    int n = pads_in_use();

    if (state != BT_OPEN) {
        active = false;
        lost_ms = 0;
        last_pads = n;
        set_ui(failure_notified ? UI_ERROR : UI_OPENING, now);
        return;
    }
    host_progress_get(host, &p);
    if (p.stage) {
        /* "Let go" is shown long enough to be read, however fast it connects. */
        bool read_it = ui == UI_FOUND && now - ui_since_ms >= UI_FOUND_MS;
        UiPhase next = p.stage == HOST_PAIRING ? UI_PAIRING : UI_SETUP;
        bool again = lost_ms || ui == UI_FAILED;        /* the person has let go already */
        if (again && ui != UI_FOUND)
            next = p.stage == HOST_SETUP ? UI_SETUP : UI_PAIRING;
        else if (p.stage == HOST_FOUND || !active || (ui == UI_FOUND && !read_it))
            next = UI_FOUND;
        active = true;
        ui_progress = p;
        set_ui(next, now);
    } else if (n > last_pads) {
        long latest = 0;
        for (int i = 0; i < HOST_MAX_PADS; i++)
            if (pads[i].used && (pads[i].vpad || pads[i].kbm) && pads[i].connected_ms >= latest) {
                latest = pads[i].connected_ms;
                ui_slot = i;
            }
        active = false;
        set_ui(UI_CONNECTED, now);
        ui_since_ms = now;
        lost_ms = 0;
    } else if (active) {
        active = false;
        lost_ms = now;
    } else if (lost_ms && now - lost_ms < UI_AGAIN_MS) {
        /* the next try mostly comes at once: no alarm for that */
    } else if (lost_ms) {
        lost_ms = 0;
        set_ui(UI_FAILED, now);
    } else if ((ui == UI_CONNECTED && n && now - ui_since_ms < UI_CONNECTED_MS && now >= force_until_ms) ||
               (ui == UI_FAILED && now - ui_since_ms < UI_FAILED_MS)) {
        /* stays for a moment */
    } else {
        set_ui(n && now >= force_until_ms ? UI_IDLE : UI_SEARCH, now);
    }
    last_pads = n;
}

/* ,"map":[18 targets] of a controller whose buttons were changed */
static void put_remap(char *out, size_t max, size_t *n, int slot, uint16_t vid, uint16_t pid)
{
    const uint8_t *to = remap_get(slot, vid, pid);

    for (int b = -1; to && b <= REMAP_N; b++) {
        int k = b < 0 ? snprintf(out + *n, max - *n, ",\"map\":[")
              : b == REMAP_N ? snprintf(out + *n, max - *n, "]")
              : snprintf(out + *n, max - *n, "%s%u", b ? "," : "", to[b]);
        if (k > 0)
            *n += (size_t)k < max - *n ? (size_t)k : max - *n - 1;
    }
}

/* ,"extra":[[code,name,buttons it presses,down],...] */
static void put_extras(char *out, size_t max, size_t *n, uint16_t vid, uint16_t pid, bool usb, const Extras *held)
{
    ExtraUse x[16];
    int have = extras_list(vid, pid, usb, x, 16);

    for (int i = -1; have && i <= have; i++) {
        bool down = false;
        for (int k = 0; i >= 0 && i < have && k < held->n; k++)
            down |= held->code[k] == x[i].code;
        int w = i < 0 ? snprintf(out + *n, max - *n, ",\"extra\":[")
              : i == have ? snprintf(out + *n, max - *n, "]")
              : snprintf(out + *n, max - *n, "%s[%u,\"%s\",%u,%d]", i ? "," : "", (unsigned)x[i].code,
                         extras_name(x[i].code), (unsigned)x[i].mask, down);
        if (w > 0)
            *n += (size_t)w < max - *n ? (size_t)w : max - *n - 1;
    }
}

static size_t panel_state(char *out, size_t max)
{
    static const char *const phase[] = { "opening", "error", "search", "found", "pairing", "setup", "failed",
                                         "connected", "idle" };
    static const struct { uint32_t bit; const char *name; } names[] = {
        { PAD_CROSS, "cross" }, { PAD_CIRCLE, "circle" }, { PAD_SQUARE, "square" }, { PAD_TRIANGLE, "triangle" },
        { PAD_L1, "l1" }, { PAD_R1, "r1" }, { PAD_L2, "l2" }, { PAD_R2, "r2" }, { PAD_L3, "l3" }, { PAD_R3, "r3" },
        { PAD_UP, "up" }, { PAD_DOWN, "down" }, { PAD_LEFT, "left" }, { PAD_RIGHT, "right" },
        { PAD_OPTIONS, "options" }, { PAD_CREATE, "create" }, { PAD_PS, "ps" }, { PAD_TOUCHPAD, "touchpad" },
    };
    long now = now_ms();
    size_t n = 0;
    bool first = true;

#define PUT(...) do { int k_ = snprintf(out + n, max - n, __VA_ARGS__); \
                      if (k_ > 0) n += (size_t)k_ < max - n ? (size_t)k_ : max - n - 1; } while (0)
    PUT("{\"version\":\"%s\",\"phase\":\"%s\",\"since\":%ld,\"known\":%s,\"tries\":%u,\"failure\":\"%s\","
        "\"searchLeft\":%ld,\"full\":%s,\"off\":%s,\"rumble\":%d,\"last\":%d,\"others\":%d,\"tile\":\"%s\"",
        ANYCONTROLLER_VERSION, phase[ui], (now - ui_since_ms) / 1000, ui_progress.known ? "true" : "false",
        ui_progress.tries, host_failure(), now < force_until_ms ? (force_until_ms - now + 999) / 1000 : 0,
        !vpad_available() || console_log_controllers() >= CONSOLE_MAX ? "true" : "false",
        off_by_file ? "true" : "false", game_rumble_status(), ui_slot, state == BT_OPEN ? others() : 0,
        tile_status());
    PUT(",\"haptics\":{\"level\":%d,\"state\":\"%s\"}", haptics_level(), haptics_status());
    PUT(",\"trig\":{\"on\":%d,\"state\":\"%s\"}", trigger_fx_allowed(), trigger_fx_status());
    PUT(",\"sound\":{\"mode\":%d,\"state\":\"%s\"}", haptics_sound_mode(), haptics_sound_status());
    n += phones_state(out + n, max - n, now);
    if (lesson_slot >= 0 && lesson.state != LEARN_DONE)
        PUT(",\"lesson\":{\"slot\":%d,\"step\":\"%s\",\"n\":%d,\"of\":%d,\"press\":%s,\"used\":\"%s\"}", lesson_slot,
            learn_step_name(lesson.step), lesson.step, LEARN_STEPS, lesson.state == LEARN_PRESS ? "true" : "false",
            learn_step_name(lesson.used));
    ExtraLesson xl = extras_lesson(now);
    if (xl.step != XT_IDLE)
        PUT(",\"xteach\":{\"slot\":%d,\"step\":%d,\"n\":%d,\"code\":%u}", xl.place, xl.step, xl.presses, (unsigned)xl.code);
    if (state == BT_OPEN && (room_until_ms || (asked_room && host_room_left(host))))
        PUT(",\"room\":%ld", room_until_ms ? 20 : (host_room_left(host) + 999) / 1000);
    else
        asked_room = false;
    if (typed_code[0] && (ui == UI_FOUND || ui == UI_PAIRING || ui == UI_SETUP))
        PUT(",\"code\":\"%s\"", typed_code);
    if (ds3_shown_ms)
        PUT(",\"ds3\":%s", ds3_shown_ok ? "true" : "false");
    if (taught_ms)
        PUT(",\"taught\":{\"slot\":%d,\"saved\":%s}", taught_slot, taught_saved ? "true" : "false");
    PUT(",\"pads\":[");
    for (int i = 0; i < HOST_MAX_PADS; i++) {
        const Pad *p = &pads[i];
        const pad_state *st = &p->state;
        bool one = true;
        if (!p->used)
            continue;
        if (p->kbm) {
            PUT("%s{\"slot\":%d,\"pair\":-1,\"kbm\":%d,\"name\":\"%s\",\"vid\":%u,\"pid\":%u,\"battery\":%d}", first ? "" : ",",
                i, p->kbm, p->name, p->vid, p->pid, st->has_battery && st->battery_pct <= 100 ? st->battery_pct : -1);
            first = false;
            continue;
        }
        pad_state both;                 /* a pair of Joy-Cons is drawn as one */
        if (p->partner >= 0) {
            merge(p, &pads[p->partner], &both);
            st = &both;
        }
        const void *ctx = state == BT_OPEN ? host_generic(host, i) : NULL;
        PUT("%s{\"slot\":%d,\"pair\":%d,\"name\":\"%s\",\"vid\":%u,\"pid\":%u,\"ready\":%s,\"player\":%d,\"user\":%s,\"rumbles\":%s,\"generic\":%s,\"own\":%s,"
            "\"battery\":%d,\"charge\":%ld,\"strong\":%u,\"weak\":%u,\"lx\":%u,\"ly\":%u,\"rx\":%u,\"ry\":%u,\"l2\":%u,\"r2\":%u,\"buttons\":[",
            first ? "" : ",", i, p->partner, p->name, p->vid, p->pid, p->vpad ? "true" : "false", p->light,
            p->user || !players_known ? "true" : "false", p->rumbles ? "true" : "false",
            p->generic ? "true" : "false", ctx && generic_map_is_own(ctx) ? "true" : "false",
            st->has_battery && st->battery_pct <= 100 ? st->battery_pct : -1, charge_min(i), p->strong, p->weak,
            st->lx, st->ly, st->rx, st->ry, st->l2, st->r2);
        for (size_t b = 0; b < sizeof(names) / sizeof(names[0]); b++)
            if (st->buttons & names[b].bit) {
                PUT("%s\"%s\"", one ? "" : ",", names[b].name);
                one = false;
            }
        PUT("]");
        put_remap(out, max, &n, i, p->vid, p->pid);
        put_extras(out, max, &n, p->vid, p->pid, false, &st->extras);
        PUT("}");
        first = false;
    }
    for (int u = 0; u < BT_USB_PADS; u++) {
        const NormalizedInput *in = &cable[u].in;
        const struct { bool down; const char *name; } keys[] = {
            { in->cross, "cross" }, { in->circle, "circle" }, { in->square, "square" },
            { in->triangle, "triangle" }, { in->l1, "l1" }, { in->r1, "r1" }, { in->l3, "l3" },
            { in->r3, "r3" }, { in->dpad_up, "up" }, { in->dpad_down, "down" },
            { in->dpad_left, "left" }, { in->dpad_right, "right" }, { in->options, "options" },
            { in->create, "create" }, { in->ps_button, "ps" }, { in->touchpad, "touchpad" },
            { in->l2_analog > 128, "l2" }, { in->r2_analog > 128, "r2" },
        };
        bool one = true;
        if (!cable[u].used)
            continue;
        /* Its slot is one past the wireless ones: one digit, as the commands take. */
        PUT("%s{\"slot\":%d,\"pair\":-1,\"usb\":true,\"name\":\"%s\",\"vid\":%u,\"pid\":%u,\"ready\":true,\"player\":0,"
            "\"user\":true,\"rumbles\":%s,\"generic\":false,\"own\":false,\"battery\":%d,\"charge\":%ld,\"strong\":%u,\"weak\":%u,"
            "\"lx\":%u,\"ly\":%u,\"rx\":%u,\"ry\":%u,\"l2\":%u,\"r2\":%u,\"buttons\":[",
            first ? "" : ",", HOST_MAX_PADS + u, cable[u].name, cable[u].vid, cable[u].pid,
            cable[u].rumbles ? "true" : "false",
            in->has_battery && in->battery_level <= 100 ? in->battery_level : -1, charge_min(HOST_MAX_PADS + u),
            cable[u].large, cable[u].small,
            in->left_stick_x, in->left_stick_y, in->right_stick_x, in->right_stick_y,
            in->l2_analog, in->r2_analog);
        for (size_t b = 0; b < sizeof(keys) / sizeof(keys[0]); b++)
            if (keys[b].down) {
                PUT("%s\"%s\"", one ? "" : ",", keys[b].name);
                one = false;
            }
        PUT("]");
        put_remap(out, max, &n, HOST_MAX_PADS + u, cable[u].vid, cable[u].pid);
        put_extras(out, max, &n, cable[u].vid, cable[u].pid, true, &in->extras);
        PUT("}");
        first = false;
    }
    PUT("]");
    n += inputs_state(out + n, max - n);
    n += wheel_state(out + n, max - n);
    PUT(",\"saved\":[");
    first = true;
    for (int i = 0; state == BT_OPEN && i < host_saved_count(host); i++) {
        host_saved d;
        if (!host_saved_get(host, i, &d))
            break;
        PUT("%s{\"addr\":\"%02X%02X%02X%02X%02X%02X\",\"vid\":%u,\"pid\":%u,\"slot\":%d,\"kbm\":%d,\"audio\":%d,\"name\":\"%s\"}", first ? "" : ",",
            d.addr[5], d.addr[4], d.addr[3], d.addr[2], d.addr[1], d.addr[0], d.vid, d.pid, d.slot, d.kbm, d.audio != 0,
            d.audio ? sound_out_bt_name(d.addr) : "");
        first = false;
    }
    PUT("]}");
#undef PUT
    return n;
}

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool panel_command(const char *name, const char *arg)
{
    static const char *const known[] = { "search", "cancel", "rumble", "off", "forget", "forgetall", "retry", "stop",
                                         "teach", "skip", "back", "leave", "unteach", "tile", "room", "haptics", "sound", "map", "mapreset" };
    Command c;
    bool ok = false;

    if (strcmp(name, "inputs") == 0)
        return inputs_command(arg);
    if (strcmp(name, "wheel") == 0)
        return wheel_command(arg);
    if (strcmp(name, "xteach") == 0) {
        int slot = -1, u;
        if (sscanf(arg, "slot=%d", &slot) != 1 || slot >= HOST_MAX_PADS + BT_USB_PADS)
            return false;
        u = slot - HOST_MAX_PADS;
        if (slot < 0)
            extras_teach(-1, 0, 0, 0);
        else if (u < 0 ? pads[slot].used && !pads[slot].kbm : cable[u].used)
            extras_teach(slot, u < 0 ? pads[slot].vid : cable[u].vid, u < 0 ? pads[slot].pid : cable[u].pid, now_ms());
        else
            return false;
        return true;
    }
    if (strcmp(name, "extra") == 0) {
        unsigned vid, pid, code, mask;
        return sscanf(arg, "vid=%u&pid=%u&code=%u&mask=%u", &vid, &pid, &code, &mask) == 4 && vid < 0x10000 &&
               pid < 0x10000 && extras_set((uint16_t)vid, (uint16_t)pid, code, mask);
    }
    if (strcmp(name, "headphones") == 0)
        return sound_out_command(arg);
    if (strcmp(name, "trigger") == 0) {
        if (strcmp(arg, "on=0") != 0 && strcmp(arg, "on=1") != 0)
            return false;
        trigger_fx_allow(arg[3] == '1');
        return true;
    }
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        ok |= strcmp(name, known[i]) == 0;
    if (!ok || n_commands == (int)(sizeof(commands) / sizeof(commands[0])))
        return false;
    memset(&c, 0, sizeof(c));
    snprintf(c.name, sizeof(c.name), "%s", name);
    /* "level" is how strong the haptics are, handed over in the same place */
    const char *digit = strncmp(arg, "slot=", 5) == 0 ? arg + 5 : strncmp(arg, "level=", 6) == 0 ? arg + 6 : "";
    /* The pads on the cable come after the wireless ones, and can only be buzzed. */
    int most = strcmp(name, "rumble") == 0 ? HOST_MAX_PADS + BT_USB_PADS : HOST_MAX_PADS;
    c.slot = digit[0] >= '0' && digit[0] < '0' + most && !digit[1] ? digit[0] - '0' : -1;
    if (strncmp(arg, "addr=", 5) == 0 && strlen(arg) == 17) {
        c.has_addr = true;
        for (int i = 0; i < 6; i++) {
            int hi = hex(arg[5 + 2 * i]), lo = hex(arg[6 + 2 * i]);
            if (hi < 0 || lo < 0)
                return false;
            c.addr[5 - i] = (unsigned char)(hi << 4 | lo);
        }
    }
    if (strcmp(name, "map") == 0 || strcmp(name, "mapreset") == 0) {
        /* slot=N, and for "map" &from=B&to=T: handed over in the address */
        int slot = -1, from = 0, to = 0;
        int got = sscanf(arg, "slot=%d&from=%d&to=%d", &slot, &from, &to);
        if (got != (name[3] ? 1 : 3) || slot < 0 || slot >= HOST_MAX_PADS + BT_USB_PADS ||
            from < 0 || from >= REMAP_N || to < 0 || to > REMAP_NONE)
            return false;
        c.slot = slot;
        c.addr[0] = (unsigned char)from;
        c.addr[1] = (unsigned char)to;
    }
    if ((strcmp(name, "rumble") == 0 || strcmp(name, "off") == 0 || strcmp(name, "teach") == 0 ||
         strcmp(name, "unteach") == 0 || strcmp(name, "haptics") == 0 || strcmp(name, "sound") == 0) && c.slot < 0)
        return false;
    if (strcmp(name, "forget") == 0 && !c.has_addr)
        return false;
    commands[n_commands++] = c;
    return true;
}

static void forget(const unsigned char addr[6])
{
    host_saved d;

    for (int i = 0; i < host_saved_count(host); i++)
        if (host_saved_get(host, i, &d) && memcmp(d.addr, addr, 6) == 0) {
            if (d.audio)
                host_headset_end(host);
            else if (d.slot >= 0)
                switch_off(d.slot);
            break;
        }
    host_forget(host, addr);
}

static void begin_open(long delay_ms);

static void do_commands(long now)
{
    for (int i = 0; i < n_commands; i++) {
        const Command *c = &commands[i];

        log_line("panel: %s", c->name);
        if (strcmp(c->name, "stop") == 0) {
            raise(SIGTERM);
        } else if (strcmp(c->name, "haptics") == 0) {
            haptics_set(c->slot);
            for (int n = 0; n < HOST_MAX_PADS; n++)     /* to be felt at once */
                if (pads[n].used && pads[n].rumbles)
                    pads[n].buzz_until = now_ms() + 500;
            for (int u = 0; u < BT_USB_PADS; u++)
                cable[u].buzz_until = now_ms() + 500;
        } else if (strcmp(c->name, "sound") == 0) {
            haptics_set_sound(c->slot);
        } else if (strncmp(c->name, "map", 3) == 0) {
            int u = c->slot - HOST_MAX_PADS;
            if (u < 0 ? !pads[c->slot].used : !cable[u].used)
                continue;
            uint16_t vid = u < 0 ? pads[c->slot].vid : cable[u].vid;
            uint16_t pid = u < 0 ? pads[c->slot].pid : cable[u].pid;
            if (c->name[3])
                remap_reset(c->slot, vid, pid);
            else
                remap_set(c->slot, vid, pid, c->addr[0], c->addr[1]);
        } else if (strcmp(c->name, "tile") == 0) {
            tile_install(true);
        } else if (strcmp(c->name, "retry") == 0) {
            if (state == BT_OPENING) {
                failure_notified = false;
                begin_open(0);
            }
        } else if (state != BT_OPEN) {
            continue;
        } else if (strcmp(c->name, "search") == 0) {
            force_until_ms = now + FORCE_MS;
            phones_until_ms = 0;
            failed_tries = 0;
            next_search_ms = 0;
            if (ui == UI_CONNECTED || ui == UI_FAILED)
                set_ui(UI_SEARCH, now);
        } else if (strcmp(c->name, "cancel") == 0) {
            force_until_ms = 0;
        } else if (strcmp(c->name, "room") == 0) {
            force_until_ms = 0;
            room_until_ms = now + ROOM_TRY_MS;
        } else if (strcmp(c->name, "rumble") == 0) {
            if (c->slot >= HOST_MAX_PADS)
                cable[c->slot - HOST_MAX_PADS].buzz_until = now + BUZZ_MS;
            else if (pads[c->slot].used)
                pads[c->slot].buzz_until = now + BUZZ_MS;
        } else if (strcmp(c->name, "off") == 0) {
            if (pads[c->slot].used)
                switch_off(c->slot);
        } else if (strcmp(c->name, "teach") == 0) {
            lesson_begin(c->slot, now);
        } else if (strcmp(c->name, "skip") == 0) {
            learn_skip(&lesson, now);
        } else if (strcmp(c->name, "back") == 0) {
            learn_back(&lesson, now);
        } else if (strcmp(c->name, "leave") == 0) {
            lesson_end("left");
        } else if (strcmp(c->name, "unteach") == 0) {
            void *ctx = host_generic(host, c->slot);
            if (ctx) {
                if (lesson_slot == c->slot)
                    lesson_end("left");
                generic_map_forget(ctx, host_map_dir(host));
                host_release_all(host, c->slot);
            }
        } else if (strcmp(c->name, "forget") == 0) {
            forget(c->addr);
        } else if (strcmp(c->name, "forgetall") == 0) {
            host_saved d;
            for (int left = host_saved_count(host); left > 0 && host_saved_get(host, 0, &d); left--)
                forget(d.addr);
        }
    }
    n_commands = 0;
}

static void open_panel(void)
{
    const WebHooks web = { panel_state, panel_command, inputs_read, LOG_PATH };

    web_open(&web);
}

/* ---- the chip ------------------------------------------------------------ */

static void close_chip(void)
{
    haptics_close();
    phones_closed();
    /* Virtual pads first: they outlive the process if it is cut off while
     * waiting for the chip. Again after, for one that connected meanwhile. */
    remove_pads();
    host_close(host);
    remove_pads();
    console_log_close();
    host = NULL;
    state = BT_OFF;
}

static void begin_open(long delay_ms)
{
    tries = 0;
    next_try_ms = now_ms() + delay_ms;
    state = BT_OPENING;
}

static void try_open(void)
{
    host_events ev = { on_connect, on_state, on_disconnect, NULL, on_idle, on_system, on_kbm, on_code,
                       on_headset, phones_sound, on_raw };
    hci_t hci;

    tries++;
    if (hci_usb_open(&hci)) {
        host = host_open(hci, DB_PATH, &ev);
        if (host) {
            state = BT_OPEN;
            failure_notified = false;
            next_search_ms = 0;
            keen_until_ms = now_ms() + SEARCH_KEEN_MS;
            log_line("open, searching for controllers");
            if (hci.ops->missing_reads && hci.ops->missing_reads(hci.ctx) > 0)
                hooks.notify("Bluetooth'u başka bir program da kullanıyor. Eşleşme olmazsa onu kapat");
            return;
        }
        hci.ops->close(hci.ctx);
    }
    if (tries < OPEN_TRIES) {
        next_try_ms = now_ms() + OPEN_RETRY_MS;
        return;
    }
    log_line("Bluetooth does not answer after %d tries, trying again later", tries);
    if (!failure_notified) {
        failure_notified = true;
        hooks.notify("Bluetooth yanıt vermiyor. USB kollar çalışmaya devam eder");
    }
    begin_open(OPEN_LATER_MS);
}

/* ---- public -------------------------------------------------------------- */

void bt_init(const BtHooks *h)
{
    hooks = *h;
    mkdir(STATE_DIR, 0755);
    log_open(LOG_PATH);
    log_line("=== " APP_NAME " %s, based on AnyController ===", ANYCONTROLLER_VERSION);
    unlink(STATE_DIR "/onepress.txt");      /* of a test version */
    if (ANYCONTROLLER_TEST) {
        log_screen(hooks.notify);
        console_log_copy(PS5_LOG_PATH);
    } else {                    /* what test versions left: it holds user names */
        unlink(PS5_LOG_PATH);
        unlink(PS5_LOG_PATH ".1");
    }
    disabled = off_by_file = access(OFF_FLAG, F_OK) == 0;
    haptics_load(HAPTICS_PATH);
    trigger_fx_load(TRIGGER_PATH);
    sound_out_load(PHONES_PATH);
    phones_closed();
    remap_load(REMAP_PATH);
    extras_load(EXTRAS_PATH);
    inputs_load(STATE_DIR);
    wheel_load(STATE_DIR "/wheels.txt");
    open_panel();
    if (disabled)
        log_line("%s exists: Bluetooth is not used", OFF_FLAG);
    else
        begin_open(0);
}

void bt_sleep(void)
{
    web_close();
    if (disabled)
        return;
    log_line("rest mode: closing Bluetooth");
    close_chip();
}

void bt_wake(void)
{
    open_panel();               /* the network was gone: a new port */
    if (disabled)
        return;
    log_line("the console is awake again");
    begin_open(0);
}

bool bt_poll(int wait_ms)
{
    web_poll();
    do_commands(now_ms());
    follow_progress(now_ms());
    if (state == BT_OPENING && now_ms() >= next_try_ms)
        try_open();
    if (state != BT_OPEN) {
        rumble(now_ms());       /* pads on the cable do not wait for Bluetooth */
        return false;
    }

    follow_kbm();
    phones_bluetooth(now_ms());
    search(now_ms());
    host_poll(host, wait_ms);
    phones_wireless(now_ms());
    read_console_log(now_ms());
    follow_removed_pads(now_ms());
    show_players(now_ms());
    rumble(now_ms());
    ds3_poll(now_ms());
    if (room_until_ms && (host_make_room(host) || now_ms() >= room_until_ms))
        room_until_ms = 0;
    lesson_poll(now_ms());

    if (host_transport_lost(host)) {
        log_line("the Bluetooth chip stopped answering, opening it again");
        close_chip();
        begin_open(OPEN_RETRY_MS);
    }
    return true;
}

void bt_emergency(void)
{
    host_emergency();
}

void bt_shutdown(void)
{
    web_close();
    close_chip();
    console_log_copy(NULL);
    log_screen(NULL);
    log_line("stopped");
    log_close();
}
