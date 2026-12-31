#include "learn.h"
#include "pad.h"

#include <string.h>

enum { K_BUTTON, K_TRIGGER, K_DPAD, K_STICK };

static const struct { const char *name; int kind; uint32_t bit; int role; } k_steps[LEARN_STEPS] = {
    { "cross", K_BUTTON, PAD_CROSS, 0 },     { "circle", K_BUTTON, PAD_CIRCLE, 0 },
    { "square", K_BUTTON, PAD_SQUARE, 0 },   { "triangle", K_BUTTON, PAD_TRIANGLE, 0 },
    { "up", K_DPAD, PAD_UP, 0 },             { "right", K_DPAD, PAD_RIGHT, 0 },
    { "down", K_DPAD, PAD_DOWN, 0 },         { "left", K_DPAD, PAD_LEFT, 0 },
    { "l1", K_BUTTON, PAD_L1, 0 },           { "r1", K_BUTTON, PAD_R1, 0 },
    { "l2", K_TRIGGER, PAD_L2, 4 },          { "r2", K_TRIGGER, PAD_R2, 5 },
    { "lx", K_STICK, 0, 0 },                 { "ly", K_STICK, 0, 1 },
    { "rx", K_STICK, 0, 2 },                 { "ry", K_STICK, 0, 3 },
    { "l3", K_BUTTON, PAD_L3, 0 },           { "r3", K_BUTTON, PAD_R3, 0 },
    { "create", K_BUTTON, PAD_CREATE, 0 },   { "options", K_BUTTON, PAD_OPTIONS, 0 },
    { "ps", K_BUTTON, PAD_PS, 0 },
};
#define STEP_UP    4
#define STEP_LEFT  7

#define T_REST     250      /* unchanged for this long: nothing is being pressed */
#define T_STUCK    2500     /* ... even if something is on: that is how the pad is */
#define T_SETTLE   60       /* a button, from its first report to a decision */
#define T_PULL     300      /* a trigger or stick, to see how far it goes */
#define PULLED     70       /* of 255: an axis was meant */
#define NEAR       36       /* an axis is back at rest */
#define JITTER     10

const char *learn_step_name(int step) { return step >= 0 && step < LEARN_STEPS ? k_steps[step].name : ""; }

static int off_by(uint8_t a, uint8_t b) { return a > b ? a - b : b - a; }

static void clear_hit(learn_t *w)
{
    w->hit_at = 0;
    w->hit_buttons = 0;
    w->hit_keys = 0;
    w->hit_hat = -1;
    memset(w->hit_dev, 0, sizeof w->hit_dev);
}

static void ask(learn_t *w, int step, long now)
{
    w->step = step;
    w->state = LEARN_RELEASE;
    w->asked_at = now;
    clear_hit(w);
}

void learn_start(learn_t *w, const generic_map *map, long now)
{
    memset(w, 0, sizeof *w);
    w->map = *map;
    w->used = -1;
    w->changed_at = w->touched_at = now;
    w->last.hat = -1;
    ask(w, 0, now);
}

/* ---- from one step to another ---------------------------------------------- */

static void remember(learn_t *w)
{
    w->before[w->step].map = w->map;
    memcpy(w->before[w->step].by_button, w->by_button, sizeof w->by_button);
    memcpy(w->before[w->step].by_axis, w->by_axis, sizeof w->by_axis);
    memcpy(w->before[w->step].by_key, w->by_key, sizeof w->by_key);
    w->before[w->step].by_hat = w->by_hat;
}

static void next(learn_t *w, long now)
{
    int to = w->step + 1;

    if (w->step == STEP_UP && w->by_hat) to = STEP_LEFT + 1;    /* a hat has all four */
    w->used = -1;
    w->touched_at = now;
    if (to >= LEARN_STEPS) {
        w->state = LEARN_DONE;
        return;
    }
    w->jumped[to] = (uint8_t)(w->step + 1);
    ask(w, to, now);
}

void learn_skip(learn_t *w, long now)
{
    if (w->state != LEARN_RELEASE && w->state != LEARN_PRESS) return;
    remember(w);
    next(w, now);
}

void learn_back(learn_t *w, long now)
{
    int to;

    if ((w->state != LEARN_RELEASE && w->state != LEARN_PRESS) || !w->jumped[w->step]) return;
    to = w->jumped[w->step] - 1;
    w->map = w->before[to].map;
    memcpy(w->by_button, w->before[to].by_button, sizeof w->by_button);
    memcpy(w->by_axis, w->before[to].by_axis, sizeof w->by_axis);
    memcpy(w->by_key, w->before[to].by_key, sizeof w->by_key);
    w->by_hat = w->before[to].by_hat;
    w->used = -1;
    w->touched_at = now;
    ask(w, to, now);
}

/* ---- giving a control its place --------------------------------------------- */

/* Whatever stood for this control stops doing so. */
static void free_bit(learn_t *w, uint32_t bit)
{
    int i;

    for (i = 0; i < GENERIC_BUTTONS; i++) if (w->map.button[i] == bit) w->map.button[i] = 0;
    for (i = 0; i < GENERIC_KEYS; i++) if (w->map.key[i] == bit) w->map.key[i] = 0;
}

static void give_axis(learn_t *w, int role, int axis, int invert)
{
    int i;

    for (i = 0; i < GENERIC_ROLES; i++) if (w->map.role[i] == axis) w->map.role[i] = GENERIC_NO_AXIS;
    w->map.role[role] = (uint8_t)axis;
    w->map.invert[role] = (uint8_t)invert;
    w->by_axis[axis] = (uint8_t)(w->step + 1);
}

static int first_bit(uint32_t v)
{
    int i;

    for (i = 0; i < 32; i++) if (v & (1u << i)) return i;
    return -1;
}

/* The axis that moved most, of those that no step has used. */
static int moved_axis(const learn_t *w, int free_only)
{
    int i, best = -1;

    for (i = 0; i < GENERIC_AXES; i++) {
        if (!(w->last.axes & (1u << i)) || w->hit_dev[i] < PULLED) continue;
        if (free_only && w->by_axis[i]) continue;
        if (best < 0 || w->hit_dev[i] > w->hit_dev[best]) best = i;
    }
    return best;
}

/* Whatever else the pad sent along with this control does nothing by itself. */
static void silence(learn_t *w, int but_button, int but_key)
{
    int i;

    for (i = 0; i < GENERIC_BUTTONS; i++)
        if ((w->hit_buttons & (1u << i)) && !w->by_button[i] && i != but_button) {
            w->map.button[i] = 0;
            w->by_button[i] = (uint8_t)(w->step + 1);
        }
    for (i = 0; i < GENERIC_KEYS; i++)
        if ((w->hit_keys & (1u << i)) && !w->by_key[i] && i != but_key) {
            w->map.key[i] = 0;
            w->by_key[i] = (uint8_t)(w->step + 1);
        }
}

static void wrong_one(learn_t *w, int by, long now)
{
    w->used = by - 1;
    w->touched_at = now;
    ask(w, w->step, now);
}

static void decide(learn_t *w, long now)
{
    int kind = k_steps[w->step].kind, role = k_steps[w->step].role, a, b = first_bit(w->hit_buttons);
    uint32_t bit = k_steps[w->step].bit, fresh = 0;

    /* Of several buttons at once, one that is still free. */
    for (a = 0; a < GENERIC_BUTTONS; a++)
        if ((w->hit_buttons & (1u << a)) && !w->by_button[a]) fresh |= 1u << a;
    if (fresh) b = first_bit(fresh);

    if (kind == K_STICK) {
        a = moved_axis(w, 1);
        if (a < 0) {
            a = moved_axis(w, 0);
            if (a >= 0) wrong_one(w, w->by_axis[a], now);
            else clear_hit(w);
            return;
        }
        remember(w);
        give_axis(w, role, a, !w->hit_up[a]);   /* asked for: right or down, which is up in value */
        next(w, now);
        return;
    }
    if (kind == K_TRIGGER) {
        a = moved_axis(w, 1);
        /* An axis that rests in the middle serves both triggers at once. With a
         * button beside it, the button is the better one. */
        if (a >= 0 && off_by(w->rest.axis[a], 128) < 40 && fresh) a = -1;
        if (a >= 0) {
            remember(w);
            free_bit(w, bit);
            silence(w, -1, -1);                 /* its digital half: the axis presses it already */
            give_axis(w, role, a, !w->hit_up[a]);
            next(w, now);
            return;
        }
    }
    if (kind == K_DPAD && w->hit_hat >= 0) {
        if (w->hit_hat & 1) {                   /* between two directions */
            clear_hit(w);
            return;
        }
        if (w->step != STEP_UP) {
            wrong_one(w, STEP_UP + 1, now);
            return;
        }
        remember(w);
        w->map.hat_up = (uint8_t)w->hit_hat;
        w->by_hat = (uint8_t)(w->step + 1);
        free_bit(w, PAD_UP);
        free_bit(w, PAD_DOWN);
        free_bit(w, PAD_LEFT);
        free_bit(w, PAD_RIGHT);
        silence(w, -1, -1);
        next(w, now);
        return;
    }
    if (b >= 0) {
        if (w->by_button[b]) {
            wrong_one(w, w->by_button[b], now);
            return;
        }
        remember(w);
        free_bit(w, bit);
        w->map.button[b] = bit;
        w->by_button[b] = (uint8_t)(w->step + 1);
        silence(w, b, -1);
        if (kind == K_TRIGGER) w->map.role[role] = GENERIC_NO_AXIS;
        next(w, now);
        return;
    }
    if (w->hit_keys) {
        uint32_t free_keys = 0;
        for (a = 0; a < GENERIC_KEYS; a++)
            if ((w->hit_keys & (1u << a)) && !w->by_key[a]) free_keys |= 1u << a;
        a = first_bit(free_keys ? free_keys : w->hit_keys);
        if (!free_keys) {
            wrong_one(w, w->by_key[a], now);
            return;
        }
        remember(w);
        free_bit(w, bit);
        w->map.key[a] = bit;
        w->by_key[a] = (uint8_t)(w->step + 1);
        silence(w, -1, a);
        if (kind == K_TRIGGER) w->map.role[role] = GENERIC_NO_AXIS;
        next(w, now);
        return;
    }
    clear_hit(w);
}

/* ---- the pad's input --------------------------------------------------------- */

static int same(const generic_raw *a, const generic_raw *b, int slack)
{
    int i;

    if (a->buttons != b->buttons || a->hat != b->hat || a->keys != b->keys) return 0;
    for (i = 0; i < GENERIC_AXES; i++)
        if ((a->axes & (1u << i)) && off_by(a->axis[i], b->axis[i]) > slack) return 0;
    return 1;
}

static void look(learn_t *w, const generic_raw *raw, long now)
{
    uint32_t pressed = raw->buttons & ~w->rest.buttons;
    int kind = k_steps[w->step].kind, i, moved = 0;

    for (i = 0; i < GENERIC_AXES; i++) {
        int dev;
        if (!(raw->axes & (1u << i))) continue;
        dev = off_by(raw->axis[i], w->rest.axis[i]);
        if (dev > w->hit_dev[i]) {
            w->hit_dev[i] = (uint8_t)dev;
            w->hit_up[i] = raw->axis[i] > w->rest.axis[i];
        }
        if (dev >= PULLED) moved = 1;
    }
    if (kind == K_BUTTON || kind == K_DPAD) moved = 0;          /* a stick that is touched along with it */
    if (kind == K_STICK) pressed = 0;
    w->hit_buttons |= pressed;
    if (kind != K_STICK) {
        w->hit_keys |= raw->keys & ~w->rest.keys;
    }
    if (kind == K_DPAD && raw->hat >= 0 && raw->hat != w->rest.hat && !(raw->hat & 1)) w->hit_hat = raw->hat;
    if (!w->hit_at && (moved || w->hit_buttons || w->hit_keys || w->hit_hat >= 0)) w->hit_at = now;
    if (w->hit_at && now - w->hit_at >= (kind == K_BUTTON || kind == K_DPAD ? T_SETTLE : T_PULL)) decide(w, now);
}

void learn_feed(learn_t *w, const generic_raw *raw, long now)
{
    if (w->state != LEARN_RELEASE && w->state != LEARN_PRESS) return;
    if (!same(raw, &w->last, JITTER)) {
        w->changed_at = now;
        w->last = *raw;
    }
    w->last.axes = raw->axes;
    if (w->state == LEARN_RELEASE) {
        long still = now - w->changed_at;
        int idle = !raw->buttons && raw->hat < 0 && !raw->keys;
        if (w->have_rest ? same(raw, &w->rest, NEAR) && still >= T_REST / 2 : idle && still >= T_REST) {
            if (!w->have_rest) w->rest = *raw;
            w->have_rest = 1;
        } else if (still >= T_STUCK && now - w->asked_at >= T_STUCK) {
            int i;
            w->rest = *raw;                     /* it sends this untouched */
            w->have_rest = 1;
            for (i = 0; i < GENERIC_BUTTONS; i++)       /* so it is no button */
                if ((raw->buttons & (1u << i)) && !w->by_button[i]) w->map.button[i] = 0;
            for (i = 0; i < GENERIC_KEYS; i++)
                if ((raw->keys & (1u << i)) && !w->by_key[i]) w->map.key[i] = 0;
        } else {
            return;
        }
        w->state = LEARN_PRESS;
        clear_hit(w);
        return;
    }
    look(w, raw, now);
}
