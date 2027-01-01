/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * 蘋果螢幕共享的動態影像編碼 (1011)。由 noVNC-ARD 的 ard/decoders/mvs*.js
 * (https://github.com/peetinc/noVNC-ARD 1.1.2, Peet McKinney, MPL 2.0) 改寫成 C。
 * App 若公開上架,這一個檔案的原始碼要公開;其他檔案不受影響。
 */
#include "Codec.h"
#include <stdlib.h>
#include <string.h>

// MARK: 位元讀取 (高位在前)
typedef struct { const uint8_t *p, *e; uint64_t v; int k; int over; } bits;   // v 的最高 k 位有效
static void bits_init(bits *b, const uint8_t *p, size_t n) { b->p = p; b->e = p + n; b->v = 0; b->k = 0; b->over = 0; }
static inline void refill(bits *b) {
    while (b->k <= 56) {
        if (b->p < b->e) b->v |= (uint64_t)*b->p++ << (56 - b->k); else b->over += 8;
        b->k += 8;
    }
}
/// 讀超過結尾了沒
static inline int past(const bits *b) { return b->over > b->k; }
static inline uint32_t get(bits *b, int n) {
    if (b->k < n) refill(b);
    uint32_t r = (uint32_t)(b->v >> 32) >> (32 - n);
    b->v <<= n; b->k -= n;
    return r;
}
static inline uint32_t bit(bits *b) {
    if (b->k < 1) refill(b);
    uint32_t r = (uint32_t)(b->v >> 63);
    b->v <<= 1; b->k--;
    return r;
}
static inline int ones(bits *b) { int n = 0; while (bit(b)) { if (++n > 4096 || past(b)) { b->over = 1 << 20; break; } } return n; }
static inline int8_t i8(int v) { return (int8_t)(uint8_t)v; }

// MARK: 係數
static inline int sgn(bits *b, int m) { return bit(b) ? -m : m; }
static int dc_rice(bits *b) {
    int n = ones(b);
    if (n == 0) { if (!bit(b)) return 0; return bit(b) ? -1 : 1; }
    if (n == 1) { int m = 2 + (int)get(b, 1); return sgn(b, m); }
    if (n == 2) { int m = 4 + (int)get(b, 2); return sgn(b, m); }
    int m = (n << 3 | (int)get(b, 3)) - 16; return sgn(b, m);
}
static int ac_rice(bits *b) {
    int n = ones(b);
    if (n == 0) { int m = 2 + (int)get(b, 1); return sgn(b, m); }
    if (n == 1) { int m = 4 + (int)get(b, 2); return sgn(b, m); }
    int m = (n << 3 | (int)get(b, 3)) - 8; return sgn(b, m);
}
static int ac_rice_low(bits *b) {
    int n = ones(b);
    if (n <= 3) { int m = 2 + n * 4 + (int)get(b, 2); return sgn(b, m); }
    int m = 18 + (n - 4) * 8 + (int)get(b, 3); return sgn(b, m);
}
static inline int step_for(int z, int t) {
    if (z <= 5) return t > 14 ? 2 : z < t ? 8 : 16;
    if (t > 14) return z < t ? 2 : 8;
    return z < t ? 8 : 16;
}

// JPEG 標準的亮度 AC 霍夫曼表 (ITU-T T.81 附錄 K.5)
static const uint8_t HB[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125};
static const uint8_t HV[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,
    0x23,0x42,0xB1,0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,
    0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,
    0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,
    0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,
    0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA};
static const uint8_t ZZ[64] = {
     0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
static const uint8_t QY[64] = {
    16,11,11,14,24,22,24,33, 11,12,11,11,26,18,19,23, 13,13,14,24,20,21,22,28, 13,17,14,21,23,25,34,34,
    17,22,18,25,31,32,34,44, 24,20,17,27,35,40,44,54, 30,35,28,30,34,44,54,64, 35,30,33,38,45,55,65,75};
static const uint8_t QC[64] = {
    19,19,24,47,76,99,99,99, 19,21,26,66,99,99,99,99, 24,26,56,99,99,99,99,99, 47,66,99,99,99,99,99,99,
    76,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99};

enum { SLOTS = 65000, ENTRY = 99, CB = 64, CR = 128 };
typedef struct {
    int8_t y[64], cb, cr;
    uint8_t threshold, valid;
    uint32_t seq;
    int32_t ref;
    int16_t mx, my;
} tile_desc;

struct rok_mvs {
    uint8_t qy[64], qc[64];
    int16_t c[192], last[192];
    uint32_t tile[64];
    uint32_t solid, two_a, two_b;
    int8_t *cache; uint32_t *pixels, *pixel_gen, quant_gen;
    int cache_write, cache_last; uint64_t cache_count;
    int fbw, fbh, tx, total;
    tile_desc *desc; uint32_t seq;
    uint16_t huff[65536];   // 高 8 位 = 長度,低 8 位 = 符號
};

rok_mvs *rok_mvs_new(void) {
    rok_mvs *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    memcpy(m->qy, QY, 64); memcpy(m->qc, QC, 64);
    m->quant_gen = 1;
    m->cache = calloc(SLOTS + 1, ENTRY);
    m->pixels = malloc((size_t)(SLOTS + 1) * 256);
    m->pixel_gen = calloc(SLOTS + 1, 4);
    if (!m->cache || !m->pixels || !m->pixel_gen) { rok_mvs_free(m); return NULL; }
    uint32_t code = 0; int v = 0;
    for (int len = 1; len <= 16; len++) {
        for (int i = 0; i < HB[len - 1]; i++, v++, code++) {
            uint32_t a = code << (16 - len), b = (code + 1) << (16 - len);
            for (uint32_t k = a; k < b; k++) m->huff[k] = (uint16_t)(len << 8 | HV[v]);
        }
        code <<= 1;
    }
    return m;
}
void rok_mvs_free(rok_mvs *m) {
    if (!m) return;
    free(m->cache); free(m->pixels); free(m->pixel_gen); free(m->desc); free(m);
}

static void huff_ac(rok_mvs *m, bits *b, int plane, int limit) {
    int k = 0;
    while (k < limit) {
        if (b->k < 16) refill(b);
        uint16_t h = m->huff[b->v >> 48];
        int len = h >> 8;
        if (!len) { b->over = 1 << 20; return; }
        b->v <<= len; b->k -= len;
        int run = h >> 4 & 15, n = h & 15;
        if (!n) { if (run != 15) return; k += 16; continue; }
        k += run;
        int raw = (int)get(b, n);
        m->c[plane + (k + 1 < 63 ? k + 1 : 63)] = (int16_t)(raw < 1 << (n - 1) ? raw - (1 << n) + 1 : raw);
        k++;
        if (past(b)) return;
    }
}

// MARK: 反轉換 (libjpeg islow,跟蘋果的檢視器一樣)
static inline uint8_t range(int v) { v &= 0x3FF; return v < 128 ? v + 128 : v < 512 ? 255 : v < 896 ? 0 : v - 896; }
static inline uint8_t clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }
// 壞資料會讓數字溢位,所以用無號數算 (溢位就繞回,跟蘋果的結果一樣),要右移時才轉回有號
#define U(v) ((uint32_t)(v))
#define ODD_EVEN(I0, I1, I2, I3, I4, I5, I6, I7) \
    uint32_t z2 = U(I2), z3 = U(I6), z1 = (z2 + z3) * 4433u, t2 = z1 - z3 * 15137u, t3 = z1 + z2 * 6270u; \
    uint32_t t0 = (U(I0) + U(I4)) << 13, t1 = (U(I0) - U(I4)) << 13; \
    uint32_t a0 = t0 + t3, a3 = t0 - t3, a1 = t1 + t2, a2 = t1 - t2; \
    t0 = U(I7); t1 = U(I5); t2 = U(I3); t3 = U(I1); \
    z1 = t0 + t3; z2 = t1 + t2; z3 = t0 + t2; \
    uint32_t z4 = t1 + t3, z5 = (z3 + z4) * 9633u; \
    t0 *= 2446u; t1 *= 16819u; t2 *= 25172u; t3 *= 12299u; \
    z1 *= U(-7373); z2 *= U(-20995); z3 = z3 * U(-16069) + z5; z4 = z4 * U(-3196) + z5; \
    t0 += z1 + z3; t1 += z2 + z4; t2 += z2 + z3; t3 += z1 + z4;
#define DOWN(v) ((int32_t)((v) + R) >> S)
static void idct(const int32_t *b, uint8_t *o) {
    int32_t ws[64];
    for (int c = 0; c < 8; c++) {
        const int32_t *p = b + c; int32_t *w = ws + c;
        if (!(p[8] | p[16] | p[24] | p[32] | p[40] | p[48] | p[56])) {
            int32_t d = (int32_t)((uint32_t)p[0] << 2);
            for (int i = 0; i < 64; i += 8) w[i] = d;
            continue;
        }
        ODD_EVEN(p[0], p[8], p[16], p[24], p[32], p[40], p[48], p[56])
        enum { S = 11 }; const uint32_t R = 1u << 10;
        w[0] = DOWN(a0 + t3); w[56] = DOWN(a0 - t3); w[8] = DOWN(a1 + t2); w[48] = DOWN(a1 - t2);
        w[16] = DOWN(a2 + t1); w[40] = DOWN(a2 - t1); w[24] = DOWN(a3 + t0); w[32] = DOWN(a3 - t0);
    }
    for (int r = 0; r < 64; r += 8) {
        const int32_t *p = ws + r; uint8_t *q = o + r;
        ODD_EVEN(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7])
        enum { S = 18 }; const uint32_t R = 1u << 17;
        q[0] = range(DOWN(a0 + t3)); q[7] = range(DOWN(a0 - t3)); q[1] = range(DOWN(a1 + t2)); q[6] = range(DOWN(a1 - t2));
        q[2] = range(DOWN(a2 + t1)); q[5] = range(DOWN(a2 - t1)); q[3] = range(DOWN(a3 + t0)); q[4] = range(DOWN(a3 - t0));
    }
}
/// 整塊同一個值時回傳那個值,不然回 -1 並寫進 out
static int plane(const int16_t *c, const uint8_t *q, uint8_t *out) {
    int ac = 0;
    for (int i = 1; i < 64; i++) ac |= c[i];
    int dc = c[0] * q[0];
    if (!ac) return range((dc * 4 + 16) >> 5);
    int32_t d[64];
    for (int i = 1; i < 64; i++) d[ZZ[i]] = c[i] * q[ZZ[i]];
    d[0] = dc;
    idct(d, out);
    return -1;
}
static inline int cr_r(int v) { return (91881 * (v - 128) + 32768) >> 16; }
static inline int cb_b(int v) { return (116130 * (v - 128) + 32768) >> 16; }
static inline int g_of(int cb, int cr) { return (-22554 * (cb - 128) + 32768 - 46802 * (cr - 128)) >> 16; }
static inline uint32_t rgb(int r, int g, int b) { return 0xFF000000u | (uint32_t)clamp(r) << 16 | (uint32_t)clamp(g) << 8 | clamp(b); }
static void render(rok_mvs *m) {
    uint8_t Y[64], B[64], R[64];
    int fy = plane(m->c, m->qy, Y), fb = plane(m->c + CB, m->qc, B), fr = plane(m->c + CR, m->qc, R);
    if (fb >= 0 && fr >= 0) {
        int r = cr_r(fr), g = g_of(fb, fr), b = cb_b(fb);
        if (fy >= 0) { uint32_t c = rgb(fy + r, fy + g, fy + b); for (int i = 0; i < 64; i++) m->tile[i] = c; return; }
        for (int i = 0; i < 64; i++) m->tile[i] = rgb(Y[i] + r, Y[i] + g, Y[i] + b);
        return;
    }
    if (fy >= 0) memset(Y, fy, 64);
    if (fb >= 0) memset(B, fb, 64);
    if (fr >= 0) memset(R, fr, 64);
    for (int i = 0; i < 64; i++) m->tile[i] = rgb(Y[i] + cr_r(R[i]), Y[i] + g_of(B[i], R[i]), Y[i] + cb_b(B[i]));
}

// MARK: 曾經傳過的小塊
static int from_cache(rok_mvs *m, int i) {
    if (i == 0 || i > SLOTS || (uint64_t)i > m->cache_count) return 0;
    uint32_t *px = m->pixels + (size_t)i * 64;
    if (m->pixel_gen[i] == m->quant_gen) memcpy(m->tile, px, 256);
    else {
        const int8_t *e = m->cache + (size_t)i * ENTRY;
        memset(m->c, 0, sizeof m->c);
        for (int k = 0; k < 64; k++) m->c[k] = e[k];
        for (int k = 0; k < 15; k++) m->c[CR + k] = e[64 + k];
        for (int k = 0; k < 20; k++) m->c[CB + k] = e[79 + k];
        render(m);
        memcpy(px, m->tile, 256);
        m->pixel_gen[i] = m->quant_gen;
    }
    m->cache_last = i;
    return 1;
}

// MARK: 完整更新裡的各種小塊
static void two_colors(bits *b, uint32_t *t, uint32_t a, uint32_t z) {
    uint32_t rows = get(b, 8);
    for (int r = 0; r < 8; r++) {
        uint32_t v = rows >> (7 - r) & 1 ? 255 : get(b, 8);
        for (int c = 0; c < 8; c++) t[r * 8 + c] = v >> (7 - c) & 1 ? a : z;
    }
}
static uint32_t color20(bits *b) {
    int y = (int)get(b, 8), cb = (int)get(b, 6) << 2, cr = (int)get(b, 6) << 2;
    return rgb(y + cr_r(cr), y + g_of(cb, cr), y + cb_b(cb));
}
static void full_dct(rok_mvs *m, bits *b, int t1, int t2, int at, int prev) {
    int16_t *c = m->c, *s = m->last;
    memset(c, 0, sizeof m->c);
    if (bit(b)) {
        if (prev >= 0) { memcpy(c, s, 128); c[CB] = s[CB]; c[CR] = s[CR]; m->desc[at] = m->desc[prev]; }
    } else {
        int same = (int)bit(b), t = bit(b) ? t2 : t1;
        if (!same) {
            int d = dc_rice(b); c[CB] = (int16_t)((((s[CB] + (s[CB] < 0)) >> 1) - d) * 2);
            d = dc_rice(b); c[CR] = (int16_t)((((s[CR] + (s[CR] < 0)) >> 1) - d) * 2);
        } else { c[CB] = s[CB]; c[CR] = s[CR]; }
        c[0] = (int16_t)(s[0] - dc_rice(b));
        int z = 1;
        while (z < 64) {
            if (bit(b)) { c[z] = (int16_t)((z <= 5 ? ac_rice_low(b) : ac_rice(b)) * step_for(z, t)); z++; }
            else {
                uint32_t mode = get(b, 2);
                if (mode == 1) {
                    if (!bit(b)) break;
                    int ext = (int)get(b, 2);
                    if (ext < 3) z += ext + 3;
                    else {
                        int run = 6;
                        for (;;) { int k = (int)get(b, 3); run += k; if (k < 7 || run + z >= 64) break; }
                        z += run;
                    }
                } else { if (mode) c[z] = (int16_t)(mode == 2 ? step_for(z, t) : -step_for(z, t)); z++; }
            }
            if (past(b)) return;
        }
        tile_desc *d = m->desc + at;
        d->threshold = (uint8_t)t;
        for (int i = 0; i < 64; i++) d->y[i] = (int8_t)c[i];
        d->cb = (int8_t)c[CB]; d->cr = (int8_t)c[CR]; d->valid = 1;
    }
    memcpy(s, c, sizeof m->last);
    render(m);
}

static inline void put(const rok_mvs *m, uint32_t *fb, int x, int y, int w, int h) {
    uint32_t *d = fb + (size_t)y * m->fbw + x; const uint32_t *s = m->tile;
    if (w == 8) for (int r = 0; r < h; r++, d += m->fbw, s += 8) memcpy(d, s, 32);
    else for (int r = 0; r < h; r++, d += m->fbw, s += 8) memcpy(d, s, (size_t)w * 4);
}
static inline void copy(const rok_mvs *m, uint32_t *fb, int sx, int sy, int x, int y, int w, int h) {
    if (sx < 0 || sy < 0 || sx >= m->fbw) return;
    if (w > m->fbw - sx) w = m->fbw - sx;
    for (int r = 0; r < h && sy + r < m->fbh; r++)
        memmove(fb + (size_t)(y + r) * m->fbw + x, fb + (size_t)(sy + r) * m->fbw + sx, (size_t)w * 4);
}
static inline void grow(int d[4], int x, int y, int w, int h) {
    if (x < d[0]) d[0] = x;
    if (y < d[1]) d[1] = y;
    if (x + w > d[2]) d[2] = x + w;
    if (y + h > d[3]) d[3] = y + h;
}

static int full_update(rok_mvs *m, const uint8_t *data, size_t n, uint32_t *fb, int x, int y, int w, int h, int dirty[4]) {
    if (n < 6) return -1;
    int t1 = data[1], t2 = data[2];
    size_t body = (size_t)data[3] << 16 | (size_t)data[4] << 8 | data[5];
    if (body < 6 || body > n) return -1;
    bits H, B;
    bits_init(&H, data + 6, body - 6); bits_init(&B, data + body, n - body);
    bit(&H);
    m->seq++;
    memset(m->last, 0, sizeof m->last);
    m->solid = 0xFF000000u; m->two_a = 0xFFFFFFFFu; m->two_b = rgb(181, 213, 254);
    int nx = (w + 7) / 8, ny = (h + 7) / 8, all = nx * ny, prev = -1, px = x, py = y, i = 0;
    while (i < all) {
        int type = (int)get(&H, 3), count = 1;
        if (bit(&H)) {
            int v = (int)get(&H, 4);
            if (v < 15) count = v + 2;
            else {
                int a = (int)get(&H, 8), k = a & 127;
                if (a & 128) { int b2 = (int)get(&H, 8); k |= (b2 & 127) << 7; if (b2 & 128) k |= (int)get(&H, 8) << 14; }
                count = k + 17;
            }
        }
        if (past(&H)) return -1;
        for (; count > 0 && i < all; count--, i++) {
            int cx = x + i % nx * 8, cy = y + i / nx * 8, cw = x + w - cx, ch = y + h - cy;
            if (cw > 8) cw = 8;
            if (ch > 8) ch = 8;
            int at = (cy >> 3) * m->tx + (cx >> 3), draw = 1;
            tile_desc *d = m->desc + at;
            d->seq = m->seq; d->ref = -1;
            switch (type) {
                case 0: for (int k = 0; k < 64; k++) m->tile[k] = 0xFFFFFFFFu; break;
                case 1: d->ref = at - 1; d->mx = (int16_t)px; d->my = (int16_t)py; copy(m, fb, px, py, cx, cy, cw, ch); draw = 0; break;
                case 2: d->ref = at - m->tx; d->mx = (int16_t)cx; d->my = (int16_t)(cy - 8); copy(m, fb, cx, cy - 8, cx, cy, cw, ch); draw = 0; break;
                case 3: two_colors(&B, m->tile, 0xFFFFFFFFu, 0xFF000000u); break;
                case 4: {
                    uint32_t two = bit(&B), reuse = bit(&B);
                    if (!two) { if (!reuse) m->solid = color20(&B); for (int k = 0; k < 64; k++) m->tile[k] = m->solid; }
                    else { if (!reuse) { m->two_a = color20(&B); m->two_b = color20(&B); } two_colors(&B, m->tile, m->two_a, m->two_b); }
                    break;
                }
                case 5: full_dct(m, &B, t1, t2, at, prev); prev = at; break;
                case 6: draw = from_cache(m, (int)get(&B, 16)); break;
                default: draw = from_cache(m, (m->cache_last + 1) & 0xFFFF);
            }
            if (past(&B)) return -1;
            if (draw) put(m, fb, cx, cy, cw, ch);
            px = cx; py = cy;
        }
    }
    grow(dirty, x, y, w, h);
    return get(&H, 8) == 0x6d && get(&B, 8) == 0x6d ? 0 : 1;
}

static inline int near_value(bits *b, int prev, int n) {
    if (prev == 0) return i8(dc_rice(b));
    int d = (int)get(b, n);
    return i8(prev >= 0 ? prev + d : prev - d);
}
static int chroma_dc(bits *b, int base) {
    int v = (int)bit(b);
    if (base) return i8(base >= 0 ? base + v : base - v);
    return v ? (bit(b) ? -1 : 1) : 0;
}
static int partial_dct(rok_mvs *m, bits *b, int at, int crn, int cbn) {
    const tile_desc *d = m->desc + at;
    if (!d->valid) return -1;
    int16_t *c = m->c;
    memset(c, 0, sizeof m->c);
    int t = d->threshold;
    c[0] = d->y[0];
    int ac = (int)get(b, 6), end = ac + 1, low = end < t ? end : t, z = 1;
    // 蘋果的寫法:基準值從 1 開始依序往後讀,跟寫入的位置各走各的 (門檻是 0 時兩者會差一格)
    int from = 1;
    int8_t e[ENTRY] = {0};
    int ep = 1;
    e[0] = d->y[0];
#define BASE (from < 64 ? d->y[from] : 0)
#define KEEP(v) do { int q = (v); if (z < 192) c[z] = (int16_t)q; if (ep < ENTRY) e[ep++] = (int8_t)q; } while (0)
    for (; z < low; z++) {
        int p = BASE; from++;
        if (t < 15) KEEP(near_value(b, p, 3));
        else if (p == 0) KEEP(bit(b) ? (bit(b) ? -1 : 1) : 0);
        else { int k = (int)bit(b); KEEP(i8(p >= 0 ? p + k : p - k)); }
    }
    if (ac >= t) for (z = t; z < end; z++) { int p = BASE; from++; KEEP(near_value(b, p, t < 15 ? 4 : 3)); }
#undef BASE
#undef KEEP
    c[CR] = (int16_t)chroma_dc(b, d->cr); huff_ac(m, b, CR, crn);
    c[CB] = (int16_t)chroma_dc(b, d->cb); huff_ac(m, b, CB, cbn);
    if (past(b)) return -1;
    for (int k = 0; k < 15; k++) e[64 + k] = (int8_t)c[CR + k];
    for (int k = 0; k < 20; k++) e[79 + k] = (int8_t)c[CB + k];
    render(m);
    if (++m->cache_write == SLOTS) m->cache_write = 1;
    m->cache_count++;
    memcpy(m->cache + (size_t)m->cache_write * ENTRY, e, ENTRY);
    m->pixel_gen[m->cache_write] = 0;
    return 0;
}
static int partial_update(rok_mvs *m, const uint8_t *data, size_t n, uint32_t *fb, int x, int y, int w, int h, int dirty[4]) {
    if (n < 3) return -1;
    int crn = data[1] < 64 ? data[1] : 64, cbn = data[2] < 64 ? data[2] : 64;
    bits B; bits_init(&B, data + 3, n - 3);
    int nx = (w + 7) / 8, ny = (h + 7) / 8;
    for (int r = 0; r < ny; r++) for (int k = 0; k < nx; k++) {
        int cx = x + k * 8, cy = y + r * 8, cw = x + w - cx, ch = y + h - cy;
        if (cw > 8) cw = 8;
        if (ch > 8) ch = 8;
        int at = (cy >> 3) * m->tx + (cx >> 3), type = (int)get(&B, 2);
        if (type == 0) { if (past(&B)) return -1; continue; }
        if (type == 1) { if (partial_dct(m, &B, at, crn, cbn)) return -1; put(m, fb, cx, cy, cw, ch); }
        else if (type == 2) {
            const tile_desc *d = m->desc + at;
            if (d->ref < 0 || d->ref >= m->total || d->seq != m->desc[d->ref].seq) continue;
            copy(m, fb, d->mx, d->my, cx, cy, cw, ch);
        } else {
            int i = bit(&B) ? (m->cache_last + 1) & 0xFFFF : (int)get(&B, 16);
            if (past(&B)) return -1;
            if (!from_cache(m, i)) continue;
            put(m, fb, cx, cy, cw, ch);
        }
        grow(dirty, cx, cy, cw, ch);
    }
    return get(&B, 8) == 0x6d && get(&B, 8) == 0x76 && get(&B, 8) == 0x73 ? 0 : 1;
}

int rok_mvs_decode(rok_mvs *m, const uint8_t *data, size_t n, uint32_t *fb, int fbw, int fbh, int x, int y, int w, int h, int dirty[4]) {
    dirty[0] = fbw; dirty[1] = fbh; dirty[2] = 0; dirty[3] = 0;
    if (!m || n < 1) return -1;
    if (fbw != m->fbw || fbh != m->fbh) {
        m->fbw = fbw; m->fbh = fbh;
        m->tx = (fbw + 7) / 8; m->total = m->tx * ((fbh + 7) / 8);
        free(m->desc);
        m->desc = calloc((size_t)m->total, sizeof *m->desc);
        if (!m->desc) { m->fbw = 0; return -1; }
        for (int i = 0; i < m->total; i++) m->desc[i].ref = -1;
    }
    if (data[0] == 2) {
        if (n != 129) return -1;
        memcpy(m->qy, data + 1, 64); memcpy(m->qc, data + 65, 64);
        m->quant_gen++;
        return 0;
    }
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > fbw || y + h > fbh) return -1;
    if (data[0] == 0) return full_update(m, data, n, fb, x, y, w, h, dirty);
    if (data[0] == 1) return partial_update(m, data, n, fb, x, y, w, h, dirty);
    return -1;
}
