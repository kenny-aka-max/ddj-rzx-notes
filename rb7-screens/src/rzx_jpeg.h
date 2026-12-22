/* A baseline JPEG (4:2:0) encoder for the screens: reads the BGRA canvas
 * directly, and skips the transform for blocks of one value, which is most of
 * these pictures. Tables are the ones from the JPEG standard, Annex K. */
#pragma once
#include <stdint.h>
#include <string.h>

static const uint8_t JZ[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
static const uint8_t JQ[2][64] = {
    {16,11,10,16,24,40,51,61,12,12,14,19,26,58,60,55,14,13,16,24,40,57,69,56,14,17,22,29,51,87,80,62,
     18,22,37,56,68,109,103,77,24,35,55,64,81,104,113,92,49,64,78,87,103,121,120,101,72,92,95,98,112,100,103,99},
    {17,18,24,47,99,99,99,99,18,21,26,66,99,99,99,99,24,26,56,99,99,99,99,99,47,66,99,99,99,99,99,99,
     99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99}};
static const uint8_t DC_BITS[2][16] = {{0,1,5,1,1,1,1,1,1}, {0,3,1,1,1,1,1,1,1,1,1}};
static const uint8_t DC_VAL[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t AC_BITS[2][16] = {{0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125}, {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119}};
static const uint8_t AC_VAL[2][162] = {
    {0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,
     0x23,0x42,0xB1,0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,
     0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,
     0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
     0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,
     0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,
     0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA},
    {0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,
     0xA1,0xB1,0xC1,0x09,0x23,0x33,0x52,0xF0,0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,0xE1,0x25,0xF1,0x17,0x18,0x19,0x1A,0x26,
     0x27,0x28,0x29,0x2A,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,
     0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82,0x83,0x84,0x85,0x86,0x87,
     0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,
     0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,
     0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA}};

typedef struct { uint16_t code[256]; uint8_t len[256]; } JHuff;
typedef struct { uint8_t *p, *end; uint64_t acc; int n; } JBits;

static void j_huff(JHuff *h, const uint8_t *bits, const uint8_t *val) {
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++, code <<= 1)
        for (int i = 0; i < bits[l - 1]; i++, k++, code++) { h->code[val[k]] = (uint16_t)code; h->len[val[k]] = (uint8_t)l; }
}

static inline void j_put(JBits *b, uint32_t code, int len) {
    b->acc = b->acc << len | code;
    b->n += len;
    while (b->n >= 8 && b->p + 2 <= b->end) {
        uint8_t c = (uint8_t)(b->acc >> (b->n - 8));
        *b->p++ = c;
        if (c == 0xFF) *b->p++ = 0;
        b->n -= 8;
    }
}

static inline void j_value(JBits *b, const JHuff *h, int run, int v) {
    int mag = v < 0 ? -v : v, size = mag ? 32 - __builtin_clz((unsigned)mag) : 0;
    int sym = run << 4 | size;
    j_put(b, h->code[sym], h->len[sym]);
    if (size) j_put(b, (uint32_t)(v < 0 ? v - 1 : v) & ((1u << size) - 1), size);
}

/* AAN forward DCT, one dimension */
static inline void j_dct(float *d, int s) {
    float t0 = d[0] + d[7 * s], t7 = d[0] - d[7 * s], t1 = d[s] + d[6 * s], t6 = d[s] - d[6 * s];
    float t2 = d[2 * s] + d[5 * s], t5 = d[2 * s] - d[5 * s], t3 = d[3 * s] + d[4 * s], t4 = d[3 * s] - d[4 * s];
    float a = t0 + t3, c = t0 - t3, e = t1 + t2, f = t1 - t2;
    d[0] = a + e; d[4 * s] = a - e;
    float z1 = (f + c) * 0.707106781f;
    d[2 * s] = c + z1; d[6 * s] = c - z1;
    a = t4 + t5; e = t5 + t6; f = t6 + t7;
    float z5 = (a - f) * 0.382683433f, z2 = a * 0.541196100f + z5, z4 = f * 1.306562965f + z5, z3 = e * 0.707106781f;
    float z11 = t7 + z3, z13 = t7 - z3;
    d[5 * s] = z13 + z2; d[3 * s] = z13 - z2; d[s] = z11 + z4; d[7 * s] = z11 - z4;
}

static void j_block(JBits *b, const int16_t *px, const float *scale, float dc_scale, int *dc, const JHuff *hd, const JHuff *ha) {
    int same = 1;
    for (int i = 1; i < 64 && same; i++) same = px[i] == px[0];
    if (same) {                                 /* one value: only the DC term */
        float v = px[0] * 64 * dc_scale;
        int q = (int)(v < 0 ? v - 0.5f : v + 0.5f);
        j_value(b, hd, 0, q - *dc);
        *dc = q;
        j_put(b, ha->code[0], ha->len[0]);
        return;
    }
    float f[64];
    for (int i = 0; i < 64; i++) f[i] = px[i];
    for (int i = 0; i < 64; i += 8) j_dct(f + i, 1);
    for (int i = 0; i < 8; i++) j_dct(f + i, 8);
    int q[64], last = 0;
    for (int i = 0; i < 64; i++) {
        float v = f[JZ[i]] * scale[JZ[i]];
        q[i] = (int)(v + (v < 0 ? -0.5f : 0.5f));
        if (q[i]) last = i;
    }
    j_value(b, hd, 0, q[0] - *dc);
    *dc = q[0];
    int run = 0;
    for (int i = 1; i <= last; i++) {
        if (!q[i]) { run++; continue; }
        for (; run > 15; run -= 16) j_put(b, ha->code[0xF0], ha->len[0xF0]);
        j_value(b, ha, run, q[i]);
        run = 0;
    }
    if (last != 63) j_put(b, ha->code[0], ha->len[0]);
}

/* px is w*h 0x00RRGGBB, w and h multiples of 16. Returns the length, 0 if it did not fit. */
static unsigned rzx_jpeg(const uint32_t *px, int w, int h, int quality, uint8_t *out, unsigned cap) {
    static const float AAN[8] = {1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f};
    JHuff hd[2] = {0}, ha[2] = {0};
    uint8_t quant[2][64], *p = out;
    float scale[2][64];
    int pct = quality < 50 ? 5000 / quality : 200 - 2 * quality;
    if (cap < 1024) return 0;
    for (int t = 0; t < 2; t++) {
        j_huff(&hd[t], DC_BITS[t], DC_VAL);
        j_huff(&ha[t], AC_BITS[t], AC_VAL[t]);
        for (int i = 0; i < 64; i++) {
            int v = (JQ[t][i] * pct + 50) / 100;
            quant[t][i] = (uint8_t)(v < 1 ? 1 : v > 255 ? 255 : v);
            scale[t][i] = 1.0f / (quant[t][i] * AAN[i / 8] * AAN[i % 8] * 8.0f);
        }
    }
#define J8(v) (*p++ = (uint8_t)(v))
#define J16(v) (J8((v) >> 8), J8(v))
    J16(0xFFD8);
    J16(0xFFE0); J16(16); memcpy(p, "JFIF\0\1\1\0\0\1\0\1\0\0", 14); p += 14;
    for (int t = 0; t < 2; t++) {
        J16(0xFFDB); J16(67); J8(t);
        for (int i = 0; i < 64; i++) J8(quant[t][JZ[i]]);
    }
    J16(0xFFC0); J16(17); J8(8); J16(h); J16(w); J8(3);
    J8(1); J8(0x22); J8(0); J8(2); J8(0x11); J8(1); J8(3); J8(0x11); J8(1);
    for (int t = 0; t < 2; t++) {
        J16(0xFFC4); J16(2 + 17 + 12); J8(t); memcpy(p, DC_BITS[t], 16); p += 16; memcpy(p, DC_VAL, 12); p += 12;
        J16(0xFFC4); J16(2 + 17 + 162); J8(0x10 | t); memcpy(p, AC_BITS[t], 16); p += 16; memcpy(p, AC_VAL[t], 162); p += 162;
    }
    J16(0xFFDA); J16(12); J8(3); J8(1); J8(0); J8(2); J8(0x11); J8(3); J8(0x11); J8(0); J8(63); J8(0);

    JBits b = {p, out + cap - 4, 0, 0};
    int dc[3] = {0, 0, 0};
    for (int my = 0; my < h; my += 16)
        for (int mx = 0; mx < w; mx += 16) {
            int16_t y[4][64], cb[64], cr[64];
            const uint32_t *row = px + (size_t)my * w + mx;
            uint32_t first = row[0], diff = 0;
            for (int j = 0; j < 16; j++)
                for (int i = 0; i < 16; i++) diff |= row[(size_t)j * w + i] ^ first;
            if (!diff) {                        /* the whole macroblock is one colour */
                int r = first >> 16 & 255, g = first >> 8 & 255, bl = first & 255;
                int16_t l = (int16_t)(((19595 * r + 38470 * g + 7471 * bl + 32768) >> 16) - 128);
                int16_t u = (int16_t)((-11056 * r - 21712 * g + 32768 * bl) >> 16), v = (int16_t)((32768 * r - 27440 * g - 5328 * bl) >> 16);
                for (int i = 0; i < 64; i++) { y[0][i] = y[1][i] = y[2][i] = y[3][i] = l; cb[i] = u; cr[i] = v; }
            } else
                for (int j = 0; j < 16; j += 2)
                    for (int i = 0; i < 16; i += 2) {
                        int rs = 0, gs = 0, bs = 0;
                        for (int k = 0; k < 4; k++) {
                            int yy = j + (k >> 1), xx = i + (k & 1);
                            uint32_t c = row[(size_t)yy * w + xx];
                            int r = c >> 16 & 255, g = c >> 8 & 255, bl = c & 255;
                            y[(yy >> 3) * 2 + (xx >> 3)][(yy & 7) * 8 + (xx & 7)] =
                                (int16_t)(((19595 * r + 38470 * g + 7471 * bl + 32768) >> 16) - 128);
                            rs += r; gs += g; bs += bl;
                        }
                        cb[j * 4 + i / 2] = (int16_t)((-11056 * rs - 21712 * gs + 32768 * bs) >> 18);
                        cr[j * 4 + i / 2] = (int16_t)((32768 * rs - 27440 * gs - 5328 * bs) >> 18);
                    }
            for (int k = 0; k < 4; k++) j_block(&b, y[k], scale[0], scale[0][0], &dc[0], &hd[0], &ha[0]);
            j_block(&b, cb, scale[1], scale[1][0], &dc[1], &hd[1], &ha[1]);
            j_block(&b, cr, scale[1], scale[1][0], &dc[2], &hd[1], &ha[1]);
            if (b.p + 2 > b.end) return 0;
        }
    if (b.n) j_put(&b, (1u << (8 - b.n)) - 1, 8 - b.n);
    p = b.p;
    J16(0xFFD9);
    return (unsigned)(p - out);
#undef J8
#undef J16
}
