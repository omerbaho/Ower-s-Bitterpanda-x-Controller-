/*
 * Keyboard, mouse and wheel settings (see inputs.h). The keyboard/mouse engine, the
 * keys of each game and the GTA VI part are PS5 Control Hub's, see hub/NOTICE.md;
 * gta_layer() and bind_key() follow its kbm_bridge.c and kbm_api.c.
 */

#include "../include/inputs.h"
#include "bluetooth/log.h"
#include "hub/own_libc.h"
#include "hub/kbm_config.h"
#include "hub/kbm_gta6_rawaim.h"
#include "hub/kbm_hidfix.h"
#include "hub/kbm_keys.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OWNERS INPUT_OWNERS
#define MENU   "ps_menu"

static struct {
    int kbm, net, wheel, gta;                   /* switched on */
    int deg, spring, adz;
    int join;                                   /* the wheel goes with a controller */
    int pedal;                                  /* 0 as the game has it, 1 R2/L2, 2 Cross/Square */
} cfg;

static KbmConfig   games;                       /* the keys of each game */
static KbmEngine   engine;
static KbmMouseFmt fmt[OWNERS];
static bool        attached[OWNERS];
static uint8_t     special[OWNERS];             /* F6 to F12 held, a bit each */
static int         asked;
static bool        paused;
static char        dir[96];
static unsigned    revision;                    /* the panel reads the keys again */

static char        title[12];
static bool        title_known, menu, focus_known, native;
static const KbmProfile *now_used;
static KbmResolved found;
static unsigned    ps_seen;

static struct { char profile[KBM_ID_LEN], action[KBM_ID_LEN]; int slot; bool on; uint64_t combo; bool all; } arm;

static bool        stick_mode;                  /* F7 */
static struct {
    int      in_vehicle, in_menu;               /* -1: not known */
    uint32_t vehicle_class;
    int      learned_layer;                     /* chosen before for this kind, or -1 */
    int      lockpick;
} gta = { -1, -1, 0, -1, 0 };
static bool        gta_live, raw_on, aiming;
static int         menu_saved_layer;

static char        words[160];
static bool        has_words;

static void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *f, ...)
{
    va_list a;

    va_start(a, f);
    vsnprintf(words, sizeof(words), f, a);
    va_end(a);
    has_words = true;
}

const char *inputs_say(void)
{
    bool h = has_words;

    has_words = false;
    return h ? words : NULL;
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- which keys count ---------------------------------------------------- */

static void apply(void)
{
    const KbmProfile *p;
    KbmMapping m;

    memset(&found, 0, sizeof(found));
    if (title_known)
        kbm_config_resolve(&games, title, &found);
    p = title_known ? found.p : kbm_config_profile_c(&games, games.default_profile);
    native = title_known && title[0] && found.native;
    if (menu && title[0] && kbm_config_profile_c(&games, MENU))
        p = kbm_config_profile_c(&games, MENU);
    if (!p)
        p = &games.p[0];
    now_used = p;
    kbm_profile_to_mapping(p, &m);
    if (strcmp(p->id, MENU) != 0)
        kbm_config_combos(&games, title_known ? title : NULL, &m);
    m.pointer_sens = games.pointer_sens;
    engine.map = m;
    kbm_set_layer(&engine, engine.layer);
    revision++;
}

static void save_games(void)
{
    static char text[131072];
    char path[128];
    int n = kbm_config_write(&games, text, sizeof(text));
    FILE *f;

    if (n <= 0 || !dir[0])
        return;
    snprintf(path, sizeof(path), "%s/keys.ini", dir);
    if ((f = fopen(path, "w"))) {
        fwrite(text, 1, (size_t)n, f);
        fclose(f);
    }
}

static void save(void)
{
    char path[128];
    FILE *f;

    snprintf(path, sizeof(path), "%s/inputs.txt", dir);
    if (!dir[0] || !(f = fopen(path, "w")))
        return;
    fprintf(f, "kbm=%d\nnet=%d\nwheel=%d\ngta=%d\ndeg=%d\nspring=%d\nadz=%d\njoin=%d\npedal=%d\n",
            cfg.kbm, cfg.net, cfg.wheel, cfg.gta, cfg.deg, cfg.spring, cfg.adz, cfg.join, cfg.pedal);
    fclose(f);
}

static bool set(const char *name, int v)
{
    if (strcmp(name, "kbm") == 0)         cfg.kbm = v != 0;
    else if (strcmp(name, "net") == 0)    cfg.net = v != 0;
    else if (strcmp(name, "wheel") == 0)  cfg.wheel = v != 0;
    else if (strcmp(name, "gta") == 0)    cfg.gta = v != 0;
    else if (strcmp(name, "deg") == 0)    cfg.deg = clamp(v, 90, 1080);
    else if (strcmp(name, "spring") == 0) cfg.spring = clamp(v, 0, 100);
    else if (strcmp(name, "adz") == 0)    cfg.adz = clamp(v, 0, 50);
    else if (strcmp(name, "join") == 0)   cfg.join = v != 0;
    else if (strcmp(name, "pedal") == 0)  cfg.pedal = clamp(v, 0, 2);
    else return false;
    return true;
}

static void gta_file(char out[128]) { snprintf(out, 128, "%s/gta6_vehicles.txt", dir); }

void inputs_load(const char *where)
{
    static char text[131072];
    char line[64], name[16], path[128];
    size_t n;
    int v;
    FILE *f;

    snprintf(dir, sizeof(dir), "%s", where);
    memset(&cfg, 0, sizeof(cfg));
    cfg.deg = 540;
    cfg.spring = 40;
    cfg.adz = 12;
    cfg.join = 1;
    snprintf(path, sizeof(path), "%s/inputs.txt", dir);
    if ((f = fopen(path, "r"))) {
        while (fgets(line, sizeof(line), f))
            if (sscanf(line, "%15[a-z]=%d", name, &v) == 2)
                set(name, v);
        fclose(f);
    }
    kbm_config_defaults(&games);
    snprintf(path, sizeof(path), "%s/keys.ini", dir);
    if ((f = fopen(path, "r"))) {
        n = fread(text, 1, sizeof(text) - 1, f);
        text[n] = 0;
        fclose(f);
        kbm_config_parse(&games, text);
    }
    gta_file(path);
    gta6_rawaim_load_learned(path);
    kbm_init(&engine);
    title[0] = 0;
    title_known = menu = focus_known = false;
    apply();
}

void inputs_shutdown(void)
{
    char path[128];

    gta6_rawaim_shutdown();
    gta_file(path);
    gta6_rawaim_save_learned_if_dirty(path);
}

/* A game that reads the keyboard by itself cannot see one that is not the PS5's. */
static bool far_ones(void)
{
    for (int i = INPUT_NET; i < OWNERS; i++)
        if (attached[i])
            return true;
    return false;
}

bool inputs_cable_on(void) { return cfg.kbm && !native; }
bool inputs_bt_on(void)    { return cfg.kbm; }
bool inputs_kbm_on(void)   { return cfg.kbm && (!native || far_ones()); }
bool inputs_net_on(void)   { return cfg.kbm && cfg.net; }
bool inputs_wheel_on(void) { return cfg.wheel; }
bool inputs_watch(void)    { return cfg.kbm || (cfg.wheel && cfg.gta); }

int inputs_asked(void)
{
    int a = asked;

    asked = 0;
    return a;
}

bool inputs_paused(void)          { return paused; }
void inputs_set_paused(bool p)    { paused = p; kbm_reset_motion(&engine); }

void inputs_wheel_cfg(KbmWheelCfg *w, int *spring)
{
    memset(w, 0, sizeof(*w));
    w->deg_car = cfg.deg;
    w->deg_bike = cfg.deg < 180 ? cfg.deg : 180;
    w->deg_air = cfg.deg < 360 ? cfg.deg : 360;
    w->adz = cfg.adz;
    w->pedal_adz = 5;
    w->shifter_reverse = 1;
    *spring = cfg.spring;
}

/* ---- the game ------------------------------------------------------------ */

static void set_menu(bool on)
{
    if (menu == on)
        return;
    if (on)
        menu_saved_layer = engine.layer;
    menu = on;
    kbm_reset_motion(&engine);
    apply();
    if (!on)
        kbm_set_layer(&engine, menu_saved_layer);
}

void inputs_game(const char *t, int focus)
{
    bool known = t != NULL;

    if (known != title_known || (known && strcmp(t, title) != 0)) {
        snprintf(title, sizeof(title), "%s", known ? t : "");
        title_known = known;
        menu = false;
        stick_mode = false;
        engine.pointer_mode = 0;
        kbm_set_layer(&engine, KBM_LAYER_FOOT);
        apply();
        log_line("game: %s %s, keys %s", title[0] ? title : known ? "none" : "?", found.info.name ? found.info.name : "",
                 now_used->id);
        if (cfg.kbm && title[0] && !native && found.info.like && strcmp(found.source, "game") == 0)
            say("%s: %s tuşları seçildi", found.info.name, now_used->name);
        else if (cfg.kbm && title[0] && !native && now_used->kind == 0)
            say("%s tuşları seçildi", now_used->name);
    }
    focus_known = focus >= 0;
    if (focus_known && title[0]) {
        set_menu(!focus);
        if (focus)
            engine.pointer_mode = 0;
    }
}

/* On foot or in what vehicle, as the game says. Paused, on the map and in F7's
 * stick mode the keys are those on foot. In a vehicle: what was chosen for its
 * kind before, else a car; the mode key still changes it, and that is kept. */
static void gta_layer(void)
{
    static int was_in = -1, vehicle = KBM_LAYER_VEHICLE;
    static bool was_forced;
    static uint32_t was_class;
    bool in = gta.in_vehicle == 1, forced = gta.in_menu == 1 || stick_mode || gta.lockpick;
    int want = KBM_LAYER_FOOT;

    if (!gta_live || menu || gta.in_vehicle < 0 || !engine.map.has_layers) {
        engine.auto_layer = 0;
        engine.in_vehicle = 0;
        was_in = -1;
        return;
    }
    engine.auto_layer = 1;
    engine.in_vehicle = in && !forced;
    if (in && !forced) {
        if (was_in != 1 || gta.vehicle_class != was_class) {
            int l = gta.learned_layer;
            vehicle = l == KBM_LAYER_FOOT ? l :
                      l >= KBM_LAYER_VEHICLE && l != KBM_LAYER_BOTH && (engine.map.layers & KBM_LAYER_BIT(l)) ? l :
                      KBM_LAYER_VEHICLE;
        } else if (!was_forced) {
            vehicle = engine.layer;
        }
        want = vehicle;
    }
    if (engine.layer != want)
        kbm_set_layer(&engine, want);
    was_in = gta.in_vehicle;
    was_class = gta.vehicle_class;
    was_forced = forced;
}

/* What the panel says about it. */
static const char *gta_state(void)
{
    if (!gta_live)
        return "off";
    if (gta6_rawaim_status())
        return raw_on ? "active" : "attached";
    return gta6_rawaim_problem() == 1 ? "unsupported" : gta6_rawaim_problem() ? "blocked" : "waiting";
}

static void gta_step(uint64_t now_us, uint32_t buttons, bool keys)
{
    static const char *told = "";
    static uint64_t save_us;
    static bool picking;
    bool is = cfg.gta && title_known && gta6_is_title(title);
    int hold;

    if (!is && !gta_live)
        return;
    gta6_rawaim_poll(now_us * 1000, is);
    gta6_rawaim_minigame(&gta.lockpick, &hold);
    /* L1 is the weapon wheel, and left on the D-pad the radio's: the stick chooses there. */
    raw_on = gta6_rawaim_update_active(is && keys && !paused && !menu, engine.pointer_mode, engine.map.mouse_dpad,
                                       engine.calib_active, (buttons & (KBM_BTN_L1 | KBM_BTN_LEFT)) != 0,
                                       stick_mode || gta.lockpick) != 0;
    aiming = (buttons & KBM_BTN_L2) != 0;
    if (!gta6_rawaim_auto_state(&gta.in_vehicle, &gta.in_menu))
        gta.in_vehicle = gta.in_menu = -1;
    gta6_rawaim_vehicle_info(&gta.vehicle_class, &gta.learned_layer);
    gta_live = is;
    if (gta.lockpick && !picking)
        say("Kilit açma: fare çubuk oldu");
    picking = gta.lockpick;
    gta_layer();
    const char *state = gta_state();
    if (is && strcmp(state, told) != 0 && strcmp(state, "waiting") != 0 && strcmp(state, "active") != 0) {
        if (state[0] != 'a' || strcmp(told, "attached") != 0)
            say("%s", state[0] == 'a' ? "GTA VI: fare kamerayı doğrudan çeviriyor" :
                      state[0] == 'b' ? "GTA VI: başka bir yama yer bırakmadı, 1:1 fare kapalı" :
                      "GTA VI: bu oyun sürümünde 1:1 fare yok, tuşlar çalışır");
        told = state;
    }
    if (now_us > save_us) {
        char path[128];
        save_us = now_us + 5000000;
        gta_file(path);
        gta6_rawaim_save_learned_if_dirty(path);
    }
}

void inputs_idle(uint64_t now_us) { gta_step(now_us, 0, false); }

bool inputs_wheel_joins(void) { return cfg.join; }
bool inputs_in_menu(void)     { return focus_known && title[0] && menu; }

int inputs_drive_known(void)
{
    if (!gta_live || gta.in_vehicle < 0)
        return -1;
    return gta.in_vehicle && gta.in_menu <= 0;
}

void inputs_driving(bool on)
{
    static bool was;

    if (on == was)
        return;
    was = on;
    if (engine.auto_layer || !(engine.map.layers & KBM_LAYER_BIT(KBM_LAYER_VEHICLE)))
        return;
    kbm_set_layer(&engine, on ? KBM_LAYER_VEHICLE : KBM_LAYER_FOOT);
}

/* What the game's own keys say about driving, or R2 and L2 where they do not. */
static uint32_t pedal_button(const char *const ids[2], uint32_t otherwise)
{
    const KbmProfile *p = found.p;

    if (cfg.pedal == 1 || !title_known || !title[0] || !p || p->kind != 0)
        return otherwise;
    for (int i = 0; i < p->n; i++)
        for (int k = 0; k < 2; k++)
            if (p->a[i].layer == KBM_LAYER_VEHICLE && strcmp(p->a[i].id, ids[k]) == 0) {
                uint32_t b = (uint32_t)p->a[i].out & (KBM_BTN_CROSS | KBM_BTN_CIRCLE | KBM_BTN_SQUARE | KBM_BTN_TRIANGLE |
                                                      KBM_BTN_L1 | KBM_BTN_R1 | KBM_BTN_L2 | KBM_BTN_R2);
                return b ? b : otherwise;
            }
    return otherwise;
}

static void press(NormalizedInput *in, uint32_t b)
{
    in->cross |= !!(b & KBM_BTN_CROSS);
    in->circle |= !!(b & KBM_BTN_CIRCLE);
    in->square |= !!(b & KBM_BTN_SQUARE);
    in->triangle |= !!(b & KBM_BTN_TRIANGLE);
    in->l1 |= !!(b & KBM_BTN_L1);
    in->r1 |= !!(b & KBM_BTN_R1);
}

void inputs_pedals(NormalizedInput *in)
{
    static const char *const gas_ids[2] = { "veh_accel", "accelerate" }, *const brake_ids[2] = { "veh_brake", "brake" };
    uint32_t gas = cfg.pedal == 2 ? KBM_BTN_CROSS : pedal_button(gas_ids, KBM_BTN_R2);
    uint32_t brake = cfg.pedal == 2 ? KBM_BTN_SQUARE : pedal_button(brake_ids, KBM_BTN_L2);
    uint8_t g = in->r2_analog, b = in->l2_analog;

    if (gas == KBM_BTN_R2 && brake == KBM_BTN_L2)
        return;
    in->r2_analog = gas & KBM_BTN_R2 ? g : brake & KBM_BTN_R2 ? b : 0;
    in->l2_analog = brake & KBM_BTN_L2 ? b : gas & KBM_BTN_L2 ? g : 0;
    if (g > 70)
        press(in, gas);
    if (b > 70)
        press(in, brake);
}

int inputs_vehicle(bool *axes)
{
    *axes = true;
    if (!gta_live || gta.in_vehicle < 0)
        return KBM_LAYER_VEHICLE;
    if (gta.in_vehicle == 0)
        *axes = false;
    return gta.learned_layer == KBM_LAYER_BIKE || gta.learned_layer == KBM_LAYER_AIR ? gta.learned_layer
                                                                                    : KBM_LAYER_VEHICLE;
}

/* ---- the panel ----------------------------------------------------------- */

static void disarm(void)
{
    arm.on = false;
    arm.combo = 0;
    kbm_capture_cancel(&engine);
    engine.captured = -1;
}

/* "this": the keys of the game that runs. If they are not its own (a similar game's,
 * a genre's) it gets a copy first, when they are about to change: what is changed for
 * Ghost of Yotei must not change Ghost of Tsushima. Any other name is that set itself. */
static const char *named(const char *profile, bool change)
{
    const KbmProfile *p;

    if (strcmp(profile, "this") != 0)
        return profile;
    if (!title_known || !title[0] || !found.p)
        return now_used ? now_used->id : "";
    if (!change || found.native || found.p->own[0] || (strcmp(found.source, "game") == 0 && !found.info.like))
        return found.p->id;
    p = kbm_config_own(&games, title, found.p->id);
    return p ? p->id : found.p->id;
}

/* A key does one thing on foot, and may do another in a vehicle. */
static bool bind_key(const char *profile, const char *action, int slot, uint8_t code)
{
    KbmProfile *p = kbm_config_profile(&games, profile);
    KbmAction *a = kbm_profile_action(p, action);

    if (!a || slot < 0 || slot > 1 || kbm_key_reserved(code))
        return false;
    for (int i = 0; code && i < p->n; i++)
        for (int s = 0; s < 2; s++) {
            int la = a->layer, lb = p->a[i].layer;
            bool fight = la == lb || (la == KBM_LAYER_BOTH && lb == KBM_LAYER_FOOT) ||
                         (lb == KBM_LAYER_BOTH && la == KBM_LAYER_FOOT);
            if (fight && p->a[i].key[s] == code)
                p->a[i].key[s] = 0;
        }
    a->key[slot] = code;
    return true;
}

static bool changed(void)
{
    apply();
    save_games();
    return true;
}

/* "combo=game.L3-R3": the next key presses these together. "uncombo=PPSA01234.V" */
static bool combo_command(const char *arg, bool take)
{
    char where[12], rest[64];
    uint64_t out, buttons = 0;
    int key;

    if (sscanf(arg, "%11[A-Za-z0-9].%63[A-Z0-9_-]", where, rest) != 2)
        return false;
    disarm();
    if (take) {
        key = kbm_key_from_name(rest);
        return key > 0 && kbm_config_set_combo(&games, strcmp(where, "all") == 0 ? "" : where, (uint8_t)key, 0) == 0 && changed();
    }
    for (char *c = rest; *c; c++)
        if (*c == '-')
            *c = '+';
    out = kbm_out_parse(rest);
    for (uint64_t b = out; b; b &= b - 1)
        buttons++;
    if (buttons < 2 || buttons > 4 || out >> 32 || !inputs_devices() || (strcmp(where, "all") != 0 && !title[0]))
        return false;
    arm.combo = out;
    arm.all = strcmp(where, "all") == 0;
    arm.on = true;
    kbm_capture_arm(&engine);
    return true;
}

bool inputs_command(const char *arg)
{
    char name[16], profile[KBM_ID_LEN], what[KBM_ID_LEN];
    int v;

    if (strncmp(arg, "combo=", 6) == 0)
        return combo_command(arg + 6, false);
    if (strncmp(arg, "uncombo=", 8) == 0)
        return combo_command(arg + 8, true);

    if (sscanf(arg, "%15[a-z]=%23[a-z0-9_].%23[a-z0-9_].%d", name, profile, what, &v) == 4) {
        KbmProfile *p = kbm_config_profile(&games, named(profile, false));

        if (!p)
            return false;
        if (strcmp(name, "bind") == 0) {        /* the next key goes there */
            if (!kbm_profile_action(p, what) || v < 0 || v > 1 || !inputs_devices())
                return false;
            snprintf(arm.profile, sizeof(arm.profile), "%s", profile);
            snprintf(arm.action, sizeof(arm.action), "%s", what);
            arm.slot = v;
            arm.combo = 0;
            arm.on = true;
            kbm_capture_arm(&engine);
            return true;
        }
        if (strcmp(name, "unbind") == 0) {
            disarm();
            return kbm_profile_action(p, what) && bind_key(named(profile, true), what, v, 0) && changed();
        }
        if (strcmp(name, "tune") == 0) {
            p = kbm_config_profile(&games, named(profile, true));
            if (strcmp(what, "sens") == 0)          p->sens = v;
            else if (strcmp(what, "deadzone") == 0) p->deadzone = v;
            else if (strcmp(what, "invert") == 0)   p->invert_y = v;
            else if (strcmp(what, "ads") == 0)      p->ads_pct = v;
            else return false;
            kbm_profile_clamp(p);
            return changed();
        }
        return false;
    }
    /* "use=ID": for the game that runs; "auto", "native" or a profile. "restore=ID": its keys as they came. */
    if (sscanf(arg, "%15[a-z]=%23[a-z_0-9]", name, profile) != 2)
        return false;
    if (strcmp(name, "use") == 0)
        return title[0] && kbm_config_set_title(&games, title, profile) == 0 && changed();
    if (strcmp(name, "restore") == 0) {
        disarm();
        return (kbm_config_own_drop(&games, profile) == 0 || kbm_profile_reset(&games, profile) == 0) && changed();
    }
    v = atoi(profile);
    if (strcmp(name, "reconnect") == 0 || strcmp(name, "pause") == 0) {
        asked |= name[0] == 'r' ? INPUT_RECONNECT : INPUT_PAUSE;
        return true;
    }
    if (strcmp(name, "cancel") == 0) {
        disarm();
        return true;
    }
    if (strcmp(name, "layer") == 0) {           /* by hand, where the game does not tell */
        kbm_set_layer(&engine, v);
        return true;
    }
    if (profile[0] < '0' || profile[0] > '9' || !set(name, v))
        return false;
    save();
    return true;
}

size_t inputs_state(char *out, size_t max)
{
    KbmJson j;

    kbm_json_init(&j, out, max);
    kbm_json_fmt(&j, ",\"inputs\":{\"kbm\":%d,\"net\":%d,\"pc\":%d,\"wheel\":%d,\"gta\":%d,\"deg\":%d,\"spring\":%d,"
                 "\"adz\":%d,\"join\":%d,\"pedal\":%d,\"paused\":%d,\"devices\":%d,\"rev\":%u,\"known\":%d,\"menu\":%d,\"native\":%d,\"hint\":%d,"
                 "\"layer\":%d,\"layers\":%u,\"auto\":%d,\"stick\":%d,\"pointer\":%d", cfg.kbm, cfg.net, attached[INPUT_NET], cfg.wheel, cfg.gta, cfg.deg,
                 cfg.spring, cfg.adz, cfg.join, cfg.pedal, paused, inputs_devices(), revision, title_known, menu, native && !far_ones(),
                 found.native_suggested, engine.layer, engine.map.layers, engine.auto_layer, stick_mode, engine.pointer_mode);
    kbm_json_raw(&j, ",\"title\":");
    kbm_json_str(&j, title);
    kbm_json_raw(&j, ",\"game\":");
    kbm_json_str(&j, title[0] && found.info.name ? found.info.name : "");
    kbm_json_raw(&j, ",\"use\":");
    const char *rule = title[0] ? kbm_config_title_target(&games, title) : NULL;
    kbm_json_str(&j, rule ? rule : "auto");
    kbm_json_raw(&j, ",\"keys\":");
    kbm_json_str(&j, now_used ? now_used->id : "");
    kbm_json_raw(&j, ",\"set\":");                        /* the game's, also while the PS5's menu is in front */
    kbm_json_str(&j, title_known && found.p ? found.p->id : now_used ? now_used->id : "");
    kbm_json_raw(&j, ",\"from\":");                       /* why these keys: see kbm_config_resolve() */
    kbm_json_str(&j, !title[0] ? "" : found.p && found.p->own[0] ? "own" :
                     found.info.like && strcmp(found.source, "game") == 0 ? "like" : found.source ? found.source : "");
    kbm_json_raw(&j, ",\"gtaState\":");
    kbm_json_str(&j, gta_state());
    kbm_json_raw(&j, ",\"gtaVer\":");
    kbm_json_str(&j, gta6_rawaim_version());
    kbm_json_raw(&j, ",\"arm\":");
    char at[2 * KBM_ID_LEN + 4] = "";
    if (arm.on && arm.combo)
        snprintf(at, sizeof(at), "combo");
    else if (arm.on)
        snprintf(at, sizeof(at), "%s.%s.%d", arm.profile, arm.action, arm.slot);
    kbm_json_str(&j, at);
    kbm_json_raw(&j, "}");
    return j.overflow ? 0 : j.len;
}

size_t inputs_read(const char *what, const char *arg, char *out, size_t max)
{
    if (strcmp(what, "profile") == 0 && strncmp(arg, "id=", 3) == 0) {
        int n = kbm_profile_json(kbm_config_profile_c(&games, arg + 3), out, max);
        return n > 0 ? (size_t)n : 0;
    }
    if (strcmp(what, "combos") == 0) {
        KbmJson j;
        char d[128];
        KbmTitleInfo t;
        kbm_json_init(&j, out, max);
        kbm_json_raw(&j, "[");
        for (int i = 0; i < games.n_combos; i++) {
            const KbmCombo *q = &games.combos[i];
            kbm_title_lookup(q->tid, &t);
            kbm_json_raw(&j, i ? ",[" : "[");
            kbm_json_str(&j, q->tid);
            kbm_json_raw(&j, ",");
            kbm_json_str(&j, t.name[0] ? t.name : q->tid);
            kbm_json_raw(&j, ",");
            kbm_json_str(&j, kbm_out_describe(q->out, d, sizeof(d)));
            kbm_json_raw(&j, ",");
            kbm_json_str(&j, kbm_key_name(q->key));
            kbm_json_raw(&j, "]");
        }
        kbm_json_raw(&j, "]");
        return j.overflow ? 0 : j.len;
    }
    if (strcmp(what, "profiles") == 0) {
        KbmJson j;
        kbm_json_init(&j, out, max);
        for (int i = 0; i < games.n_profiles; i++) {
            const KbmProfile *p = &games.p[i];
            kbm_json_raw(&j, i ? ",[" : "[[");
            kbm_json_str(&j, p->id);
            kbm_json_raw(&j, ",");
            kbm_json_str(&j, p->name);
            kbm_json_raw(&j, ",");
            kbm_json_str(&j, p->name_en);
            kbm_json_fmt(&j, ",%d]", p->kind);
        }
        kbm_json_raw(&j, "]");
        return j.overflow ? 0 : j.len;
    }
    return 0;
}

/* ---- devices ------------------------------------------------------------- */

int inputs_devices(void)
{
    int n = 0;

    for (int i = 0; i < OWNERS; i++)
        n += attached[i];
    return n;
}

void inputs_attach(int o, uint16_t vid, uint16_t pid)
{
    if (o < 0 || o >= OWNERS)
        return;
    kbm_mouse_fmt_init(&fmt[o], vid, pid);
    if (o >= INPUT_NET) {                       /* always 16-bit, see netinput.c and kbm_hid.c */
        fmt[o].mode = KBM_MFMT_HID16;
        fmt[o].known = 1;
    }
    attached[o] = true;
    special[o] = 0;
}

void inputs_detach(int o)
{
    if (o < 0 || o >= OWNERS)
        return;
    attached[o] = false;
    kbm_disconnect(&engine, o);
    if (!inputs_devices())
        disarm();
}

void inputs_release_far(void)
{
    for (int i = INPUT_NET; i < OWNERS; i++)
        kbm_disconnect(&engine, i);
}

/* After every report. */
static void follow(int layer_before)
{
    int k = engine.captured;

    if (engine.layer != layer_before && engine.auto_layer && engine.in_vehicle && gta.vehicle_class)
        gta6_rawaim_learn_layer(engine.layer);
    if (engine.ps_presses != ps_seen) {
        ps_seen = engine.ps_presses;
        if (title[0] && !focus_known)
            set_menu(!menu);
    }
    if (k < 0)
        return;
    engine.captured = -1;
    if (!arm.on)
        return;
    arm.on = false;
    if (arm.combo) {
        if (kbm_config_set_combo(&games, arm.all ? "" : title, (uint8_t)k, arm.combo) != 0)
            say(kbm_key_reserved((uint8_t)k) ? "Bu tuş programın kendi tuşu, başka bir tuş seç" : "Yer kalmadı, önce birini sil");
        arm.combo = 0;
    } else if (kbm_key_reserved((uint8_t)k) || !bind_key(named(arm.profile, true), arm.action, arm.slot, (uint8_t)k))
        say("Bu tuş programın kendi tuşu, başka bir tuş seç");
    changed();
}

static void own_keys(uint8_t fresh, uint64_t t_ns)
{
    if (fresh & 1 << 0)                         /* F6 */
        asked |= INPUT_PAUSE;
    if (fresh & 1 << 1) {                       /* F7 */
        stick_mode = !stick_mode && gta6_is_title(title);
        kbm_reset_motion(&engine);
        if (gta6_is_title(title))
            say(stick_mode ? "Çubuk modu açık: mini oyunlar için. Kapatmak için F7" : "Çubuk modu kapalı");
    }
    if (fresh & 1 << 2)                         /* F8 */
        asked |= INPUT_RECONNECT;
    if (fresh & 1 << 3) {                       /* F9 */
        engine.pointer_mode = !engine.pointer_mode;
        kbm_reset_motion(&engine);
        say(engine.pointer_mode ? "Fare imleç oldu. Kapatmak için F9" : "Fare yeniden kamera");
    }
    if (fresh & 1 << 4 && title[0] && !menu) {  /* F10 */
        engine.pointer_mode = 0;
        kbm_calib_start(&engine, t_ns);
        say("Kamera yavaşça dönecek. Kıpırdadığı an tıkla. Esc vazgeçer");
    }
}

static uint64_t last_frame_us;

void inputs_keyboard(int o, const uint8_t *r, int len, bool has_mouse)
{
    uint8_t now = 0, own[8];
    int layer = engine.layer;

    if (o < 0 || o >= OWNERS || len < 0 || kbm_keyboard_ignore((size_t)len, has_mouse))
        return;
    /* F6 to F10 and F12 are this program's own and never a button. */
    memcpy(own, r, sizeof(own));
    for (int i = 2; i < 8; i++)
        if (r[i] >= KBM_KEY_F6 && r[i] <= KBM_KEY_F12) {
            now |= (uint8_t)(1 << (r[i] - KBM_KEY_F6));
            own[i] = 0;
        }
    uint8_t fresh = now & (uint8_t)~special[o];
    special[o] = now;
    if (fresh & 1 << 6) {                       /* F12: back to the PS5 */
        cfg.kbm = 0;
        save();
        return;
    }
    own_keys(fresh, last_frame_us * 1000);
    kbm_keyboard(&engine, o, own, sizeof(own));
    follow(layer);
}

void inputs_mouse(int o, const uint8_t *r, int len, uint64_t now_us)
{
    uint8_t fixed[4];
    int layer = engine.layer;

    if (o < 0 || o >= OWNERS || len < 3)
        return;
    if (kbm_mouse_fix(&fmt[o], r, (size_t)len, fixed, NULL)) {
        r = fixed;
        len = sizeof(fixed);
    }
    if (kbm_mouse(&engine, o, r, (size_t)len, now_us * 1000) && raw_on)
        gta6_rawaim_feed((int8_t)r[1], (int8_t)r[2], engine.map.sens, engine.map.yratio, engine.map.ads_pct,
                  engine.map.invert_y, aiming);
    follow(layer);
}

/* F10 is done: how far the stick had to go for the game to notice. */
static void measured(void)
{
    int v = engine.calib_result;
    KbmProfile *p;

    if (v == -1)
        return;
    engine.calib_result = -1;
    if (v < 0) {
        say(v == -2 ? "Ölçüm iptal edildi" : "Tıklama gelmedi, ölü bölge değişmedi");
        return;
    }
    if (now_used && (p = kbm_config_profile(&games, menu ? now_used->id : named("this", true)))) {
        p->deadzone = v;
        kbm_profile_clamp(p);
        changed();
        say("Ölü bölge %d olarak ayarlandı", p->deadzone);
    }
}

bool inputs_frame(uint64_t now_us, NormalizedInput *out)
{
    KbmFrame f;
    bool any = false;

    last_frame_us = now_us;
    kbm_frame(&engine, now_us * 1000, &f);
    measured();
    if (raw_on)
        f.rx = f.ry = 128;                      /* the mouse turns the camera itself */
    if (engine.pointer_mode && (f.buttons & KBM_BTN_PS))
        engine.pointer_mode = 0;
    gta_step(now_us, f.buttons, true);
    memset(out, 0, sizeof(*out));
    out->cross = !!(f.buttons & KBM_BTN_CROSS);
    out->circle = !!(f.buttons & KBM_BTN_CIRCLE);
    out->square = !!(f.buttons & KBM_BTN_SQUARE);
    out->triangle = !!(f.buttons & KBM_BTN_TRIANGLE);
    out->l1 = !!(f.buttons & KBM_BTN_L1);
    out->r1 = !!(f.buttons & KBM_BTN_R1);
    out->l3 = !!(f.buttons & KBM_BTN_L3);
    out->r3 = !!(f.buttons & KBM_BTN_R3);
    out->dpad_up = !!(f.buttons & KBM_BTN_UP);
    out->dpad_down = !!(f.buttons & KBM_BTN_DOWN);
    out->dpad_left = !!(f.buttons & KBM_BTN_LEFT);
    out->dpad_right = !!(f.buttons & KBM_BTN_RIGHT);
    out->options = !!(f.buttons & KBM_BTN_OPTIONS);
    out->create = !!(f.buttons & KBM_BTN_CREATE);
    out->ps_button = !!(f.buttons & KBM_BTN_PS);
    out->touchpad = !!(f.buttons & KBM_BTN_TOUCH);
    out->left_stick_x = f.lx;
    out->left_stick_y = f.ly;
    out->right_stick_x = f.rx;
    out->right_stick_y = f.ry;
    out->l2_analog = f.l2;
    out->r2_analog = f.r2;
    out->timestamp_us = now_us;
    for (int k = 0; k < 256; k++)
        any |= kbm_is_down(&engine, (uint8_t)k);
    return any;
}
