/* See wheel_hid.h. */
#include "../../include/controllers/wheel_hid.h"
#include "../bluetooth/hid_layout.h"

#include <stdio.h>
#include <string.h>

/* ---- what is known ------------------------------------------------------- */

/* Usages of the desktop and simulation pages. */
#define X   0x10030u
#define Y   0x10031u
#define Z   0x10032u
#define RX  0x10033u
#define RY  0x10034u
#define RZ  0x10035u
#define SL  0x10036u
#define ACC 0x200C4u
#define BRK 0x200C5u
#define CLU 0x200C6u
#define STE 0x200C8u

enum { L_DESC, L_G25, L_G27, L_DFGT, L_DFP, L_DF, L_MOMO, L_FFGP, L_TM, L_TM_ADV, L_T248 };
/* Pedals: from the descriptor by usage; PRESS_LOW: they read their most when let go of. */
enum { P_GUESS, P_LOW, P_HIGH };
enum { B_PLAIN, B_XBOX, B_FANATEC, B_TM };

typedef struct {
    uint16_t vid, pid;
    const char *name;
    uint16_t deg;
    uint8_t  layout, buttons, pedals;
    uint8_t  ffb;
    uint32_t gas, brake, clutch;        /* 0: guessed */
} Known;

#define LOGI 0x046D
#define TM   0x044F
#define FAN  0x0EB7
#define MOZA 0x346E

static const Known k_known[] = {
    { LOGI, 0xC299, "Logitech G25", 900, L_G25, B_PLAIN, P_LOW, KBM_FFB_LOGI, 0, 0, 0 },
    { LOGI, 0xC29B, "Logitech G27", 900, L_G27, B_PLAIN, P_LOW, KBM_FFB_LOGI, 0, 0, 0 },
    { LOGI, 0xC29A, "Logitech Driving Force GT", 900, L_DFGT, B_PLAIN, P_LOW, KBM_FFB_LOGI, 0, 0, 0 },
    { LOGI, 0xC298, "Logitech Driving Force Pro", 900, L_DFP, B_PLAIN, P_LOW, WHEEL_FFB_DFP, 0, 0, 0 },
    { LOGI, 0xC294, "Logitech Driving Force", 270, L_DF, B_PLAIN, P_LOW, WHEEL_FFB_LOGI_FIX, 0, 0, 0 },
    { LOGI, 0xC295, "Logitech MOMO Force", 270, L_MOMO, B_PLAIN, P_LOW, WHEEL_FFB_LOGI_FIX, 0, 0, 0 },
    { LOGI, 0xCA03, "Logitech MOMO Racing", 270, L_MOMO, B_PLAIN, P_LOW, WHEEL_FFB_LOGI_FIX, 0, 0, 0 },
    { LOGI, 0xC293, "Logitech Formula Force GP", 180, L_FFGP, B_PLAIN, P_LOW, KBM_FFB_NONE, 0, 0, 0 },
    { LOGI, 0xC262, "Logitech G920", 900, L_DESC, B_XBOX, P_LOW, KBM_FFB_NONE, Y, Z, RZ },
    { LOGI, 0xC26E, "Logitech G923 (Xbox)", 900, L_DESC, B_XBOX, P_LOW, KBM_FFB_NONE, Y, Z, RZ },
    { LOGI, 0xC268, "Logitech PRO", 1080, L_DESC, B_PLAIN, P_HIGH, KBM_FFB_NONE, RX, RY, RZ },
    { LOGI, 0xC272, "Logitech PRO (Xbox)", 1080, L_DESC, B_XBOX, P_HIGH, KBM_FFB_NONE, RX, RY, RZ },

    { TM, 0xB66E, "Thrustmaster T300 RS", 1080, L_TM, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB66F, "Thrustmaster T300 RS", 1080, L_TM_ADV, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB669, "Thrustmaster TX", 900, L_TM, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB689, "Thrustmaster TS-PC Racer", 1080, L_TM, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB692, "Thrustmaster TS-XW Racer", 1080, L_TM, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB696, "Thrustmaster T248 / T128", 900, L_T248, B_TM, P_LOW, WHEEL_FFB_TM_PC, 0, 0, 0 },
    { TM, 0xB677, "Thrustmaster T150", 1080, L_DESC, B_TM, P_LOW, WHEEL_FFB_T150, RZ, Y, SL },
    { TM, 0xB67F, "Thrustmaster TMX", 900, L_DESC, B_TM, P_LOW, WHEEL_FFB_T150, RZ, Y, SL },
    { TM, 0xB65E, "Thrustmaster T500 RS", 1080, L_DESC, B_TM, P_LOW, KBM_FFB_NONE, Z, RZ, Y },
    { TM, 0xB668, "Thrustmaster T80", 240, L_DESC, B_TM, P_LOW, KBM_FFB_NONE, Z, RZ, Y },
    { TM, 0xB66A, "Thrustmaster T80", 240, L_DESC, B_TM, P_LOW, KBM_FFB_NONE, Y, Z, 0 },

    { FAN, 0x0001, "Fanatec ClubSport V2", 900, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0004, "Fanatec ClubSport V2.5", 900, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0005, "Fanatec CSL Elite (PS4)", 1080, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0006, "Fanatec Podium DD1", 1080, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0007, "Fanatec Podium DD2", 1080, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0011, "Fanatec CSR Elite", 900, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0020, "Fanatec CSL DD / GT DD Pro", 1080, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0197, "Fanatec Porsche 911", 900, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x038E, "Fanatec ClubSport V1", 900, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { FAN, 0x0E03, "Fanatec CSL Elite", 1080, L_DESC, B_FANATEC, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },

    /* From here on nobody has written down which pedal is which: supposed. */
    { MOZA, 0x0000, "Moza R16 / R21", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0010, "Moza R16 / R21", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0002, "Moza R9", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0012, "Moza R9", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0004, "Moza R5", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0014, "Moza R5", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0005, "Moza R3", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0015, "Moza R3", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0006, "Moza R12", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { MOZA, 0x0016, "Moza R12", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x0483, 0x0522, "Simagic Alpha / M10", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x3670, 0x0500, "Simagic EVO Sport", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x3670, 0x0501, "Simagic EVO", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x3670, 0x0502, "Simagic EVO Pro", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x0483, 0xA355, "VRS DirectForce Pro", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x3416, 0x0301, "Cammus C5", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { 0x3416, 0x0302, "Cammus C12", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
    { 0x2433, 0xF300, "Asetek Invicta", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x2433, 0xF301, "Asetek Forte", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x2433, 0xF303, "Asetek La Prima", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x2433, 0xF306, "Asetek Tony Kanaan", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x16D0, 0x0D5A, "Simucube 1", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x16D0, 0x0D5F, "Simucube 2 Ultimate", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x16D0, 0x0D60, "Simucube 2 Pro", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x16D0, 0x0D61, "Simucube 2 Sport", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x1209, 0xFFB0, "OpenFFBoard", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x1FC9, 0x804C, "AccuForce Pro", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x045B, 0x59D7, "FFBeast", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x10F5, 0x7077, "Turtle Beach VelocityOne Race", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x3245, "PXN V10", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x1212, "PXN V12", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x1112, "PXN V12 Lite", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x1211, "PXN V12 Lite", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x2141, "Lite Star GT987", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x11FF, 0x0511, "PXN V900", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x0079, 0x1864, "PXN V900", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x36E6, 0x400F, "PXN VD6", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, 0, 0, 0 },
    { 0x2F24, 0x010D, "FlashFire 900R", 900, L_DESC, B_PLAIN, P_GUESS, KBM_FFB_NONE, Z, RZ, Y },
};

static const Known *known(uint16_t vid, uint16_t pid)
{
    for (size_t i = 0; i < sizeof(k_known) / sizeof(k_known[0]); i++)
        if (k_known[i].vid == vid && k_known[i].pid == pid)
            return &k_known[i];
    return NULL;
}

const char *wheel_hid_name(uint16_t vid, uint16_t pid)
{
    const Known *k = known(vid, pid);

    return k ? k->name : NULL;
}

/* ---- the layouts --------------------------------------------------------- */

static int add_axis(WheelHid *w, uint32_t usage, int off, int size, uint8_t rid, int32_t min, int32_t max)
{
    if (w->n_axes == WHEEL_AXES || size < 2)
        return -1;
    w->axis[w->n_axes] = (WheelField){ (uint16_t)off, (uint8_t)size, rid, min, max, usage };
    return w->n_axes++;
}

static void add_buttons(WheelHid *w, int off, uint8_t rid, const uint8_t *does, int n)
{
    for (int i = 0; i < n && w->n_btn < WHEEL_BUTTONS; i++) {
        w->btn[w->n_btn] = (WheelField){ (uint16_t)(off + i), 1, rid, 0, 1, 0x90001u + (uint32_t)w->n_btn };
        w->does[w->n_btn++] = does ? does[i] : WB_NONE;
    }
}

static void set_role(WheelHid *w, int role, int axis, int pedals)
{
    w->role[role].axis = (int8_t)axis;
    w->role[role].rest = role != WR_STEER && pedals != P_HIGH ? 255 : 0;
    w->role[role].full = (uint8_t)(255 - w->role[role].rest);
    w->role[role].guess = role != WR_STEER && pedals == P_GUESS;
}

#define G(n) (WB_GEAR + (n))

static void fixed_layout(WheelHid *w, int kind)
{
    static const uint8_t old[] = { WB_CROSS, WB_SQUARE, WB_CIRCLE, WB_TRIANGLE, WB_R1, WB_L1, WB_R2, WB_L2,
                                   WB_CREATE, WB_OPTIONS, WB_R3, WB_L3 };
    static const uint8_t gears[] = { G(1), G(2), G(3), G(4), G(5), G(6) };
    static const uint8_t g25_r[] = { G(7) };
    static const uint8_t g27_red[] = { WB_R2, WB_NONE, WB_L2, WB_NONE };
    static const uint8_t dfgt[] = { WB_R1, WB_L1, WB_NONE, WB_NONE, WB_NONE, WB_NONE, WB_NONE, WB_L3, WB_PS };
    static const uint8_t stick[] = { WB_R1, WB_L1 };
    static const uint8_t momo[] = { WB_L1, WB_R1, WB_SQUARE, WB_TRIANGLE, WB_CROSS, WB_CIRCLE, WB_CREATE, WB_OPTIONS,
                                    WB_R1, WB_L1 };
    /* 1 and 2 are the paddles; the rest as the driver's own test page counts them. */
    static const uint8_t tm[] = { WB_L1, WB_R1, WB_TRIANGLE, WB_SQUARE, WB_CIRCLE, WB_CROSS, WB_R2, WB_L2,
                                  WB_CREATE, WB_OPTIONS, WB_R3, WB_L3, WB_PS };
    int s = -1, g = -1, b = -1, c = -1;

#define PEDAL(u, byte) add_axis(w, u, (byte) * 8, 8, 0, 0, 255)
#define HAT(o, id) w->hat = (WheelField){ (o), 4, (id), 0, 7, 0x10039u }
    switch (kind) {
    case L_G25:
    case L_G27:
        HAT(0, 0);
        add_buttons(w, 4, 0, old, 12);
        add_buttons(w, 16, 0, gears, 6);
        if (kind == L_G25) {
            add_buttons(w, 22, 0, g25_r, 1);
        } else {
            add_buttons(w, 22, 0, g27_red, 4);
            add_buttons(w, 80, 0, g25_r, 1);
        }
        s = add_axis(w, X, 26, 14, 0, 0, 16383);
        g = PEDAL(Z, 5), b = PEDAL(RZ, 6), c = PEDAL(Y, 7);
        break;
    case L_DFGT:
        HAT(0, 0);
        add_buttons(w, 4, 0, old, 12);
        add_buttons(w, 16, 0, dfgt, 9);
        s = add_axis(w, X, 32, 14, 0, 0, 16383);
        g = PEDAL(Y, 6), b = PEDAL(Z, 7);
        break;
    case L_DFP:
        s = add_axis(w, X, 0, 14, 0, 0, 16383);
        add_buttons(w, 14, 0, old, 12);
        add_buttons(w, 26, 0, stick, 2);
        HAT(28, 0);
        g = PEDAL(Y, 5), b = PEDAL(Z, 6);
        break;
    case L_DF:
        s = add_axis(w, X, 0, 10, 0, 0, 1023);
        add_buttons(w, 10, 0, old, 12);
        HAT(32, 0);
        g = PEDAL(Y, 5), b = PEDAL(Z, 6);
        break;
    case L_MOMO:
        s = add_axis(w, X, 0, 10, 0, 0, 1023);
        add_buttons(w, 10, 0, momo, 10);
        g = PEDAL(Y, 4), b = PEDAL(Z, 5);
        break;
    case L_FFGP:
        s = add_axis(w, X, 0, 10, 0, 0, 1023);
        add_buttons(w, 10, 0, momo, 6);
        g = PEDAL(Y, 4), b = PEDAL(Z, 5);
        break;
    case L_TM:
        w->has_ids = true;
        s = add_axis(w, X, 0, 16, 7, 0, 65535);
        b = add_axis(w, RZ, 16, 16, 7, 0, 1023);
        g = add_axis(w, Z, 32, 16, 7, 0, 1023);
        c = add_axis(w, Y, 48, 16, 7, 0, 1023);
        add_buttons(w, 80, 7, tm, 13);
        HAT(104, 7);
        break;
    case L_TM_ADV:              /* the same places, under other names */
        w->has_ids = true;
        s = add_axis(w, X, 0, 16, 7, 0, 65535);
        b = add_axis(w, Y, 16, 16, 7, 0, 1023);
        g = add_axis(w, RZ, 32, 16, 7, 0, 1023);
        c = add_axis(w, SL, 48, 16, 7, 0, 1023);
        add_buttons(w, 80, 7, tm, 13);
        HAT(108, 7);
        break;
    case L_T248:
        w->has_ids = true;
        s = add_axis(w, X, 0, 16, 7, 0, 65535);
        b = add_axis(w, Y, 16, 16, 7, 0, 1023);
        g = add_axis(w, RZ, 32, 16, 7, 0, 1023);
        c = add_axis(w, SL, 48, 16, 7, 0, 1023);
        add_buttons(w, 112, 7, tm, 13);
        HAT(144, 7);
        break;
    default:
        break;
    }
#undef HAT
#undef PEDAL
    set_role(w, WR_STEER, s, P_HIGH);
    set_role(w, WR_GAS, g, P_LOW);
    set_role(w, WR_BRAKE, b, P_LOW);
    set_role(w, WR_CLUTCH, c, P_LOW);
    w->sure = true;
}

/* What button n (from 1) of a wheel does that is read by its descriptor. */
static uint8_t button_of(int kind, int n)
{
    static const uint8_t plain[] = { WB_CROSS, WB_CIRCLE, WB_SQUARE, WB_TRIANGLE, WB_R1, WB_L1, WB_R2, WB_L2,
                                     WB_CREATE, WB_OPTIONS, WB_R3, WB_L3, WB_PS };
    static const uint8_t xbox[] = { WB_CROSS, WB_CIRCLE, WB_SQUARE, WB_TRIANGLE, WB_R1, WB_L1, WB_OPTIONS, WB_CREATE,
                                    WB_R3, WB_L3, WB_PS, WB_NONE, G(1), G(2), G(3), G(4), G(5), G(6), G(7) };
    static const uint8_t fanatec[] = { WB_SQUARE, WB_CROSS, WB_CIRCLE, WB_TRIANGLE, WB_R1, WB_L1, WB_R2, WB_L2,
                                       WB_CREATE, WB_OPTIONS, WB_R3, WB_L3, G(7), G(1), G(2), G(3), G(4), G(5), G(6),
                                       WB_NONE, WB_NONE, WB_PS };
    static const uint8_t tm[] = { WB_L1, WB_R1, WB_TRIANGLE, WB_SQUARE, WB_CIRCLE, WB_CROSS, WB_R2, WB_L2,
                                  WB_CREATE, WB_OPTIONS, WB_R3, WB_L3, WB_PS };
    const uint8_t *t = kind == B_XBOX ? xbox : kind == B_FANATEC ? fanatec : kind == B_TM ? tm : plain;
    int max = kind == B_XBOX ? (int)sizeof(xbox) : kind == B_FANATEC ? (int)sizeof(fanatec) : 13;

    if (kind == B_FANATEC && (n == 0x3D || n == 0x3E))      /* its paddles, by themselves */
        return n == 0x3D ? WB_L1 : WB_R1;
    return n >= 1 && n <= max ? t[n - 1] : WB_NONE;
}

static int by_usage(const WheelHid *w, uint32_t usage)
{
    for (int i = 0; usage && i < w->n_axes; i++)
        if (w->axis[i].usage == usage)
            return i;
    return -1;
}

static bool wheel_word(const char *s)
{
    static const char *const words[] = { "wheel", "racing", "racer", "volant", "steering" };

    for (; s && *s; s++)
        for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
            size_t k = 0;
            while (words[i][k] && s[k] && (s[k] | 0x20) == words[i][k])
                k++;
            if (!words[i][k])
                return true;
        }
    return false;
}

/* The controls of any joystick-like device. */
static void from_descriptor(WheelHid *w, const uint8_t *desc, int len, int buttons)
{
    static hid_layout l;

    if (len <= 0 || !hid_layout_read(&l, desc, len))
        return;
    w->has_ids = l.has_ids;
    for (int i = 0; i < l.n; i++) {
        const hid_run *r = &l.run[i];
        if (r->array || r->relative || r->app == HID_APP_MOUSE || r->app == HID_APP_KEYBOARD || r->app == HID_APP_KEYPAD)
            continue;
        for (int k = 0; k < r->count; k++) {
            uint32_t usage = (uint32_t)r->page << 16 | (uint32_t)(r->usage + k);
            int off = r->off + k * r->size;
            if (usage == 0x10039u) {
                if (!w->hat.size)
                    w->hat = (WheelField){ (uint16_t)off, r->size, r->rid, r->min, r->max, usage };
            } else if ((r->page == 1 && r->usage + k >= 0x30 && r->usage + k <= 0x46) || r->page == 2) {
                if (by_usage(w, usage) < 0)
                    add_axis(w, usage, off, r->size, r->rid, r->min, r->max);
            } else if (r->page == 9 && r->size == 1 && w->n_btn < WHEEL_BUTTONS) {
                w->btn[w->n_btn] = (WheelField){ (uint16_t)off, 1, r->rid, 0, 1, usage };
                w->does[w->n_btn++] = button_of(buttons, (int)(usage & 0xFFFF));
            }
        }
    }
}

int wheel_hid_setup(WheelHid *w, uint16_t vid, uint16_t pid, const char *product, const uint8_t *desc, int len)
{
    const Known *k = known(vid, pid);

    memset(w, 0, sizeof(*w));
    w->hat_now = -1;
    for (int i = 0; i < WR_N; i++)
        w->role[i].axis = -1;
    snprintf(w->name, sizeof(w->name), "%s", k ? k->name : product && product[0] ? product : "Direksiyon");
    w->deg = k ? k->deg : 900;
    if (k && k->layout != L_DESC) {
        fixed_layout(w, k->layout);
        return 1;
    }
    from_descriptor(w, desc, len, k ? k->buttons : B_PLAIN);

    int s = by_usage(w, STE), g = by_usage(w, ACC), b = by_usage(w, BRK), c = by_usage(w, CLU);
    int pedals = k ? k->pedals : P_GUESS;
    bool said = g >= 0 && b >= 0;       /* the descriptor names the pedals */
    if (s < 0) s = by_usage(w, X);
    if (s < 0) s = by_usage(w, 0x10038u);
    if (s < 0)
        return 0;
    if (!said) {
        g = by_usage(w, k && k->gas ? k->gas : Z);
        b = by_usage(w, k && k->gas ? k->brake : RZ);
        c = by_usage(w, k && k->gas ? k->clutch : Y);
        if ((g < 0 || b < 0) && !(k && k->gas)) {
            g = by_usage(w, Y);
            b = by_usage(w, Z);
            if (b < 0) b = by_usage(w, RZ);
            c = -1;
        }
    }
    set_role(w, WR_STEER, s, P_HIGH);
    set_role(w, WR_GAS, g, pedals);
    set_role(w, WR_BRAKE, b, pedals);
    set_role(w, WR_CLUTCH, c, pedals);
    w->sure = said || (k && k->gas);
    return 1;
}

/* ---- which device it is -------------------------------------------------- */

/* Pads and wheels licensed for PlayStation answer its authentication reports. */
static bool is_licensed(const uint8_t *d, int len)
{
    bool f0 = false, f1 = false;

    for (int i = 0; i < len;) {
        int size = (d[i] & 3) == 3 ? 4 : d[i] & 3;
        if (d[i] == 0xFE) {
            if (i + 1 >= len) break;
            i += 3 + d[i + 1];
            continue;
        }
        if (i + 1 + size > len) break;
        if ((d[i] & 0xFC) == 0x84 && size) {            /* a report's id */
            f0 |= d[i + 1] == 0xF0;
            f1 |= d[i + 1] == 0xF1;
        }
        i += 1 + size;
    }
    return f0 && f1;
}

static bool says_steering(const uint8_t *desc, int len)
{
    static hid_layout l;

    if (len <= 0 || !hid_layout_read(&l, desc, len))
        return false;
    for (int i = 0; i < l.n; i++)
        if (l.run[i].page == 2 && l.run[i].usage <= 0xC8 && l.run[i].usage + l.run[i].count > 0xC8)
            return true;
    return false;
}

bool wheel_changes(int mode)
{
    return mode == KBM_WHEEL_COMPAT || mode == KBM_WHEEL_G923_PS || mode == WHEEL_TO_TM || mode == WHEEL_TO_LOGI_HID ||
           mode == WHEEL_TO_LOGI_OWN;
}

bool wheel_hid_identify(uint16_t vid, uint16_t pid, uint16_t bcd, const char *product, bool xbox,
                        const uint8_t *desc, int len, KbmWheelId *out)
{
    const Known *k = known(vid, pid);
    uint8_t cmd[2][7];

    memset(out, 0, sizeof(*out));
    out->pid = pid;
    out->max_deg = k ? k->deg : 900;
    out->brand = vid == LOGI ? KBM_WBRAND_LOGI : vid == TM ? KBM_WBRAND_TM : vid == KBM_HORI_VID ? KBM_WBRAND_HORI : 0;
    if (vid == TM && (pid == 0xB65D || pid == 0xB664 || pid == 0xB67E || pid == 0xB691)) {
        out->mode = WHEEL_TO_TM;
    } else if (vid == LOGI && (pid == 0xC261 || pid == 0xC26D)) {
        out->mode = WHEEL_TO_LOGI_HID;
    } else if (vid == LOGI && pid == 0xC294 && wheel_cmd_logi_own(bcd, cmd)) {
        out->mode = WHEEL_TO_LOGI_OWN;
    } else if (is_licensed(desc, len)) {
        if (!k && vid != TM && vid != LOGI && vid != FAN && vid != MOZA && !wheel_word(product))
            return false;
        out->mode = WHEEL_PS_ANY;
        out->max_deg = vid == KBM_HORI_VID ? 270 : out->max_deg;
    } else if (k) {
        out->mode = WHEEL_HID;
        out->ffb = k->ffb;
    } else if (!xbox && (says_steering(desc, len) || wheel_word(product))) {
        static WheelHid w;
        if (!wheel_hid_setup(&w, vid, pid, product, desc, len))
            return false;
        out->mode = WHEEL_HID;
    } else {
        return false;
    }
    return true;
}

/* ---- reading ------------------------------------------------------------- */

static bool take(const WheelField *f, const uint8_t *d, int len, uint8_t rid, int32_t *v)
{
    const hid_run r = { 0, 0, 0, f->off, 1, f->size, rid, 0, 0, f->min, f->max };
    int ok = 0;

    if (!f->size || f->rid != rid)
        return false;
    *v = hid_value(&r, 0, d, len, &ok);
    return ok;
}

bool wheel_hid_feed(WheelHid *w, const uint8_t *r, int len)
{
    uint8_t rid = 0;
    bool any = false;
    int32_t v;

    if (w->has_ids) {
        if (len < 2)
            return false;
        rid = *r++;
        len--;
    }
    for (int i = 0; i < w->n_axes; i++) {
        const WheelField *f = &w->axis[i];
        int64_t span = (int64_t)f->max - f->min;
        if (!take(f, r, len, rid, &v))
            continue;
        if (span <= 0) {                /* a descriptor that got its limits wrong */
            span = f->size >= 31 ? 0x7FFFFFFF : (1 << f->size) - 1;
            v -= f->min;
        } else {
            v = (int32_t)((int64_t)v - f->min);
        }
        int64_t n = (int64_t)v * 65535 / span;
        w->now[i] = (uint16_t)(n < 0 ? 0 : n > 65535 ? 65535 : n);
        if (!(w->seen & 1u << i)) {
            w->seen |= 1u << i;
            for (int k = WR_GAS; k < WR_N; k++)     /* nobody has a foot on it yet */
                if (w->role[k].axis == i && w->role[k].guess) {
                    w->role[k].rest = w->now[i] >= 0x8000 ? 255 : 0;
                    w->role[k].full = (uint8_t)(255 - w->role[k].rest);
                }
        }
        any = true;
    }
    for (int i = 0; i < w->n_btn; i++)
        if (take(&w->btn[i], r, len, rid, &v)) {
            w->held = v ? w->held | 1ull << i : w->held & ~(1ull << i);
            any = true;
        }
    if (take(&w->hat, r, len, rid, &v)) {
        v -= w->hat.min;
        w->hat_now = v >= 0 && v < 8 ? v : -1;
        any = true;
    }
    return any;
}

/* 0..65535 between where it is let go of and where it is pressed. */
static uint16_t role_value(const WheelHid *w, int role)
{
    const WheelRole *r = &w->role[role];
    int64_t rest, full, v;

    if (r->axis < 0 || !(w->seen & 1u << r->axis))
        return role == WR_STEER ? 32768 : 0;
    rest = r->rest * 257;
    full = r->full * 257;
    if (rest == full)
        return 0;
    v = ((int64_t)w->now[r->axis] - rest) * 65535 / (full - rest);
    return (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

uint32_t wheel_button_bit(int does)
{
    static const uint32_t bit[] = { 0, KBM_BTN_CROSS, KBM_BTN_CIRCLE, KBM_BTN_SQUARE, KBM_BTN_TRIANGLE, KBM_BTN_L1, KBM_BTN_R1,
                                    KBM_BTN_L2, KBM_BTN_R2, KBM_BTN_L3, KBM_BTN_R3, KBM_BTN_CREATE, KBM_BTN_OPTIONS,
                                    KBM_BTN_PS, KBM_BTN_TOUCH, KBM_BTN_UP, KBM_BTN_DOWN, KBM_BTN_LEFT, KBM_BTN_RIGHT };

    return does > 0 && does < (int)(sizeof(bit) / sizeof(bit[0])) ? bit[does] : 0;
}

void wheel_hid_raw(const WheelHid *w, KbmWheelRaw *o)
{
    static const uint32_t dir[8] = {
        KBM_BTN_UP, KBM_BTN_UP | KBM_BTN_RIGHT, KBM_BTN_RIGHT, KBM_BTN_DOWN | KBM_BTN_RIGHT,
        KBM_BTN_DOWN, KBM_BTN_DOWN | KBM_BTN_LEFT, KBM_BTN_LEFT, KBM_BTN_UP | KBM_BTN_LEFT };

    memset(o, 0, sizeof(*o));
    o->steer = role_value(w, WR_STEER);
    o->gas = role_value(w, WR_GAS);
    o->brake = role_value(w, WR_BRAKE);
    o->clutch = role_value(w, WR_CLUTCH);
    if (w->hat_now >= 0)
        o->buttons |= dir[w->hat_now];
    for (int i = 0; i < w->n_btn; i++)
        if (w->held >> i & 1) {
            if (w->does[i] > WB_GEAR)
                o->gear = w->does[i] - WB_GEAR;
            else
                o->buttons |= wheel_button_bit(w->does[i]);
        }
}

/* ---- teaching ------------------------------------------------------------ */

#define MOVED     0x4000        /* a quarter of the way */
#define BACK      0x1800
#define HOLD_MS   250           /* it is meant, and as far as it goes */
#define TURN_MS   500

static const uint8_t k_step_does[WL_STEPS] = { 0, 0, 0, 0, WB_R1, WB_L1, WB_CROSS, WB_CIRCLE, WB_SQUARE, WB_TRIANGLE,
                                               WB_OPTIONS, WB_CREATE, WB_PS };

const char *wheel_learn_name(int step)
{
    static const char *const names[] = { "steer", "gas", "brake", "clutch", "r1", "l1", "cross", "circle", "square",
                                         "triangle", "options", "create", "ps" };

    return step >= 0 && step < WL_STEPS ? names[step] : "";
}

static void step_begins(WheelLearn *l, const WheelHid *w, int step, long now)
{
    l->step = step;
    l->release = false;
    l->since = 0;
    l->touched = now;
    if (step != WL_BRAKE && step != WL_CLUTCH)          /* pedals keep the rest they all had at first */
        memcpy(l->base, w->now, sizeof(l->base));
    l->held = w->held;
}

void wheel_learn_start(WheelLearn *l, const WheelHid *w, long now)
{
    memset(l, 0, sizeof(*l));
    l->made = *w;
    for (int i = WR_GAS; i < WR_N; i++)
        l->made.role[i].axis = -1;
    step_begins(l, w, WL_STEER, now);
}

/* A button does one thing, and a thing is done by the button taught last. */
static void teach_button(WheelHid *m, int button, int does)
{
    for (int i = 0; i < m->n_btn; i++)
        if (m->does[i] == does)
            m->does[i] = WB_NONE;
    m->does[button] = (uint8_t)does;
}

static void next_step(WheelLearn *l, const WheelHid *w, long now)
{
    if (l->step + 1 >= WL_STEPS) {
        l->step = WL_STEPS;
        l->made.sure = l->made.taught = true;
        return;
    }
    step_begins(l, w, l->step + 1, now);
}

void wheel_learn_skip(WheelLearn *l, const WheelHid *w, long now)
{
    if (l->step < WL_STEPS)
        next_step(l, w, now);
}

void wheel_learn_back(WheelLearn *l, const WheelHid *w, long now)
{
    if (l->step > 0 && l->step < WL_STEPS) {
        if (l->step - 1 >= WL_GAS && l->step - 1 <= WL_CLUTCH)
            l->made.role[l->step - 1].axis = -1;
        step_begins(l, w, l->step - 1, now);
    }
}

void wheel_learn_feed(WheelLearn *l, const WheelHid *w, long now)
{
    bool button = l->step > WL_CLUTCH;
    int best = -1, far = 0;

    if (l->step >= WL_STEPS)
        return;
    if (button) {
        uint64_t fresh = w->held & ~l->held;
        l->held &= w->held;                             /* let go of: it may count again */
        if (l->release) {
            if (!(w->held >> l->at & 1))
                next_step(l, w, now);
            return;
        }
        for (int i = 0; i < w->n_btn && best < 0; i++)
            if (fresh >> i & 1)
                best = i;
        if (best < 0)
            return;
        l->at = best;
        l->touched = now;
        l->release = true;
        teach_button(&l->made, best, k_step_does[l->step]);
        return;
    }
    if (l->release) {
        int d = (int)w->now[l->at] - l->base[l->at];
        /* The wheel need not come back by itself: without a spring it stays. */
        if ((d < 0 ? -d : d) < BACK || (l->step == WL_STEER && now - l->since > TURN_MS))
            next_step(l, w, now);
        return;
    }
    for (int i = 0; i < w->n_axes; i++) {
        int d = (int)w->now[i] - l->base[i], a = d < 0 ? -d : d;
        bool other = false;
        for (int k = 0; k < l->step; k++)               /* taken; one axis may be gas and brake, each its way */
            if (l->made.role[k].axis == i &&
                (k == WR_STEER || (l->made.role[k].full > l->made.role[k].rest) == (d > 0)))
                other = true;
        if (l->step == WL_STEER && a > far && a >= 0x0C00)
            far = a, best = i;                          /* a tenth of a turn is enough for a wheel */
        else if (l->step != WL_STEER && !other && a > far && a >= MOVED)
            far = a, best = i;
    }
    if (best < 0) {
        l->since = 0;
        return;
    }
    l->touched = now;
    if (!l->since || l->at != best) {
        l->since = now;
        l->at = best;
        return;
    }
    if (now - l->since < HOLD_MS)
        return;
    WheelRole *r = &l->made.role[l->step];
    bool up = w->now[best] > l->base[best];
    r->axis = (int8_t)best;
    r->guess = false;
    if (l->step == WL_STEER) {
        r->rest = up ? 0 : 255;
        r->full = up ? 255 : 0;
    } else {
        /* Both ends as the axis has them; the middle for one shared by two pedals. */
        r->rest = l->base[best] > 0xD000 ? 255 : l->base[best] < 0x3000 ? 0 : (uint8_t)(l->base[best] >> 8);
        r->full = up ? 255 : 0;
    }
    l->since = now;
    l->release = true;
}

/* ---- keeping it ---------------------------------------------------------- */

int wheel_hid_save(const WheelHid *w, char *out, int max)
{
    int n = 0;

    for (int i = 0; i < WR_N; i++)
        n += snprintf(out + n, (size_t)(max - n), " %d,%u,%u", w->role[i].axis, w->role[i].rest, w->role[i].full);
    n += snprintf(out + n, (size_t)(max - n), " ");
    for (int i = 0; i < w->n_btn && n + 3 < max; i++)
        n += snprintf(out + n, (size_t)(max - n), "%02x", w->does[i]);
    return n;
}

bool wheel_hid_load(WheelHid *w, const char *line)
{
    WheelRole r[WR_N];
    char hex[2 * WHEEL_BUTTONS + 1] = "";
    int a[WR_N], rest[WR_N], full[WR_N];

    if (sscanf(line, " %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %128[0-9a-f]", &a[0], &rest[0], &full[0], &a[1], &rest[1], &full[1],
               &a[2], &rest[2], &full[2], &a[3], &rest[3], &full[3], hex) < 12)
        return false;
    for (int i = 0; i < WR_N; i++) {
        if (a[i] < -1 || a[i] >= w->n_axes || rest[i] < 0 || rest[i] > 255 || full[i] < 0 || full[i] > 255 ||
            (a[i] >= 0 && rest[i] == full[i]) || (i == WR_STEER && a[i] < 0))
            return false;
        r[i] = (WheelRole){ (int8_t)a[i], (uint8_t)rest[i], (uint8_t)full[i], false };
    }
    memcpy(w->role, r, sizeof(r));
    for (int i = 0; i < w->n_btn && hex[2 * i] && hex[2 * i + 1]; i++) {
        int hi = hex[2 * i] <= '9' ? hex[2 * i] - '0' : hex[2 * i] - 'a' + 10;
        int lo = hex[2 * i + 1] <= '9' ? hex[2 * i + 1] - '0' : hex[2 * i + 1] - 'a' + 10;
        w->does[i] = (uint8_t)(hi << 4 | lo);
    }
    w->sure = w->taught = true;
    return true;
}

/* ---- commands ------------------------------------------------------------ */

/* An older Logitech starts as a plain Driving Force; its version tells which it is
 * (hid-lg4ff's list). Then: go back at the next reset, and change now. */
int wheel_cmd_logi_own(uint16_t bcd, uint8_t o[2][7])
{
    static const uint8_t revert[7] = { 0xF8, 0x0A, 0, 0, 0, 0, 0 };
    uint8_t to[7] = { 0xF8, 0x09, 0, 0x01, 0, 0, 0 };

    memset(o, 0, 14);
    if ((bcd & 0xFF00) == 0x1300 && (bcd & 0xFFF8) != 0x1350) {     /* Driving Force GT */
        to[2] = 0x03;
    } else if ((bcd & 0xFFF0) == 0x1230) {                          /* G27 */
        to[2] = 0x04;
    } else if ((bcd & 0xFF00) == 0x1200) {                          /* G25 */
        static const uint8_t g25[7] = { 0xF8, 0x10, 0, 0, 0, 0, 0 };
        memcpy(o[0], g25, 7);
        return 1;
    } else if ((bcd & 0xF000) == 0x1000 && (bcd & 0xFF00) != 0x1300) {      /* Driving Force Pro */
        static const uint8_t dfp[7] = { 0xF8, 0x01, 0, 0, 0, 0, 0 };
        memcpy(o[0], dfp, 7);
        return 1;
    } else {
        return 0;
    }
    memcpy(o[0], revert, 7);
    memcpy(o[1], to, 7);
    return 2;
}

/* What to ask a Thrustmaster for that is not in its own mode yet. answer: what it said
 * about its model (request 73). next: what the last one was on its way to, or -1. */
int wheel_tm_switch(uint16_t pid, const uint8_t a[16], int len, int next)
{
    static const struct { uint16_t model; uint8_t to; } models[] = {
        { 0x0306, 6 }, { 0x0200, 5 }, { 0x0206, 5 }, { 0x0209, 5 }, { 0x020A, 5 }, { 0x0204, 5 }, { 0x0002, 2 },
        { 0x0407, 7 },
    };

    if (pid == 0xB664 || pid == 0xB67E)     /* TX, TMX for Xbox: first to what the others start as */
        return 1;
    if (pid == 0xB691)                      /* TS-XW */
        return 0x0A;
    if (len >= 8 && (a[0] == 0x49 || a[0] == 0x47) && a[1] == 0)
        for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); i++)
            if (models[i].model == (a[6] | a[7] << 8))
                return models[i].to;
    return next;
}
