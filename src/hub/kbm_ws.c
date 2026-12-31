/* SPDX-License-Identifier: GPL-3.0-or-later */
/* PS5 Control Hub's kbm_netin.c without its server: this program has its own,
 * which waits for nothing (src/netinput.c). */
#include "kbm_netin.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* ---------------------------------------------------------------- SHA-1 (FIPS 180-1) */
static uint32_t rol(uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }

static void sha1_block(uint32_t h[5], const uint8_t *b) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f, k;
        if (i < 20)      { f = (bb & c) | (~bb & d);           k = 0x5A827999; }
        else if (i < 40) { f = bb ^ c ^ d;                     k = 0x6ED9EBA1; }
        else if (i < 60) { f = (bb & c) | (bb & d) | (c & d);  k = 0x8F1BBCDC; }
        else             { f = bb ^ c ^ d;                     k = 0xCA62C1D6; }
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol(bb, 30); bb = a; a = t;
    }
    h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
}

void kbm_sha1(const uint8_t *data, size_t n, uint8_t out[20]) {
    uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    size_t i = 0;
    for (; i + 64 <= n; i += 64) sha1_block(h, data + i);
    uint8_t last[128];
    size_t rest = n - i;
    memset(last, 0, sizeof(last));
    memcpy(last, data + i, rest);
    last[rest] = 0x80;
    size_t tot = rest + 9 <= 64 ? 64 : 128;
    uint64_t bits = (uint64_t)n * 8;
    for (int k = 0; k < 8; ++k) last[tot - 1 - k] = (uint8_t)(bits >> (8 * k));
    sha1_block(h, last);
    if (tot == 128) sha1_block(h, last + 64);
    for (int k = 0; k < 5; ++k) { out[4 * k] = (uint8_t)(h[k] >> 24); out[4 * k + 1] = (uint8_t)(h[k] >> 16); out[4 * k + 2] = (uint8_t)(h[k] >> 8); out[4 * k + 3] = (uint8_t)h[k]; }
}

static void b64(const uint8_t *in, size_t n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

void kbm_ws_accept(const char *key, char out[32]) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    uint8_t d[20];
    kbm_sha1((const uint8_t *)buf, strlen(buf), d);
    b64(d, 20, out);
}

int kbm_ws_find_key(const char *req, char *key, size_t n) {
    for (const char *l = req; l && *l; ) {
        if (!strncasecmp(l, "Sec-WebSocket-Key:", 18)) {
            l += 18;
            while (*l == ' ' || *l == '\t') ++l;
            size_t k = 0;
            while (l[k] && l[k] != '\r' && l[k] != '\n' && l[k] != ' ' && k + 1 < n) { key[k] = l[k]; ++k; }
            key[k] = 0;
            return k > 0;
        }
        l = strchr(l, '\n');
        if (l) ++l;
    }
    return 0;
}

int kbm_ws_parse(uint8_t *b, size_t len, size_t max_payload, KbmWsFrame *f) {
    if (len < 2) return 0;
    f->fin = b[0] >> 7 & 1;
    f->opcode = b[0] & 15;
    if (!(b[1] & 0x80)) return -1;             /* clients must mask */
    size_t pl = b[1] & 0x7f, h = 2;
    if (pl == 126) {
        if (len < 4) return 0;
        pl = (size_t)b[2] << 8 | b[3]; h = 4;
    } else if (pl == 127) {
        return -1;                             /* never needed here */
    }
    if (pl > max_payload) return -1;
    if (len < h + 4 + pl) return 0;
    const uint8_t *m = b + h;
    uint8_t *p = b + h + 4;
    for (size_t i = 0; i < pl; ++i) p[i] ^= m[i & 3];
    f->header_len = h + 4;
    f->payload_len = pl;
    return 1;
}

int kbm_net_decode(const uint8_t *p, size_t n, uint8_t out[8]) {
    if (!p || n < 1) return -1;
    memset(out, 0, 8);
    switch (p[0]) {
    case 'K':
        if (n < 9) return -1;
        memcpy(out, p + 1, 8);
        out[1] = 0;
        return KBM_NET_KEYS;
    case 'M':
        if (n < 7) return -1;
        out[0] = p[1];                         /* buttons */
        out[3] = p[6];                         /* wheel */
        out[4] = p[2]; out[5] = p[3];          /* dx */
        out[6] = p[4]; out[7] = p[5];          /* dy */
        return KBM_NET_MOUSE;
    case 'P':
        return KBM_NET_PING;
    default:
        return -1;
    }
}

