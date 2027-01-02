/*
 * SBC encoder: the one setting this program uses (see sbc.h). Written from the A2DP
 * specification, appendix B. Needs nothing but memory.
 */
#include "sbc.h"

#include <string.h>

/* Table 12.24, the window of the filter bank for 8 subbands. */
static const float k_window[80] = {
    0.00000000e+00f, 1.56575398e-04f, 3.43256425e-04f, 5.54620202e-04f, 8.23919506e-04f,
    1.13992507e-03f, 1.47640169e-03f, 1.78371725e-03f, 2.01182542e-03f, 2.10371989e-03f,
    1.99454554e-03f, 1.61656283e-03f, 9.02154502e-04f, -1.78805361e-04f, -1.64973098e-03f,
    -3.49717454e-03f, 5.65949473e-03f, 8.02941163e-03f, 1.04584443e-02f, 1.27472335e-02f,
    1.46525263e-02f, 1.59045603e-02f, 1.62208471e-02f, 1.53184106e-02f, 1.29371806e-02f,
    8.85757540e-03f, 2.92408442e-03f, -4.91578024e-03f, -1.46404076e-02f, -2.61098752e-02f,
    -3.90751381e-02f, -5.31873032e-02f, 6.79989431e-02f, 8.29847578e-02f, 9.75753918e-02f,
    1.11196689e-01f, 1.23264548e-01f, 1.33264415e-01f, 1.40753505e-01f, 1.45389847e-01f,
    1.46955068e-01f, 1.45389847e-01f, 1.40753505e-01f, 1.33264415e-01f, 1.23264548e-01f,
    1.11196689e-01f, 9.75753918e-02f, 8.29847578e-02f, -6.79989431e-02f, -5.31873032e-02f,
    -3.90751381e-02f, -2.61098752e-02f, -1.46404076e-02f, -4.91578024e-03f, 2.92408442e-03f,
    8.85757540e-03f, 1.29371806e-02f, 1.53184106e-02f, 1.62208471e-02f, 1.59045603e-02f,
    1.46525263e-02f, 1.27472335e-02f, 1.04584443e-02f, 8.02941163e-03f, -5.65949473e-03f,
    -3.49717454e-03f, -1.64973098e-03f, -1.78805361e-04f, 9.02154502e-04f, 1.61656283e-03f,
    1.99454554e-03f, 2.10371989e-03f, 2.01182542e-03f, 1.78371725e-03f, 1.47640169e-03f,
    1.13992507e-03f, 8.23919506e-04f, 5.54620202e-04f, 3.43256425e-04f, 1.56575398e-04f,
};

/* cos((i + 0.5) (k - 4) pi / 8), 16 for each subband i. */
static const float k_cos[8][16] = {
    { 0.70710678f, 0.83146961f, 0.92387953f, 0.98078528f, 1.00000000f, 0.98078528f, 0.92387953f, 0.83146961f,
      0.70710678f, 0.55557023f, 0.38268343f, 0.19509032f, 0.00000000f, -0.19509032f, -0.38268343f, -0.55557023f },
    { -0.70710678f, -0.19509032f, 0.38268343f, 0.83146961f, 1.00000000f, 0.83146961f, 0.38268343f, -0.19509032f,
      -0.70710678f, -0.98078528f, -0.92387953f, -0.55557023f, -0.00000000f, 0.55557023f, 0.92387953f, 0.98078528f },
    { -0.70710678f, -0.98078528f, -0.38268343f, 0.55557023f, 1.00000000f, 0.55557023f, -0.38268343f, -0.98078528f,
      -0.70710678f, 0.19509032f, 0.92387953f, 0.83146961f, 0.00000000f, -0.83146961f, -0.92387953f, -0.19509032f },
    { 0.70710678f, -0.55557023f, -0.92387953f, 0.19509032f, 1.00000000f, 0.19509032f, -0.92387953f, -0.55557023f,
      0.70710678f, 0.83146961f, -0.38268343f, -0.98078528f, -0.00000000f, 0.98078528f, 0.38268343f, -0.83146961f },
    { 0.70710678f, 0.55557023f, -0.92387953f, -0.19509032f, 1.00000000f, -0.19509032f, -0.92387953f, 0.55557023f,
      0.70710678f, -0.83146961f, -0.38268343f, 0.98078528f, 0.00000000f, -0.98078528f, 0.38268343f, 0.83146961f },
    { -0.70710678f, 0.98078528f, -0.38268343f, -0.55557023f, 1.00000000f, -0.55557023f, -0.38268343f, 0.98078528f,
      -0.70710678f, -0.19509032f, 0.92387953f, -0.83146961f, -0.00000000f, 0.83146961f, -0.92387953f, 0.19509032f },
    { -0.70710678f, 0.19509032f, 0.38268343f, -0.83146961f, 1.00000000f, -0.83146961f, 0.38268343f, 0.19509032f,
      -0.70710678f, 0.98078528f, -0.92387953f, 0.55557023f, -0.00000000f, -0.55557023f, 0.92387953f, -0.98078528f },
    { 0.70710678f, -0.83146961f, 0.92387953f, -0.98078528f, 1.00000000f, -0.98078528f, 0.92387953f, -0.83146961f,
      0.70710678f, -0.55557023f, 0.38268343f, -0.19509032f, -0.00000000f, 0.19509032f, -0.38268343f, 0.55557023f },
};

/* Table 12.22 for 48 or 44.1 kHz, and for 32: what the ear needs less of, by subband. */
static const signed char k_loud[3][8] = { { -4, 0, 0, 0, 0, 0, 1, 2 }, { -3, 0, 0, 0, 0, 0, 1, 2 }, { -2, 0, 0, 0, 0, 0, 0, 1 } };

int sbc_frame_bytes(int bitpool)
{
    return 4 + 8 + (8 + SBC_BLOCKS * bitpool + 7) / 8;      /* joint stereo */
}

/* 8 new samples of one channel, 8 subband samples. */
static void analyse(sbc_t *s, int ch, const float *in, float out[8])
{
    float y[16];
    float *x = s->x[ch];

    memmove(x + 8, x, 72 * sizeof(*x));
    for (int i = 0; i < 8; i++)
        x[i] = in[2 * (7 - i)];
    for (int i = 0; i < 16; i++) {
        y[i] = 0;
        for (int k = 0; k < 5; k++)
            y[i] += k_window[i + 16 * k] * x[i + 16 * k];
    }
    for (int i = 0; i < 8; i++) {
        out[i] = 0;
        for (int k = 0; k < 16; k++)
            out[i] += k_cos[i][k] * y[k];
    }
}

static int scale_factor(float most)
{
    int f = 0;

    while (f < 15 && most >= (float)(2 << f))
        f++;
    return f;
}

/* How many bits each subband of the two channels gets (12.6.3.2). */
static void allocate(const int f[2][8], int rate, int bitpool, int bits[2][8], int from, int to)
{
    int need[2][8], most = 0, slice, count = 0, taken = 0;

    for (int c = from; c < to; c++)
        for (int b = 0; b < 8; b++) {
            int loud = f[c][b] - k_loud[rate == 16000 ? 2 : rate == 32000][b];
            need[c][b] = !f[c][b] ? -5 : loud > 0 ? loud / 2 : loud;
            if (need[c][b] > most)
                most = need[c][b];
        }
    slice = most + 1;
    do {
        slice--;
        count += taken;
        taken = 0;
        for (int c = from; c < to; c++)
            for (int b = 0; b < 8; b++)
                if (need[c][b] > slice + 1 && need[c][b] < slice + 16)
                    taken++;
                else if (need[c][b] == slice + 1)
                    taken += 2;
    } while (count + taken < bitpool);
    if (count + taken == bitpool) {
        count += taken;
        slice--;
    }
    for (int c = from; c < to; c++)
        for (int b = 0; b < 8; b++) {
            int n = need[c][b] < slice + 2 ? 0 : need[c][b] - slice;
            bits[c][b] = n > 16 ? 16 : n;
        }
    for (int b = 0; count < bitpool && b < 8; b++)
        for (int c = from; count < bitpool && c < to; c++)
            if (bits[c][b] >= 2 && bits[c][b] < 16) {
                bits[c][b]++;
                count++;
            } else if (need[c][b] == slice + 1 && bitpool > count + 1) {
                bits[c][b] = 2;
                count += 2;
            }
    for (int b = 0; count < bitpool && b < 8; b++)
        for (int c = from; count < bitpool && c < to; c++)
            if (bits[c][b] < 16) {
                bits[c][b]++;
                count++;
            }
}

typedef struct { uint8_t *p; int at; } Bits;

static void put(Bits *w, unsigned v, int n)
{
    while (n-- > 0) {
        if (v >> n & 1)
            w->p[w->at >> 3] |= (uint8_t)(0x80 >> (w->at & 7));
        w->at++;
    }
}

static uint8_t crc(uint8_t c, unsigned v, int n)
{
    while (n-- > 0) {
        int top = c >> 7 ^ (int)(v >> n & 1);
        c = (uint8_t)(c << 1 ^ (top ? 0x1D : 0));
    }
    return c;
}

void sbc_start(sbc_t *s, int rate, int bitpool)
{
    memset(s, 0, sizeof(*s));
    s->rate = rate;
    s->bitpool = bitpool;
}

void sbc_start_ds4(sbc_t *s, int rate)
{
    sbc_start(s, rate, 25);
    s->dual = 1;
}

int sbc_encode(sbc_t *s, const float *stereo, uint8_t *out)
{
    float sb[2][SBC_BLOCKS][8], most[2][8] = { { 0 } };
    int f[2][8], bits[2][8], n = s->dual ? 12 + 4 * s->bitpool : sbc_frame_bytes(s->bitpool);
    unsigned joint = 0;
    uint8_t sum = 0x0F;
    Bits w = { out, 32 };

    for (int t = 0; t < SBC_BLOCKS; t++)
        for (int c = 0; c < 2; c++) {
            float in[16];
            for (int i = 0; i < 8; i++)
                in[2 * i] = stereo[2 * (8 * t + i) + c] * 32767.0f;
            analyse(s, c, in, sb[c][t]);
        }
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) {
            for (int t = 0; t < SBC_BLOCKS; t++) {
                float v = sb[c][t][b] < 0 ? -sb[c][t][b] : sb[c][t][b];
                if (v > most[c][b])
                    most[c][b] = v;
            }
            f[c][b] = scale_factor(most[c][b]);
        }
    /* Middle and side where that is smaller; never the last subband. */
    for (int b = 0; b < 7 && !s->dual; b++) {
        float m = 0, d = 0;
        int fm, fd;
        for (int t = 0; t < SBC_BLOCKS; t++) {
            float a = (sb[0][t][b] + sb[1][t][b]) / 2, e = (sb[0][t][b] - sb[1][t][b]) / 2;
            if (a < 0) a = -a;
            if (e < 0) e = -e;
            if (a > m) m = a;
            if (e > d) d = e;
        }
        fm = scale_factor(m);
        fd = scale_factor(d);
        if (fm + fd >= f[0][b] + f[1][b])
            continue;
        for (int t = 0; t < SBC_BLOCKS; t++) {
            float l = sb[0][t][b], r = sb[1][t][b];
            sb[0][t][b] = (l + r) / 2;
            sb[1][t][b] = (l - r) / 2;
        }
        f[0][b] = fm;
        f[1][b] = fd;
        joint |= 1u << (7 - b);
    }
    if (s->dual) {
        allocate(f, s->rate, s->bitpool, bits, 0, 1);
        allocate(f, s->rate, s->bitpool, bits, 1, 2);
    } else {
        allocate(f, s->rate, s->bitpool, bits, 0, 2);
    }

    memset(out, 0, (size_t)n);
    out[0] = 0x9C;
    out[1] = (uint8_t)((s->rate == 16000 ? 0 : s->rate == 32000 ? 0x40 : s->rate == 44100 ? 0x80 : 0xC0) | 0x30 | (s->dual ? 0x04 : 0x0C) | 0x01);     /* 16 blocks, joint stereo, loudness, 8 */
    out[2] = (uint8_t)s->bitpool;
    sum = crc(sum, out[1], 8);
    sum = crc(sum, out[2], 8);
    if (!s->dual) {
        put(&w, joint, 8);
        sum = crc(sum, joint, 8);
    }
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) {
            put(&w, (unsigned)f[c][b], 4);
            sum = crc(sum, (unsigned)f[c][b], 4);
        }
    out[3] = sum;
    for (int t = 0; t < SBC_BLOCKS; t++)
        for (int c = 0; c < 2; c++)
            for (int b = 0; b < 8; b++) {
                int levels = (1 << bits[c][b]) - 1, q;
                if (!bits[c][b])
                    continue;
                q = (int)((sb[c][t][b] / (float)(2 << f[c][b]) + 1.0f) * (float)levels / 2.0f);
                put(&w, (unsigned)(q < 0 ? 0 : q > levels ? levels : q), bits[c][b]);
            }
    return n;
}
