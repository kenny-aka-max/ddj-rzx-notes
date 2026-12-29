/* A baseline JPEG (4:2:0) encoder for the screens: reads the BGRA canvas
 * directly, and skips the transform for blocks of one value, which is most of
 * these pictures. Quantisation tables are the ones from the JPEG standard, Annex K. */
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <cpuid.h>
#include <string.h>

static const uint8_t JZ[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
static const uint8_t JQ[2][64] = {
    {16,11,10,16,24,40,51,61,12,12,14,19,26,58,60,55,14,13,16,24,40,57,69,56,14,17,22,29,51,87,80,62,
     18,22,37,56,68,109,103,77,24,35,55,64,81,104,113,92,49,64,78,87,103,121,120,101,72,92,95,98,112,100,103,99},
    {17,18,24,47,99,99,99,99,18,21,26,66,99,99,99,99,24,26,56,99,99,99,99,99,47,66,99,99,99,99,99,99,
     99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99}};
/* One encoder, built twice: for any 64-bit PC, and again with AVX2 for the
 * processors that have it. Everything marked J_INLINE is copied into both, so a
 * change here changes both, and their output must stay byte for byte the same. */
#define J_INLINE static inline __attribute__((always_inline))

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

/* A picture is coded in two passes: first into symbols (kept in a list and
 * counted), then, with Huffman tables made for those counts, into bits. The
 * pixels come out exactly the same as with fixed tables, in fewer bytes. */
typedef struct { uint32_t *at; uint32_t freq[4][257]; } JSyms;   /* tables: DC luma, chroma, AC luma, chroma */

J_INLINE void j_sym(JSyms *s, int table, int sym, int extra) {
    s->freq[table][sym]++;
    *s->at++ = (uint32_t)table << 24 | (uint32_t)sym << 16 | (uint32_t)extra;
}

J_INLINE void j_value(JSyms *s, int table, int run, int v) {
    int mag = v < 0 ? -v : v, size = mag ? 32 - __builtin_clz((unsigned)mag) : 0;
    j_sym(s, table, run << 4 | size, (v < 0 ? v - 1 : v) & ((1 << size) - 1));
}

/* Code lengths of at most 16 bits for these counts (JPEG standard, K.2):
 * bits[l - 1] codes of length l, for the symbols in val. Returns their number. */
static int j_optimal(uint32_t *freq, uint8_t *bits, uint8_t *val) {
    int size[257] = {0}, other[257], count[33] = {0}, used[257], n = 0;
    freq[256] = 1;                      /* so that no code is all ones */
    for (int i = 0; i < 257; i++) { other[i] = -1; if (freq[i]) used[n++] = i; }
    for (;;) {
        int a = -1, b = -1;             /* the two rarest */
        for (int k = 0; k < n; k++) {
            int i = used[k];
            if (!freq[i]) continue;
            if (a < 0 || freq[i] <= freq[a]) { b = a; a = i; }
            else if (b < 0 || freq[i] <= freq[b]) b = i;
        }
        if (b < 0) break;
        freq[a] += freq[b];
        freq[b] = 0;
        for (size[a]++; other[a] >= 0; ) { a = other[a]; size[a]++; }
        other[a] = b;
        for (size[b]++; other[b] >= 0; ) { b = other[b]; size[b]++; }
    }
    for (int k = 0; k < n; k++) count[size[used[k]] > 32 ? 32 : size[used[k]]]++;
    for (int i = 32; i > 16; i--)       /* shorten the codes that are too long */
        while (count[i] > 0) {
            int j = i - 2;
            while (!count[j]) j--;
            count[i] -= 2; count[i - 1]++; count[j + 1] += 2; count[j]--;
        }
    int longest = 16;
    while (!count[longest]) longest--;
    count[longest]--;                   /* the reserved symbol */
    for (int l = 1; l <= 16; l++) bits[l - 1] = (uint8_t)count[l];
    int total = 0;
    for (int l = 1; l <= 32; l++)
        for (int k = 0; k < n; k++)
            if (used[k] < 256 && size[used[k]] == l) val[total++] = (uint8_t)used[k];
    return total;
}

/* Eight lanes at a time: the compiler turns these into the processor's vector
 * instructions (SSE2, which every 64-bit PC has). */
typedef float JF8 __attribute__((vector_size(32)));
typedef int32_t JI8 __attribute__((vector_size(32)));
typedef uint32_t JU8 __attribute__((vector_size(32)));
typedef int16_t JS8 __attribute__((vector_size(16)));

/* AAN forward DCT, down all eight columns together */
J_INLINE void j_dct(JF8 *d) {
    JF8 t0 = d[0] + d[7], t7 = d[0] - d[7], t1 = d[1] + d[6], t6 = d[1] - d[6];
    JF8 t2 = d[2] + d[5], t5 = d[2] - d[5], t3 = d[3] + d[4], t4 = d[3] - d[4];
    JF8 a = t0 + t3, c = t0 - t3, e = t1 + t2, f = t1 - t2;
    d[0] = a + e; d[4] = a - e;
    JF8 z1 = (f + c) * 0.707106781f;
    d[2] = c + z1; d[6] = c - z1;
    a = t4 + t5; e = t5 + t6; f = t6 + t7;
    JF8 z5 = (a - f) * 0.382683433f, z2 = a * 0.541196100f + z5, z4 = f * 1.306562965f + z5, z3 = e * 0.707106781f;
    JF8 z11 = t7 + z3, z13 = t7 - z3;
    d[5] = z13 + z2; d[3] = z13 - z2; d[1] = z11 + z4; d[7] = z11 - z4;
}

J_INLINE void j_transpose(JF8 *r) {
    JF8 a[8], b[8];
    for (int i = 0; i < 8; i += 2) {
        a[i] = __builtin_shufflevector(r[i], r[i + 1], 0, 8, 1, 9, 4, 12, 5, 13);
        a[i + 1] = __builtin_shufflevector(r[i], r[i + 1], 2, 10, 3, 11, 6, 14, 7, 15);
    }
    for (int i = 0; i < 8; i += 4)
        for (int k = 0; k < 2; k++) {
            b[i + 2 * k] = __builtin_shufflevector(a[i + k], a[i + k + 2], 0, 1, 8, 9, 4, 5, 12, 13);
            b[i + 2 * k + 1] = __builtin_shufflevector(a[i + k], a[i + k + 2], 2, 3, 10, 11, 6, 7, 14, 15);
        }
    for (int i = 0; i < 4; i++) {
        r[i] = __builtin_shufflevector(b[i], b[i + 4], 0, 1, 2, 3, 8, 9, 10, 11);
        r[i + 4] = __builtin_shufflevector(b[i], b[i + 4], 4, 5, 6, 7, 12, 13, 14, 15);
    }
}

J_INLINE void j_block(JSyms *s, const int16_t *px, const float *scale, float dc_scale, int *dc, int chroma) {
    JS8 rows[8], differ = {0};
    memcpy(rows, px, sizeof(rows));
    for (int i = 0; i < 8; i++) differ |= rows[i] ^ px[0];
    uint64_t any[2];
    memcpy(any, &differ, sizeof(any));
    if (!(any[0] | any[1])) {                   /* one value: only the DC term */
        float v = px[0] * 64 * dc_scale;
        int q = (int)(v < 0 ? v - 0.5f : v + 0.5f);
        j_value(s, chroma, 0, q - *dc);
        *dc = q;
        j_sym(s, 2 + chroma, 0, 0);
        return;
    }
    JF8 f[8];
    for (int i = 0; i < 8; i++) f[i] = __builtin_convertvector(__builtin_convertvector(rows[i], JI8), JF8);
    j_transpose(f); j_dct(f);                   /* along the rows */
    j_transpose(f); j_dct(f);                   /* then the columns */
    int32_t n[64];
    for (int i = 0; i < 8; i++) {
        JF8 by, v;
        memcpy(&by, scale + 8 * i, sizeof(by));
        v = f[i] * by;
        JI8 half = (JI8)((JF8){0} + 0.5f) | ((JI8)v & (int32_t)0x80000000);   /* half, with v's sign */
        JI8 r = __builtin_convertvector(v + (JF8)half, JI8);
        memcpy(n + 8 * i, &r, sizeof(r));
    }
    int q[64], last = 0;
    for (int i = 0; i < 64; i++) {
        q[i] = n[JZ[i]];
        if (q[i]) last = i;
    }
    j_value(s, chroma, 0, q[0] - *dc);
    *dc = q[0];
    int run = 0;
    for (int i = 1; i <= last; i++) {
        if (!q[i]) { run++; continue; }
        for (; run > 15; run -= 16) j_sym(s, 2 + chroma, 0xF0, 0);
        j_value(s, 2 + chroma, run, q[i]);
        run = 0;
    }
    if (last != 63) j_sym(s, 2 + chroma, 0, 0);
}

/* 1 keeps colour for every pixel (4:4:4): coloured text and edges stay sharp.
 * 0 shares it between each 2x2 pixels (4:2:0): smaller and quicker. */
static __thread int g_jpeg_full = 1;    /* set by each screen's thread */

J_INLINE unsigned j_encode(const uint32_t *px, int w, int h, int quality, uint8_t *out, unsigned cap) {
    static const float AAN[8] = {1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f};
    uint8_t quant[2][64], *p = out;
    float scale[2][64];
    int pct = quality < 50 ? 5000 / quality : 200 - 2 * quality;
    if (cap < 1024) return 0;
    for (int t = 0; t < 2; t++) {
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
    J8(1); J8(g_jpeg_full ? 0x11 : 0x22); J8(0); J8(2); J8(0x11); J8(1); J8(3); J8(0x11); J8(1);
    /* first pass: every block into symbols */
    static __thread uint32_t *list;
    static __thread size_t room;
    size_t most = (size_t)w * h * 3 + 64;
    if (room < most) { free(list); list = malloc(most * sizeof(*list)); room = list ? most : 0; }
    if (!list) return 0;
    JSyms syms;
    memset(syms.freq, 0, sizeof(syms.freq));
    syms.at = list;
    int dc[3] = {0, 0, 0};
    if (g_jpeg_full)
        for (int my = 0; my < h; my += 8)
            for (int mx = 0; mx < w; mx += 8) {
                int16_t y[64], cb[64], cr[64];
                const uint32_t *row = px + (size_t)my * w + mx;
                for (int j = 0; j < 8; j++) {
                    JU8 c;
                    memcpy(&c, row + (size_t)j * w, sizeof(c));
                    JI8 r = (JI8)(c >> 16 & 255u), g = (JI8)(c >> 8 & 255u), bl = (JI8)(c & 255u);
                    JS8 l = __builtin_convertvector(((19595 * r + 38470 * g + 7471 * bl + 32768) >> 16) - 128, JS8);
                    JS8 u = __builtin_convertvector((-11056 * r - 21712 * g + 32768 * bl) >> 16, JS8);
                    JS8 v = __builtin_convertvector((32768 * r - 27440 * g - 5328 * bl) >> 16, JS8);
                    memcpy(y + 8 * j, &l, sizeof(l));
                    memcpy(cb + 8 * j, &u, sizeof(u));
                    memcpy(cr + 8 * j, &v, sizeof(v));
                }
                j_block(&syms, y, scale[0], scale[0][0], &dc[0], 0);
                j_block(&syms, cb, scale[1], scale[1][0], &dc[1], 1);
                j_block(&syms, cr, scale[1], scale[1][0], &dc[2], 1);
            }
    else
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
                for (int j = 0; j < 16; j += 2) {
                    JI8 sum[3][2];              /* red, green, blue of each pair of rows */
                    for (int half = 0; half < 2; half++)
                        for (int k = 0; k < 2; k++) {
                            JU8 c;
                            memcpy(&c, row + (size_t)(j + k) * w + 8 * half, sizeof(c));
                            JI8 r = (JI8)(c >> 16 & 255u), g = (JI8)(c >> 8 & 255u), bl = (JI8)(c & 255u);
                            JI8 l = ((19595 * r + 38470 * g + 7471 * bl + 32768) >> 16) - 128;
                            JS8 s = __builtin_convertvector(l, JS8);
                            memcpy(&y[((j + k) >> 3) * 2 + half][((j + k) & 7) * 8], &s, sizeof(s));
                            sum[0][half] = k ? sum[0][half] + r : r;
                            sum[1][half] = k ? sum[1][half] + g : g;
                            sum[2][half] = k ? sum[2][half] + bl : bl;
                        }
                    JI8 p[3];                   /* and of each 2x2 square */
                    for (int c = 0; c < 3; c++)
                        p[c] = __builtin_shufflevector(sum[c][0], sum[c][1], 0, 2, 4, 6, 8, 10, 12, 14) +
                               __builtin_shufflevector(sum[c][0], sum[c][1], 1, 3, 5, 7, 9, 11, 13, 15);
                    JS8 u = __builtin_convertvector((-11056 * p[0] - 21712 * p[1] + 32768 * p[2]) >> 18, JS8);
                    JS8 v = __builtin_convertvector((32768 * p[0] - 27440 * p[1] - 5328 * p[2]) >> 18, JS8);
                    memcpy(cb + j * 4, &u, sizeof(u));
                    memcpy(cr + j * 4, &v, sizeof(v));
                }
            for (int k = 0; k < 4; k++) j_block(&syms, y[k], scale[0], scale[0][0], &dc[0], 0);
            j_block(&syms, cb, scale[1], scale[1][0], &dc[1], 1);
            j_block(&syms, cr, scale[1], scale[1][0], &dc[2], 1);
        }
    /* the tables for these symbols, then the second pass */
    JHuff huff[4];
    for (int t = 0; t < 4; t++) {
        uint8_t bits[16], val[256];
        int n = j_optimal(syms.freq[t], bits, val);
        if (p + 512 > out + cap) return 0;
        J16(0xFFC4); J16(2 + 17 + n); J8((t >> 1) << 4 | (t & 1));
        memcpy(p, bits, 16); p += 16; memcpy(p, val, n); p += n;
        memset(&huff[t], 0, sizeof(huff[t]));
        j_huff(&huff[t], bits, val);
    }
    J16(0xFFDA); J16(12); J8(3); J8(1); J8(0); J8(2); J8(0x11); J8(3); J8(0x11); J8(0); J8(63); J8(0);
    JBits b = {p, out + cap - 4, 0, 0};
    for (const uint32_t *s = list; s < syms.at; s++) {
        int t = *s >> 24, sym = *s >> 16 & 255, size = sym & 15;      /* DC symbols are sizes */
        j_put(&b, (uint32_t)huff[t].code[sym] << size | (*s & 0xFFFF), huff[t].len[sym] + size);
        if (b.p + 2 > b.end) return 0;
    }
    if (b.p + 2 > b.end) return 0;
    if (b.n) j_put(&b, (1u << (8 - b.n)) - 1, 8 - b.n);
    p = b.p;
    J16(0xFFD9);
    return (unsigned)(p - out);
#undef J8
#undef J16
}

__attribute__((target("avx2")))
static unsigned j_encode_avx2(const uint32_t *px, int w, int h, int quality, uint8_t *out, unsigned cap) {
    return j_encode(px, w, h, quality, out, cap);
}

static unsigned j_encode_sse2(const uint32_t *px, int w, int h, int quality, uint8_t *out, unsigned cap) {
    return j_encode(px, w, h, quality, out, cap);
}

static int g_jpeg_avx2 = -1;            /* -1 not looked yet; 0 also from avx2=0 in rzx.ini */

/* the processor has AVX2 and Windows saves its registers */
static int j_has_avx2(void) {
    unsigned a, b, c, d, lo, hi;
    if (!__get_cpuid(1, &a, &b, &c, &d) || !(c & 1u << 27) || !(c & 1u << 28)) return 0;   /* OSXSAVE, AVX */
    __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    if ((lo & 6) != 6) return 0;
    return __get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & 1u << 5);
}

/* px is w*h 0x00RRGGBB, w and h multiples of 16. Returns the length, 0 if it did not fit. */
static unsigned rzx_jpeg(const uint32_t *px, int w, int h, int quality, uint8_t *out, unsigned cap) {
    if (g_jpeg_avx2 < 0) {
        g_jpeg_avx2 = j_has_avx2();
    }
    return (g_jpeg_avx2 ? j_encode_avx2 : j_encode_sse2)(px, w, h, quality, out, cap);
}
