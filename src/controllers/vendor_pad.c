/*
 * See vendor_pad.h. The reports and commands are those SDL uses for these pads
 * (SDL_hidapi_flydigi.c and SDL_hidapi_gamesir.c, zlib licence).
 */
#include "../../include/controllers/vendor_pad.h"
#include "../../include/remap.h"

#include <string.h>

int vendor_kind(uint16_t vid, uint16_t pid)
{
    if (vid == 0x04B4 && pid == 0x2412) return VENDOR_FLYDIGI_1;    /* Vader 2 to 4, Apex 2 to 4, Direwolf */
    if (vid == 0x37D7 && pid == 0x2501) return VENDOR_FLYDIGI_2;    /* Apex 5 */
    if (vid == 0x37D7 && (pid == 0x2401 || pid == 0x2502)) return VENDOR_FLYDIGI_2U;    /* Vader 5, Apex 6: commands without a number */
    if (vid == 0x3537 && (pid == 0x10B8 || pid == 0x103C)) return VENDOR_GAMESIR;   /* G7 Pro 8K, Tarantula */
    return VENDOR_NONE;
}

int vendor_interface(int kind)
{
    return kind == VENDOR_FLYDIGI_1 ? 2 : kind == VENDOR_GAMESIR ? 1 : -1;
}

static int16_t s16(uint8_t lo, uint8_t hi) { return (int16_t)(lo | hi << 8); }
static uint8_t axis(int16_t v)     { return (uint8_t)(((int)v + 32768) >> 8); }
static uint8_t axis_inv(int16_t v) { return (uint8_t)((32767 - (int)v) >> 8); }

/* Turning in degrees a second and pull in g, in the axes of Sony's controllers. */
static void motion(NormalizedInput *in, float gx, float gy, float gz, float ax, float ay, float az)
{
    const float turn = 0.01745329252f, pull = 9.80665f;

    in->has_motion = true;
    in->gyro_x = gx * turn;
    in->gyro_y = gy * turn;
    in->gyro_z = gz * turn;
    in->accel_x = ax * pull;
    in->accel_y = ay * pull;
    in->accel_z = az * pull;
}

static void down(NormalizedInput *in, bool on, int code)
{
    if (on) extras_add(&in->extras, EXTRA_NAMED + code);
}

/* The button bytes both of Flydigi's protocols share. */
static void flydigi_buttons(const uint8_t b[2], uint8_t extra, uint8_t more, NormalizedInput *in)
{
    static const int code[8] = { EX_C, EX_Z, EX_M1, EX_M2, EX_M3, EX_M4, EX_LM, EX_RM };

    in->dpad_up    = b[0] & 0x01;
    in->dpad_right = b[0] & 0x02;
    in->dpad_down  = b[0] & 0x04;
    in->dpad_left  = b[0] & 0x08;
    in->cross      = b[0] & 0x10;
    in->circle     = b[0] & 0x20;
    in->create     = b[0] & 0x40;
    in->square     = b[0] & 0x80;
    in->triangle   = b[1] & 0x01;
    in->options    = b[1] & 0x02;
    in->l1         = b[1] & 0x04;
    in->r1         = b[1] & 0x08;
    in->l3         = b[1] & 0x40;
    in->r3         = b[1] & 0x80;
    in->ps_button  = more & 0x08;
    for (int i = 0; i < 8; i++)
        down(in, extra & 1 << i, code[i]);
}

bool vendor_parse(int kind, const uint8_t *r, int len, NormalizedInput *out)
{
    switch (kind) {
    case VENDOR_FLYDIGI_1:
        if (len < 32 || r[0] != 0x04 || r[1] != 0xFE) return false;
        memset(out, 0, sizeof(*out));
        flydigi_buttons(r + 9, r[7] & 0x3F, r[8], out);
        out->left_stick_x  = r[17];
        out->left_stick_y  = r[19];
        out->right_stick_x = r[21];
        out->right_stick_y = r[22];
        out->l2_analog = r[23];
        out->r2_analog = r[24];
        return true;
    case VENDOR_FLYDIGI_2:
    case VENDOR_FLYDIGI_2U:
        if (len > 1 && r[0] != 0x5A) { r++; len--; }        /* the report's number */
        if (len < 31 || r[0] != 0x5A || r[1] != 0xA5 || r[2] != 0xEF) return false;
        memset(out, 0, sizeof(*out));
        flydigi_buttons(r + 11, r[13], r[14], out);
        down(out, r[14] & 0x01, EX_O);
        out->left_stick_x  = axis(s16(r[3], r[4]));
        out->left_stick_y  = axis_inv(s16(r[5], r[6]));
        out->right_stick_x = axis(s16(r[7], r[8]));
        out->right_stick_y = axis_inv(s16(r[9], r[10]));
        out->l2_analog = r[15];
        out->r2_analog = r[16];
        {
            const float turn = 2000.0f / 32768, pull = 1.0f / 4096;
            motion(out, s16(r[17], r[18]) * turn, s16(r[21], r[22]) * turn, -s16(r[19], r[20]) * turn,
                   s16(r[23], r[24]) * pull, s16(r[27], r[28]) * pull, -s16(r[25], r[26]) * pull);
        }
        return true;
    case VENDOR_GAMESIR: {
        static const int code4[8] = { EX_L5, EX_R5, EX_L6, EX_R6, EX_L7, EX_R7, EX_L8, EX_R8 };
        if (len > 1 && r[0] == 0x43) { r++; len--; }
        if (len < 2 + 14 || r[0] != 0xA1 || r[1] != 0xC8) return false;
        const uint8_t *d = r + 2;
        int hat = d[2] & 0x0F;                              /* 1 up, clockwise to 8 */
        memset(out, 0, sizeof(*out));
        out->cross     = d[0] & 0x01;
        out->circle    = d[0] & 0x02;
        out->square    = d[0] & 0x08;
        out->triangle  = d[0] & 0x10;
        out->l1        = d[0] & 0x40;
        out->r1        = d[0] & 0x80;
        out->create    = d[1] & 0x04;
        out->options   = d[1] & 0x08;
        out->ps_button = d[1] & 0x10;
        out->l3        = d[1] & 0x20;
        out->r3        = d[1] & 0x40;
        out->dpad_up    = hat == 8 || hat == 1 || hat == 2;
        out->dpad_right = hat >= 2 && hat <= 4;
        out->dpad_down  = hat >= 4 && hat <= 6;
        out->dpad_left  = hat >= 6 && hat <= 8;
        down(out, d[1] & 0x80, EX_SHARE);
        down(out, d[2] & 0x10, EX_M);
        down(out, d[2] & 0x40, EX_L4);
        down(out, d[2] & 0x80, EX_R4);
        for (int i = 0; i < 8; i++)
            down(out, d[3] & 1 << i, code4[i]);
        out->left_stick_x  = axis(s16(d[5], d[4]));         /* high byte first */
        out->left_stick_y  = axis_inv(s16(d[7], d[6]));
        out->right_stick_x = axis(s16(d[9], d[8]));
        out->right_stick_y = axis_inv(s16(d[11], d[10]));
        out->l2_analog = d[12];
        out->r2_analog = d[13];
        if (len >= 2 + 26)
            motion(out, s16(d[21], d[20]) / 16.0f, s16(d[23], d[22]) / 16.0f, s16(d[25], d[24]) / 16.0f,
                   s16(d[15], d[14]) / 8192.0f, s16(d[17], d[16]) / 8192.0f, s16(d[19], d[18]) / 8192.0f);
        return true;
    }
    default:
        return false;
    }
}

int vendor_command(int kind, int k, uint8_t out[64])
{
    memset(out, 0, 64);
    if ((kind == VENDOR_FLYDIGI_2 || kind == VENDOR_FLYDIGI_2U) && k == 0) {               /* hand the buttons to us */
        static const uint8_t acquire[] = { 0x03, 0x5A, 0xA5, 0x1C, 23, 1, 'S', 'D', 'L' };
        int from = kind == VENDOR_FLYDIGI_2U;
        memcpy(out, acquire + from, sizeof(acquire) - (size_t)from);
        return 32 - from;
    }
    if (kind == VENDOR_GAMESIR && k == 0) {
        out[0] = 0xA2;
        out[1] = 0x01;
        return 64;
    }
    return 0;
}
