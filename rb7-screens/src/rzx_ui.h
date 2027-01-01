/* The three screens: flat shapes and Windows fonts only, one colour per deck.
 * Middle (800x480): two decks. Sides: one deck each. Included by rzx_decks.h.
 * Touch areas in rzx_touch.h and rzx_search.h follow these positions. */
#pragma once

static const uint32_t UI_DECK[4] = { 0x1E90FF, 0xFF3B3B, 0x00C2A8, 0xA45CFF };
#define UI_CARD   0x0D0F12
#define UI_LINE   0x2C3038
#define UI_GREY   0x6E7682
#define UI_SOFT   0xB9BFC9
#define UI_WHITE  0xFFFFFF
#define UI_MASTER 0xF5C518
#define UI_RED    0xFF3B30
#define UI_SYNC   0x1E9BFF
static const uint32_t UI_HOT[8] = {0xD02020, 0x30A0E0, 0x20C020, 0x2040D0, 0x20C040, 0xE06020, 0x2020C0, 0xD0C020};

enum { W_LIGHT = 300, W_REG = 400, W_SEMI = 600, W_BOLD = 700 };
enum { AT_LEFT, AT_CENTER, AT_RIGHT };

/* ---- text ---- */
static __thread struct UiFont { int size, weight, ascent; HFONT font; } g_ui_font[128];

static const struct UiFont *ui_font(int size, int weight) {
    int k = 0;
    while (k < 127 && g_ui_font[k].font && (g_ui_font[k].size != size || g_ui_font[k].weight != weight)) k++;
    struct UiFont *f = &g_ui_font[k];
    if (!f->font) {
        f->size = size;
        f->weight = weight;
        f->font = CreateFontA(-size, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
        TEXTMETRICA tm;
        SelectObject(g_dc, f->font);
        GetTextMetricsA(g_dc, &tm);
        f->ascent = tm.tmAscent;
    }
    return f;
}

/* Writes utf8 on the baseline, cut off with "..." past max_w; returns its width. */
static int ui_text(int x, int base, int size, int weight, uint32_t rgb, int align, int max_w, const char *utf8) {
    wchar_t wide[256];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, 256)) return 0;
    const struct UiFont *f = ui_font(size, weight);
    SelectObject(g_dc, f->font);
    SIZE z = {0};
    GetTextExtentPoint32W(g_dc, wide, (int)wcslen(wide), &z);
    int w = z.cx < max_w ? z.cx : max_w;
    int left = align == AT_CENTER ? x - w / 2 : align == AT_RIGHT ? x - w : x;
    RECT r = { left, base - f->ascent, left + w, base - f->ascent + size * 2 };
    SetTextColor(g_dc, RGB(rgb >> 16, rgb >> 8 & 255, rgb & 255));
    DrawTextW(g_dc, wide, -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    GdiFlush();
    return w;
}

static int ui_width(int size, int weight, const char *utf8) {
    wchar_t wide[256];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, 256)) return 0;
    SelectObject(g_dc, ui_font(size, weight)->font);
    SIZE z = {0};
    GetTextExtentPoint32W(g_dc, wide, (int)wcslen(wide), &z);
    return z.cx;
}

static void ui_box(int x, int y, int w, int h, uint32_t c) {
    rzx_rect(x, y, w, 1, c);
    rzx_rect(x, y + h - 1, w, 1, c);
    rzx_rect(x, y, 1, h, c);
    rzx_rect(x + w - 1, y, 1, h, c);
}

static void ui_blend(int x0, int y0, int x1, int y1, uint32_t c, int of8) {
    for (int y = y0 < 0 ? 0 : y0; y < y1 && y < RZX_FRAME_H; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < RZX_FRAME_W; x++) {
            uint32_t *p = &g_px[y * RZX_FRAME_W + x], o = *p, out = 0;
            for (int s = 0; s < 24; s += 8)
                out |= ((((o >> s) & 255) * (8 - of8) + ((c >> s) & 255) * of8) / 8) << s;
            *p = out;
        }
}

/* ---- artwork (GDI+, which ships with Windows) ---- */
typedef struct { UINT32 version; void *callback; BOOL no_thread, no_codecs; } RzxGdipInput;
int __stdcall GdiplusStartup(ULONG_PTR *, const RzxGdipInput *, void *);
int __stdcall GdipLoadImageFromFile(const WCHAR *, void **);
int __stdcall GdipDisposeImage(void *);
int __stdcall GdipCreateFromHDC(HDC, void **);
int __stdcall GdipDrawImageRectI(void *, void *, int, int, int, int);
int __stdcall GdipDeleteGraphics(void *);

/* where artwork was drawn: light appearance leaves those pixels alone */
static __thread int g_art_rect[32][4], g_art_n;

static void ui_art(int deck, const char *path, int x, int y, int w, int h) {
    if (g_art_n < 32) { int *r = g_art_rect[g_art_n++]; r[0] = x; r[1] = y; r[2] = w; r[3] = h; }
    static ULONG_PTR token;
    static __thread char loads[4][520];
    static __thread void *images[4];
    char *loaded = loads[deck];
    void *image = images[deck];
    if (!token) {
        RzxGdipInput in = {1, NULL, FALSE, FALSE};
        if (GdiplusStartup(&token, &in, NULL)) return;
    }
    if (strcmp(loaded, path)) {
        if (image) GdipDisposeImage(image);
        image = NULL;
        snprintf(loaded, sizeof(loads[0]), "%s", path);
        wchar_t wide[520];
        if (path[0] && MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 520) && GdipLoadImageFromFile(wide, &image))
            image = NULL;
        images[deck] = image;
    }
    void *g = NULL;
    if (image && !GdipCreateFromHDC(g_dc, &g)) {
        GdipDrawImageRectI(g, image, x, y - (w - h) / 2, w, w);
        GdipDeleteGraphics(g);
        GdiFlush();
    }
}

/* A small artwork square for the track list. The files are loaded once and kept
 * as bitmaps; rekordbox's own small copy (artwork_s.jpg) is used when there. */
#define UI_THUMB 30
static void ui_thumb(const char *path, int x, int y) {
    static __thread struct { uint64_t key; HDC dc; unsigned used; int ok; } cache[32];
    static __thread unsigned tick;
    if (g_art_n < (int)(sizeof(g_art_rect) / sizeof(g_art_rect[0]))) {
        int *r = g_art_rect[g_art_n++]; r[0] = x; r[1] = y; r[2] = UI_THUMB; r[3] = UI_THUMB;
    }
    uint64_t key = 1469598103934665603ull;
    for (const char *s = path; *s; s++) key = (key ^ (uint8_t)*s) * 1099511628211ull;
    int at = 0;
    for (int i = 0; i < 32; i++) {
        if (cache[i].dc && cache[i].key == key) { at = i; goto draw; }
        if (cache[i].used < cache[at].used) at = i;
    }
    if (!cache[at].dc) {
        cache[at].dc = CreateCompatibleDC(g_dc);
        SelectObject(cache[at].dc, CreateCompatibleBitmap(g_dc, UI_THUMB, UI_THUMB));
    }
    cache[at].key = key;
    cache[at].ok = 0;
    static ULONG_PTR token;
    RzxGdipInput in = {1, NULL, FALSE, FALSE};
    if (!token && GdiplusStartup(&token, &in, NULL)) return;
    char small[540];
    wchar_t wide[540];
    void *image = NULL, *g = NULL;
    const char *dot = strrchr(path, '.');
    if (dot) snprintf(small, sizeof(small), "%.*s_s%s", (int)(dot - path), path, dot);
    else small[0] = 0;
    for (int k = 0; k < 2 && !image; k++) {
        const char *try = k ? path : small;
        if (try[0] && MultiByteToWideChar(CP_UTF8, 0, try, -1, wide, 540) && GdipLoadImageFromFile(wide, &image)) image = NULL;
    }
    if (image && !GdipCreateFromHDC(cache[at].dc, &g)) {
        cache[at].ok = !GdipDrawImageRectI(g, image, 0, 0, UI_THUMB, UI_THUMB);
        GdipDeleteGraphics(g);
        GdiFlush();
    }
    if (image) GdipDisposeImage(image);
draw:
    cache[at].used = ++tick;
    if (cache[at].ok) BitBlt(g_dc, x, y, UI_THUMB, UI_THUMB, cache[at].dc, 0, 0, SRCCOPY);
}

/* ---- what is worked out from the deck data ---- */

/* Tempo change against the analysed BPM at the current beat, in percent. */
static float ui_tempo(const RzxDeck *d) {
    int lo = 0, hi = d->grid_n - 1;
    if (!d->loaded || d->grid_n == 0) return 0;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (rzx_be32(d->grid + 8 * (size_t)m + 4) <= d->pos * 1000) lo = m;
        else hi = m - 1;
    }
    const uint8_t *e = d->grid + 8 * (size_t)lo;
    float orig = ((e[2] << 8) | e[3]) / 100.0f;
    return orig > 0 ? (d->bpm / orig - 1) * 100 : 0;
}

/* Where the deck is in its bar, 0..4 beats from the downbeat; < 0 = no grid. */
static double ui_bar_phase(const RzxDeck *d) {
    if (!d->loaded || d->grid_n < 2) return -1;
    double now = d->pos * 1000;
    int lo = 0, hi = d->grid_n - 1;               /* last beat at or before now */
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (rzx_be32(d->grid + 8 * (size_t)mid + 4) <= now) lo = mid;
        else hi = mid - 1;
    }
    if (lo >= d->grid_n - 1) lo = d->grid_n - 2;
    double a = rzx_be32(d->grid + 8 * (size_t)lo + 4), b = rzx_be32(d->grid + 8 * (size_t)lo + 12);
    double part = b > a ? (now - a) / (b - a) : 0;
    if (part < 0 || part >= 1) return -1;
    return (d->grid[8 * (size_t)lo + 1] - 1) % 4 + part;
}

/* bars and beats from the play position to the deck's next hot cue */
static int ui_count(const RzxDeck *d, char *out, size_t cap) {
    if (!d->loaded || !d->grid_n) return 0;
    double now = d->pos * 1000, next = -1;
    for (int k = 0; k < 8; k++)
        if (d->hot[k] > now && (next < 0 || d->hot[k] < next)) next = d->hot[k];
    if (next < 0) return 0;
    int n = 0;
    for (int b = 0; b < d->grid_n; b++) {
        double t = rzx_be32(d->grid + 8 * (size_t)b + 4);
        n += t > now && t <= next + 20;
    }
    if (n / 4 > 64) return 0;
    snprintf(out, cap, "%02d.%d Bars", n / 4, n % 4);
    return 1;
}

static void ui_beats(float beats, char *out, size_t cap) {
    if (beats <= 0) snprintf(out, cap, "--");
    else if (beats >= 0.97f) snprintf(out, cap, "%.0f", beats);
    else snprintf(out, cap, "1/%.0f", 1 / beats);
}

/* Length in beats of the running loop, or else the selected size. */
static float ui_loop_beats(const RzxDeck *d) {
    if (d->loaded && d->loop && d->bpm > 0) return (d->loop_out - d->loop_in) * (d->bpm / (1 + ui_tempo(d) / 100)) / 60000;
    return d->loop_size;
}

/* The last half minute of a track: beats left, or -1 while there is no hurry. */
static int ui_ending(const RzxDeck *d) {
    double length = d->wave_n / 150.0;
    static const int WARN[4] = {30, 15, 60, 0};
    if (!d->loaded || length < 45 || length - d->pos > WARN[g_opt[OPT_END] & 3]) return -1;
    int n = 0;
    for (int b = 0; b < d->grid_n; b++) n += rzx_be32(d->grid + 8 * (size_t)b + 4) > d->pos * 1000;
    return n;
}

static int ui_flash(void) { return (GetTickCount() / 400) & 1; }

static void ui_ending_text(int beats, char *out, size_t cap) {
    if (beats > 0) snprintf(out, cap, "END  %d BEATS", beats);
    else snprintf(out, cap, "TRACK END");
}

/* A status tag: coloured text and a thin outline when on, grey when off. */
static void ui_tag(int x, int y, int w, int lit, uint32_t c, const char *label) {
    ui_box(x, y, w, 18, lit ? c : UI_LINE);
    ui_text(x + w / 2, y + 13, 11, W_BOLD, lit ? c : UI_GREY, AT_CENTER, w, label);
}

/* Layered box: DECK across the top, a large number over the artwork below. */
static void ui_deck_box(int i, int x, int y, int w, int h) {
    const RzxDeck *d = &g_decks[i];
    char s[4];
    int ix = x + 3, iy = y + 15, iw = w - 6, ih = h - 18, art = d->loaded && d->art[0];
    if (art) {
        HRGN clip = CreateRectRgn(ix, iy, ix + iw, iy + ih);
        SelectClipRgn(g_dc, clip);
        ui_art(i, d->art, ix, iy, iw, ih);
        SelectClipRgn(g_dc, NULL);
        DeleteObject(clip);
        ui_blend(ix, iy, ix + iw, iy + ih, 0x000000, 4);
    }
    ui_box(x, y, w, h, UI_DECK[i]);
    rzx_rect(x, y + 13, w, 1, UI_DECK[i]);
    ui_box(x + 2, y + 15, w - 4, h - 17, UI_LINE);
    ui_text(x + w / 2, y + 11, 10, W_BOLD, UI_DECK[i], AT_CENTER, w, "DECK");
    snprintf(s, sizeof(s), "%d", i + 1);
    int size = h - 22 < 44 ? h - 22 : 44, base = y + 13 + (h - 13) / 2 + size * 7 / 20;
    for (int dx = -1; art && dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++) ui_text(x + w / 2 + dx, base + dy, size, W_SEMI, 0x000000, AT_CENTER, w, s);
    ui_text(x + w / 2, base, size, W_SEMI, UI_WHITE, AT_CENTER, w, s);
}

/* A deck square: DECK on a strip of the deck's colour, the number below (over
 * the dimmed artwork when path is given), and a border in the same colour. */
static void ui_dbox(int i, int x, int y, int w, int h, const char *path) {
    int strip = h >= 44 ? 14 : 11, art = path && path[0];
    int size = h - strip - 3, base;
    char s[4];
    if (size > 34) size = 34;
    base = y + strip + (h - strip) / 2 + size * 7 / 20;
    if (art) {
        HRGN clip = CreateRectRgn(x, y + strip, x + w, y + h);
        SelectClipRgn(g_dc, clip);
        ui_art(i, path, x, y + strip, w, h - strip);
        SelectClipRgn(g_dc, NULL);
        DeleteObject(clip);
        ui_blend(x, y + strip, x + w, y + h, 0x000000, 4);
    }
    rzx_rect(x, y, w, strip, UI_DECK[i]);
    ui_box(x, y, w, h, UI_DECK[i]);
    ui_text(x + w / 2, y + strip - 2, strip >= 14 ? 10 : 8, W_BOLD, 0x000000, AT_CENTER, w, "DECK");
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_text(x + w / 2, base, size, W_REG, UI_WHITE, AT_CENTER, w, s);
}

/* ---- waveforms ---- */

/* A strip in waveform coordinates: a runs along the track, c across it. */
static void ui_ac(int vert, int x, int y, int a, int c, int la, int lc, uint32_t rgb) {
    if (vert) rzx_rect(x + c, y + a, lc, la, rgb);
    else rzx_rect(x + a, y + c, la, lc, rgb);
}

/* The play position as rekordbox gives it moves in uneven steps, which shows as
 * a twitching waveform. This follows it at a steady speed, and jumps with it
 * after a seek or a scratch. */
static double ui_glide(const RzxDeck *d) {
    static __thread struct { double pos, rate; LONGLONG at; } g[4];
    int i = (int)(d - g_decks) & 3;
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    double dt = g[i].at ? (double)(now.QuadPart - g[i].at) / freq.QuadPart : 1;
    g[i].at = now.QuadPart;
    g[i].pos += g[i].rate * dt;
    double off = d->pos - g[i].pos;
    if (dt > 0.2 || off > 0.08 || off < -0.08) {
        g[i].pos = d->pos;
        if (dt > 0.2) g[i].rate = 0;
    } else {
        g[i].pos += off * 0.12;
        if (dt > 0.001) g[i].rate += off * 0.006 / dt;
        if (g[i].rate > 3 || g[i].rate < -3) g[i].rate = 0;
    }
    return g[i].pos;
}

static __thread int g_ui_head;    /* x of the play position; 0 = the middle */
static __thread int g_ui_nonames; /* hot cue names are switched off */

/* Scrolling waveform (play position in the middle) with beat grid, loop, CUE
 * point and hot cues, horizontal or vertical. */
static void ui_scroll(const RzxDeck *d, int x, int y, int w, int h, int vert) {
    const uint32_t band[3] = { rzx_band(0), rzx_band(1), rzx_band(2) };
    int along = vert ? h : w, across = vert ? w : h, mid = across / 2, half = mid - 10;
    int head = g_ui_head ? g_ui_head : along / 2;
    double per = RZX_ZOOM[g_zoom];
    if (d->loaded) {
        /* whole pixels only, so each column always covers the same samples and
         * the peaks do not shimmer as they move */
        double first = floor(ui_glide(d) * 150.0 / per - head) * per;
        for (int a = 0; d->wave && a < along; a++) {
            int from = (int)(first + a * per), to = (int)(first + (a + 1) * per);
            if (to <= from) to = from + 1;
            if (from < 0) from = 0;
            if (to > d->wave_n) to = d->wave_n;
            for (int k = 0; k < 3; k++) {
                int v = 0;
                for (int i = from; i < to; i++)
                    if (d->wave[i * 3 + k] > v) v = d->wave[i * 3 + k];
                int len = v * half / 112;
                if (len > half) len = half;
                if (len) ui_ac(vert, x, y, a, mid - len, 1, 2 * len, band[k]);
            }
        }
        for (int b = 0; b < d->grid_n; b++) {
            const uint8_t *e = d->grid + 8 * (size_t)b;
            int a = (int)((rzx_be32(e + 4) * 0.15 - first) / per);
            if (a < 0 || a >= along - 1) continue;
            uint32_t c = e[1] == 1 ? 0x8A919C : 0x3A404A;
            ui_ac(vert, x, y, a, 0, 1, 6, c);
            ui_ac(vert, x, y, a, across - 6, 1, 6, c);
        }
        if (d->loop) {
            int a = (int)((d->loop_in * 0.15 - first) / per), b = (int)((d->loop_out * 0.15 - first) / per);
            int lo = a < 0 ? 0 : a, hi = b > along ? along : b;
            if (vert) ui_blend(x, y + lo, x + w, y + hi, 0xFF9000, 3);
            else ui_blend(x + lo, y, x + hi, y + h, 0xFF9000, 3);
            if (a >= 0 && a < along) ui_ac(vert, x, y, a, 0, 1, across, 0xFF9000);
            if (b > 0 && b <= along) ui_ac(vert, x, y, b - 1, 0, 1, across, 0xFF9000);
        }
        int cx = (int)((d->cue * 0.15 - first) / per);
        if (d->cue >= 0 && cx >= 6 && cx < along - 6)
            for (int k = 0; k < 7; k++) ui_ac(vert, x, y, cx - k, across - 7 + k, 2 * k + 1, 1, 0xFF9000);
        for (int k = 0; k < 8; k++) {
            int a = (int)((d->hot[k] * 0.15 - first) / per);
            if (d->hot[k] < 0 || a < 0 || a >= along - 16) continue;
            char letter[2] = {(char)('A' + k), 0};
            uint32_t c = rzx_hot_rgb(d, k, UI_HOT[k]);
            ui_ac(vert, x, y, a, 7, 1, across - 14, c);
            int tx = vert ? x + 7 : x + a, ty = vert ? y + a : y + 7;
            rzx_rect(tx, ty, 15, 15, c);
            ui_text(tx + 8, ty + 12, 11, W_BOLD, 0x000000, AT_CENTER, 15, letter);
            if (d->note[k][0] && !g_ui_nonames) {
                int tw = ui_width(12, W_SEMI, d->note[k]) + 8, room = x + w - tx - 18;
                if (tw > 140) tw = 140;
                if (tw > room) tw = room;
                if (tw > 12) {
                    rzx_rect(tx + 16, ty, tw, 15, 0x000000);
                    ui_text(tx + 20, ty + 12, 12, W_SEMI, UI_WHITE, AT_LEFT, tw - 6, d->note[k]);
                }
            }
        }
    }
    ui_ac(vert, x, y, head - 1, 0, 2, across, UI_WHITE);
}

/* Whole track as a half waveform standing on y+tall, the played part darker. */
static void ui_overview(const RzxDeck *d, int x0, int y, int width, int tall) {
    double length = d->wave_n / 150.0;
    if (!d->loaded || length <= 0) return;
    int head = (int)(d->pos / length * width);
    for (int x = 0; d->wave && x < width; x++) {
        int a = (int)((double)x * d->wave_n / width), b = (int)((double)(x + 1) * d->wave_n / width);
        if (b <= a) b = a + 1;
        if (b > d->wave_n) b = d->wave_n;
        /* the three bands over each other, coloured as on the middle screen;
         * the part already played is dimmed */
        const uint32_t band[3] = { rzx_band(0), rzx_band(1), rzx_band(2) };
        for (int k = 0; k < 3; k++) {
            int sum = 0;
            for (int i = a; i < b; i++) sum += d->wave[i * 3 + k];
            int v = b > a ? sum / (b - a) * tall / 100 : 0;
            if (v > tall) v = tall;
            if (v) rzx_rect(x0 + x, y + tall - v, 1, v, x < head ? (band[k] >> 1 & 0x7F7F7F) : band[k]);
        }
    }
    if (d->loop) {
        int a = (int)(d->loop_in / 1000.0 / length * width), b = (int)(d->loop_out / 1000.0 / length * width);
        ui_blend(x0 + a, y, x0 + (b - a < 3 ? a + 3 : b), y + tall, 0xFFA000, 4);
    }
    rzx_rect(x0 + (head > width - 2 ? width - 2 : head), y, 2, tall, UI_RED);
}

/* a phrase's name and colour; the kinds mean different things in each mood */
static const char *ui_phrase(int mood, int kind, uint32_t *c) {
    static const char *const MID[11] = {"", "INTRO", "VERSE 1", "VERSE 2", "VERSE 3", "VERSE 4", "VERSE 5",
                                        "VERSE 6", "BRIDGE", "CHORUS", "OUTRO"};
    int what = 0;                     /* 1 intro 2 up 3 down 4 verse 5 bridge 6 chorus 7 outro */
    const char *name = "";
    if (mood == 1) {
        what = kind == 1 ? 1 : kind == 2 ? 2 : kind == 3 ? 3 : kind == 5 ? 6 : kind == 6 ? 7 : 0;
        static const char *const HIGH[8] = {"", "INTRO", "UP", "DOWN", "", "", "CHORUS", "OUTRO"};
        name = HIGH[what];
    } else if (kind >= 1 && kind <= 10) {
        what = kind == 1 ? 1 : kind < 8 ? 4 : kind == 8 ? 5 : kind == 9 ? 6 : 7;
        name = mood == 3 && what == 4 ? (kind < 5 ? "VERSE 1" : "VERSE 2") : MID[kind];
    }
    static const uint32_t RGB[8] = {0x55585E, 0xC8434B, 0x8A55C8, 0x9A6B3F, 0x3C6FC0, 0xA8922C, 0x2E9A52, 0x5C7C8C};
    *c = RGB[what];
    return name;
}

/* The overview, with the track's phrases in a strip along its foot when it has
 * been phrase analysed. */
static void ui_overview_phrases(const RzxDeck *d, int x0, int y, int width, int tall) {
    double length = d->wave_n / 150.0;
    if (!d->loaded || length <= 0 || !d->phrase_n || g_opt[OPT_PHRASE_OFF]) { ui_overview(d, x0, y, width, tall); return; }
    ui_overview(d, x0, y, width, tall - 13);
    for (int k = 0; k < d->phrase_n; k++) {
        double from = d->phrase[k].at;
        while (k + 1 < d->phrase_n && d->phrase[k + 1].kind == d->phrase[k].kind) k++;   /* one block */
        double to = k + 1 < d->phrase_n ? d->phrase[k + 1].at : d->phrase_end;
        int a = (int)(from / 1000 / length * width), b = (int)(to / 1000 / length * width);
        if (b > width) b = width;
        if (b - a < 2) continue;
        uint32_t c;
        const char *name = ui_phrase(d->mood, d->phrase[k].kind, &c);
        int past = d->pos * 1000 >= to, now = !past && d->pos * 1000 >= from;
        rzx_rect(x0 + a, y + tall - 12, b - a - 1, 12, past ? (c >> 1 & 0x7F7F7F) : c);
        if (now) ui_box(x0 + a, y + tall - 12, b - a - 1, 12, UI_WHITE);
        if (b - a >= 20 && ui_width(8, W_BOLD, name) <= b - a - 2)
            ui_text(x0 + (a + b) / 2, y + tall - 3, 8, W_BOLD, past ? 0xA0A0A0 : UI_WHITE, AT_CENTER, b - a - 1, name);
    }
}

/* A marker at each hot cue, pointing up at the overview from below. */
static void ui_arrows(const RzxDeck *d, int x0, int y, int width) {
    double length = d->wave_n / 150.0;
    for (int k = 0; d->loaded && length > 0 && k < 8; k++) {
        if (d->hot[k] < 0) continue;
        int x = x0 + (int)(d->hot[k] / 1000.0 / length * width);
        for (int r = 0; r < 9; r++) rzx_rect(x - r * 2 / 3, y + r, r * 4 / 3 + 1, 1, rzx_hot_rgb(d, k, UI_HOT[k]));
    }
}

/* The time as shown (elapsed or remaining) with hundredths after it. */
/* does the deck count down: the setting, or else as rekordbox has it */
static int ui_remain(const RzxDeck *d) {
    if (g_opt[OPT_TIME]) return g_opt[OPT_TIME] == 1;
    return d->remain ^ g_flip_remain[d - g_decks];
}

/* the key as chosen: as rekordbox writes it, as a name (Em) or a number (9A) */
static int ui_key_at(const char *key) {
    static const char *const NAME[24] = {"Abm", "B", "Ebm", "F#", "Bbm", "Db", "Fm", "Ab", "Cm", "Eb", "Gm", "Bb",
        "Dm", "F", "Am", "C", "Em", "G", "Bm", "D", "F#m", "A", "Dbm", "E"};
    static const char *const ALSO[24] = {"G#m", "", "D#m", "Gb", "A#m", "C#", "", "G#", "", "D#", "", "A#",
        "", "", "", "", "", "", "", "", "Gbm", "", "C#m", ""};
    int at = -1, number;
    char letter;
    for (int k = 0; k < 24; k++)
        if (!strcmp(key, NAME[k]) || !strcmp(key, ALSO[k])) at = k;
    if (at < 0 && sscanf(key, "%d%c", &number, &letter) == 2 && number >= 1 && number <= 12)
        at = (number - 1) * 2 + (letter == 'B');
    return at;
}

static const char *ui_key_name(const char *key) {
    static const char *const NAME[24] = {"Abm", "B", "Ebm", "F#", "Bbm", "Db", "Fm", "Ab", "Cm", "Eb", "Gm", "Bb",
        "Dm", "F", "Am", "C", "Em", "G", "Bm", "D", "F#m", "A", "Dbm", "E"};
    static __thread char s[4];
    int at = ui_key_at(key);
    if (at < 0 || !g_opt[OPT_KEY]) return key;
    if (g_opt[OPT_KEY] == 1) return NAME[at];
    snprintf(s, sizeof(s), "%d%c", at / 2 + 1, at & 1 ? 'B' : 'A');
    return s;
}

/* The key the track list is matched against: the master deck's, or else that of
 * the deck playing (or last played). -1 when there is none. */
static int ui_mix_key(void) {
    const RzxDeck *best = NULL;
    DWORD now = GetTickCount(), age = 0xFFFFFFFF;
    for (int i = 0; i < 4; i++) {
        const RzxDeck *d = &g_decks[i];
        if (!d->loaded || ui_key_at(d->key) < 0) continue;
        if (d->master) return ui_key_at(d->key);
        DWORD old = now - d->moved_at < 500 ? 0 : now - d->moved_at;
        if (old < age) { age = old; best = d; }
    }
    return best ? ui_key_at(best->key) : -1;
}

/* The same key, one step either way round the key wheel, or its relative
 * major or minor. Keys are numbered 0..23: two to a wheel position. */
static int ui_key_mixes(int a, int b) {
    if (a < 0 || b < 0) return 0;
    int step = (a / 2 - b / 2 + 12) % 12;
    return !step || ((a & 1) == (b & 1) && (step == 1 || step == 11));
}

static const char *ui_key(const RzxDeck *d) {
    return d->loaded && d->key[0] ? ui_key_name(d->key) : "--";
}

static void ui_time(const RzxDeck *d, int x, int base, int size, int small) {
    double shown = 0;
    if (d->loaded) shown = ui_remain(d) ? d->wave_n / 150.0 - d->pos : d->pos;
    int ms = shown > 0 ? (int)(shown * 1000) : 0;
    char s[16];
    snprintf(s, sizeof(s), "%02d:%02d", ms / 60000 % 100, ms / 1000 % 60);
    int w = ui_text(x, base, size, W_LIGHT, ui_ending(d) >= 0 && ui_flash() ? UI_RED : UI_WHITE, AT_LEFT, 200, s);
    snprintf(s, sizeof(s), ".%02d", ms % 1000 / 10);
    ui_text(x + w + 1, base, small, W_LIGHT, UI_SOFT, AT_LEFT, 60, s);
}

static void ui_tempo_text(const RzxDeck *d, char *s, size_t cap) {
    float t = ui_tempo(d);
    snprintf(s, cap, "%c%.2f%%", t <= -0.005f ? '-' : '+', t < 0 ? -t : t);
}

/* ---- the stock DDJ-RZX layout, drawn here ---- */
#define ST_FILL 0x1B1C1F
#define ST_EDGE 0x55585E
#define ST_GREY 0x8C9096
#define ST_RED  0xE0362C
#define ST_ORANGE 0xFF8A1E

#define UI_FX RZX_FX_NAMES
static volatile LONG g_fxlist[2];          /* open effect list: slot + 1 */
/* RELEASE FX names, from the real controller; the note used to cycle it
 * (0x94+0x66, following FX1/FX2/FX3's 0x63/64/65 pattern) is a guess, not
 * confirmed against real hardware. */
static const char *UI_RELEASE[3] = {"VINYL BRAKE", "ECHO", "BACK SPIN"};
/* Sound Color FX types shown on the Combo FX / Sampler Repeat setup menu.
 * Display only: we have no way to read or set which one is live. */
static volatile LONG g_cfx[6];
static volatile LONG g_cfx_last = 5;     /* the last one seen on; FILTER to start */
static const char *UI_CFX[6] = {"SPACE", "DUB ECHO", "CRUSH", "JET", "PITCH", "FILTER"};
static volatile LONG g_xy_x[2], g_xy_y[2], g_xy_on[2];   /* finger on an X/Y screen */

static void ui_button(int x, int y, int w, int h, const char *label, int size, uint32_t c, uint32_t edge, uint32_t fill) {
    rzx_rect(x, y, w, h, fill);
    ui_box(x, y, w, h, edge);
    ui_text(x + w / 2, y + h / 2 + size * 7 / 20, size, W_SEMI, c, AT_CENTER, w - 6, label);
}

/* bar number at the play position, counting from the first downbeat */
static int ui_bar(const RzxDeck *d) {
    if (!d->loaded || d->grid_n < 1) return 0;
    double now = d->pos * 1000;
    int first = -1, bar = 0;
    for (int b = 0; b < d->grid_n && rzx_be32(d->grid + 8 * (size_t)b + 4) <= now; b++)
        if (d->grid[8 * (size_t)b + 1] == 1) { bar++; if (first < 0) first = b; }
    return bar;
}

/* DECK header over a large number */
static void ui_number(int i, int x, int y) {
    char s[4];
    ui_box(x, y, 64, 60, UI_DECK[i]);
    rzx_rect(x + 1, y + 1, 62, 14, UI_DECK[i]);
    ui_text(x + 32, y + 12, 10, W_BOLD, 0x000000, AT_CENTER, 60, "DECK");
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_text(x + 32, y + 50, 34, W_REG, UI_WHITE, AT_CENTER, 60, s);
}

/* The TRACK area: 190 pixels from y0. */
/* art=1 for the stacked two-deck view: a small art thumbnail (deck number
 * badged in its corner) and a KEY readout, matching the real hardware. */
/* Phase meter: which beat of the bar the deck is on, and under it the master
 * deck's, to compare. The first beat of a bar is red. */
static void ui_phase(int i, int x, int y) {
    int master = -1;
    for (int k = 0; k < 4; k++)
        if (k != i && g_decks[k].master && g_decks[k].loaded) master = k;
    if (ui_bar_phase(&g_decks[i]) < 0) return;
    for (int row = 0; row < 2; row++) {
        int deck = row ? master : i;
        if (deck < 0) break;
        double at = ui_bar_phase(&g_decks[deck]);
        for (int b = 0; b < 4; b++)
            rzx_rect(x + b * 58, y + row * 13, 52, 9,
                     at >= 0 && (int)at == b ? (b ? (row ? ST_ORANGE : UI_WHITE) : UI_RED) : ST_EDGE);
    }
}

static void ui_track_area_ex(int i, int y0, int art) {
    int name_only = g_opt[OPT_RZX_TITLE];
    const RzxDeck *d = &g_decks[i];
    char s[48];
    int y = y0;
    if (art) {
        ui_dbox(i, 8, y + 4, 56, 56, d->loaded ? d->art : NULL);
    } else
        ui_number(i, 8, y + 4);
    int tx = art ? 76 : 82;
    if (d->loaded) {
        ui_text(tx, y + (name_only ? 36 : 24), name_only ? 20 : 18, W_REG, UI_WHITE, AT_LEFT, art ? 286 : 280, d->title);
        if (!name_only) ui_text(tx, y + 48, 15, W_REG, ST_GREY, AT_LEFT, art ? 286 : 280, d->artist);
    } else
        ui_text(tx, y + 36, 18, W_REG, ST_GREY, AT_LEFT, art ? 286 : 280, "Not Loaded");
    rzx_rect(372, y + 6, 1, 52, ST_EDGE);
    ui_text(386, y + 18, 11, W_SEMI, ST_GREY, AT_LEFT, 52, ui_remain(d) ? "REMAIN" : "TIME");
    ui_box(440, y + 8, 46, 15, (d->auto_cue ^ g_flip_cue[i]) ? ST_RED : ST_EDGE);
    ui_text(463, y + 19, 10, W_BOLD, (d->auto_cue ^ g_flip_cue[i]) ? ST_RED : ST_GREY, AT_CENTER, 44, "A.CUE");
    if (art) {
        ui_text(493, y + 18, 10, W_SEMI, ST_GREY, AT_LEFT, 44, "KEY");
        ui_text(493, y + 36, 14, W_REG, UI_WHITE, AT_LEFT, 44, ui_key(d));
    }
    ui_time(d, 386, y + 58, 40, 26);
    ui_text(540, y + 18, 11, W_SEMI, ST_GREY, AT_LEFT, 56, "TEMPO");
    ui_box(598, y + 8, 30, 15, (d->master_tempo ^ g_flip_mt[i]) ? ST_RED : ST_EDGE);
    ui_text(613, y + 19, 10, W_BOLD, (d->master_tempo ^ g_flip_mt[i]) ? ST_RED : ST_GREY, AT_CENTER, 28, "MT");
    ui_tempo_text(d, s, sizeof(s));
    ui_text(648, y + 56, 24, W_LIGHT, UI_WHITE, AT_RIGHT, 100, s);
    ui_box(656, y + 6, 136, 56, d->master ? ST_ORANGE : ST_EDGE);
    snprintf(s, sizeof(s), "%.2f", d->loaded ? d->bpm : 0.0);
    ui_text(782, y + 46, 34, W_LIGHT, UI_WHITE, AT_RIGHT, 124, s);
    ui_text(782, y + 59, 9, W_SEMI, d->sync ? UI_SYNC : ST_GREY, AT_RIGHT, 110, d->master ? "MASTER  BPM" : d->sync ? "SYNC  BPM" : "BPM");

    static const char *LABEL[2] = {"MEMORY", "HOT CUE"};
    for (int k = 0; k < 2; k++) {
        int t = y + (k ? 142 : 68);
        rzx_rect(8, t, 71, 1, ST_GREY);
        rzx_rect(8, t + 15, 81, 1, ST_GREY);
        rzx_rect(8, t, 1, 16, ST_GREY);
        for (int r = 0; r < 15; r++) rzx_rect(78 + r * 10 / 15, t + r, 1, 1, ST_GREY);
        ui_text(42, t + 12, 10, W_SEMI, UI_WHITE, AT_CENTER, 68, LABEL[k]);
    }
    ui_overview_phrases(d, 98, y + 80, 612, 72);
    double length = d->wave_n / 150.0;
    for (int m = 0; d->loaded && length > 0 && m < d->mem_n; m++) {
        int x = 98 + (int)(d->mem[m] / 1000.0 / length * 612);
        for (int r = 0; r < 8; r++) rzx_rect(x - 5 + r * 2 / 3, y + 71 + r, 11 - r * 4 / 3, 1, ST_RED);
    }
    ui_arrows(d, 98, y + 154, 612);
    ui_text(8, y + 180, 11, W_SEMI, d->quantize ? ST_RED : ST_GREY, AT_LEFT, 120, "QUANTIZE");
    ui_box(138, y + 166, 572, 20, ST_EDGE);
    ui_text(424, y + 180, 10, W_SEMI, ST_GREY, AT_CENTER, 200, "NEEDLE SEARCH");

    if (d->tempo_range) snprintf(s, sizeof(s), d->tempo_range >= 100 ? "WIDE" : "\xc2\xb1%d", d->tempo_range);
    else snprintf(s, sizeof(s), "--");
    ui_button(722, y + 82, 68, 24, s, 13, UI_WHITE, ST_EDGE, ST_FILL);
    ui_text(756, y + 126, 11, W_BOLD, d->loop ? ST_ORANGE : ST_GREY, AT_CENTER, 66, "LOOP");
    ui_beats(ui_loop_beats(d), s, sizeof(s));
    ui_button(722, y + 134, 68, 24, s, 14, d->loop ? 0x000000 : ST_ORANGE, ST_ORANGE, d->loop ? ST_ORANGE : 0x000000);
    if (g_vinyl[i] == 1) ui_button(722, y + 166, 68, 20, "VINYL", 11, UI_WHITE, ST_EDGE, ST_FILL);
}

static void ui_track_area(int i, int y0) { ui_track_area_ex(i, y0, 0); }

/* The FX area: one box for the unit's mode, tempo and beats, the three BEAT FX
 * slots and RELEASE FX. */
static void ui_fx_area(int side) {
    static const int X[4] = {118, 292, 466, 642}, Wd[4] = {168, 168, 168, 150};
    double bpm = 0;
    char s[32];
    for (int i = 0; i < 4; i++)
        if (g_decks[i].loaded && (g_fx[side].channel == 996 + 2 * i || (g_fx[side].channel == 1014 && g_decks[i].master))) bpm = g_decks[i].bpm;
    ui_box(8, 4, 104, 48, ST_EDGE);
    snprintf(s, sizeof(s), "BEAT FX %s", g_fx[side].found && g_fx[side].single ? "SINGLE" : "MULTI");
    ui_text(60, 18, 11, W_BOLD, ST_ORANGE, AT_CENTER, 100, s);
    if (bpm > 0) snprintf(s, sizeof(s), "BPM %.1f", bpm);
    else snprintf(s, sizeof(s), "BPM AUTO");
    ui_text(60, 33, 12, W_SEMI, UI_WHITE, AT_CENTER, 100, s);
    snprintf(s, sizeof(s), "BEATS %s", g_fx[side].found ? g_fx[side].slot[0].beat : "--");
    ui_text(60, 48, 12, W_SEMI, ST_GREY, AT_CENTER, 100, s);
    static const char *HEAD[4] = {"FX1", "FX2", "FX3", "RELEASE FX"};
    for (int k = 0; k < 4; k++) {
        int on = k < 3 && g_fx[side].found && g_fx[side].slot[k].on;
        const char *name = k < 3 && g_fx[side].found && g_fx[side].slot[k].effect >= 0 ? UI_FX[g_fx[side].slot[k].effect] : k == 3 && g_fx[side].release[0] ? g_fx[side].release : "--";
        ui_button(X[k], 4, Wd[k], 48, "", 16, UI_WHITE, on ? ST_ORANGE : ST_EDGE, ST_FILL);
        ui_text(X[k] + 8, 18, 10, W_SEMI, ST_GREY, AT_LEFT, 90, HEAD[k]);
        ui_text(X[k] + (Wd[k] - 14) / 2, 40, 16, W_SEMI, on ? ST_ORANGE : UI_WHITE, AT_CENTER, Wd[k] - 30, name);
        for (int r = 0; k < 3 && r < 6; r++) rzx_rect(X[k] + Wd[k] - 18 + r, 30 + r, 11 - 2 * r, 1, ST_GREY);
    }
    rzx_rect(0, 56, 800, 2, ST_EDGE);
}

/* Pages of 5 x 4, as on the RZX's own BEAT FX SELECT screen. */
static volatile LONG g_fxpage[2];
static int rzx_fx_pages(void) { return g_nlisted > 20 ? (g_nlisted + 19) / 20 : 1; }

/* A full screen page, like the real BEAT FX SELECT menu, not a dropdown. */
static void ui_fx_list(int side) {
    int open = g_fxlist[side];
    if (!open) return;
    static const char *SLOT[3] = {"FX1", "FX2", "FX3"};
    char title[24];
    snprintf(title, sizeof(title), "BEAT FX SELECT  \xe2\x80\x93  %s", SLOT[open - 1]);
    rzx_rect(0, 64, 800, 416, 0x101113);
    ui_text(400, 88, 14, W_SEMI, UI_WHITE, AT_CENTER, 760, title);
    /* rekordbox's order, read along the rows */
    int page = g_fxpage[side], pages = rzx_fx_pages();
    for (int k = 0; k < 20; k++) {
        int x = 8 + k % 5 * 146, y = 100 + k / 5 * 78, fx = rzx_fx_listed(g_fx[side].single, page * 20 + k);
        if (fx < 0) continue;
        int on = g_fx[side].found && g_fx[side].slot[open - 1].effect == fx;
        ui_button(x, y, 140, 72, UI_FX[fx], 14, on ? 0x000000 : UI_WHITE, on ? ST_ORANGE : ST_EDGE, on ? ST_ORANGE : ST_FILL);
    }
    char at[16];
    snprintf(at, sizeof(at), "%d / %d", page + 1, pages);
    ui_button(742, 100, 50, 150, "\xe2\x96\xb2", 16, page ? UI_WHITE : ST_GREY, ST_EDGE, ST_FILL);
    ui_button(742, 256, 50, 150, "\xe2\x96\xbc", 16, page + 1 < pages ? UI_WHITE : ST_GREY, ST_EDGE, ST_FILL);
    ui_text(767, 432, 12, W_SEMI, ST_GREY, AT_CENTER, 60, at);
    ui_button(616, 420, 116, 44, "BACK", 14, UI_WHITE, ST_EDGE, ST_FILL);
}

/* RELEASE FX SELECT: a full screen page, same style as BEAT FX SELECT. */
static void ui_release_list(int side) {
    if (!g_releaselist[side]) return;
    rzx_rect(0, 64, 800, 416, 0x101113);
    ui_text(400, 88, 14, W_SEMI, UI_WHITE, AT_CENTER, 760, "RELEASE FX SELECT");
    for (int k = 0; k < 3; k++) {
        int x = 10 + k % 4 * 196, y = 100;
        int on = g_fx[side].release[0] && !strcmp(g_fx[side].release, UI_RELEASE[k]);
        ui_button(x, y, 188, 66, UI_RELEASE[k], 15, on ? 0x000000 : UI_WHITE, on ? ST_ORANGE : ST_EDGE, on ? ST_ORANGE : ST_FILL);
    }
    ui_button(8, 420, 80, 28, "CLOSE", 11, UI_WHITE, ST_EDGE, ST_FILL);
    (void)side;
}

static uint32_t cdj_fx_rgb(const char *name, uint32_t otherwise);
static const uint32_t UI_MODE_RGB[8] = {0, 0xF2C01C, 0x2F8AE6, 0xD84FD0, 0xFF6A1A, 0x2FD06A, 0x21C4C4, 0x8C5CFF};

/* where the header's buttons are: BEAT JUMP's two make the others move up */
static int ui_jump_on(void) { return g_opt[OPT_JUMP] && g_opt[OPT_PHASE] != 2; }

/* The PAD area: header and eight pads of the deck's current mode. */
static void ui_pad_area(int i) {
    const RzxDeck *d = &g_decks[i];
    static const char *MODES[8] = {"HOT CUE", "PAD FX1", "SLICER", "SAMPLER", "BEAT JUMP", "PAD FX2", "SLICER LOOP", "VELOCITY SAMPLER"};
    static const char *JUMPS[8] = {"\xc2\xab 1", "1 \xc2\xbb", "\xc2\xab 2", "2 \xc2\xbb", "\xc2\xab 3", "3 \xc2\xbb", "\xc2\xab 4", "4 \xc2\xbb"};
    int mode = g_pads[i] & 7, filled = g_opt[OPT_FILLED], jump = ui_jump_on();
    char s[32];
    rzx_read_padfx();
    rzx_read_sampler();
    ui_button(8, 64, jump ? 150 : 190, 24, MODES[mode], 13, UI_WHITE, ST_EDGE, ST_FILL);
    rzx_rect(8, 90, 60, 3, UI_DECK[i]);
    if (jump) {
        ui_button(168, 64, 76, 24, "< 1 BEAT", 11, UI_WHITE, ST_EDGE, ST_FILL);
        ui_button(476, 64, 76, 24, "1 BEAT >", 11, UI_WHITE, ST_EDGE, ST_FILL);
        double own = ui_bar_phase(d);
        int master = -1;
        for (int k = 0; k < 4; k++)
            if (k != i && g_decks[k].master && g_decks[k].loaded) master = k;
        for (int row = 0; own >= 0 && row < 2; row++) {
            double at = row ? master >= 0 ? ui_bar_phase(&g_decks[master]) : -1 : own;
            if (row && master < 0) break;
            for (int b = 0; b < 4; b++)
                rzx_rect(253 + b * 55, 65 + row * 13, 51, 9,
                         at >= 0 && (int)at == b ? (b ? (row ? ST_ORANGE : UI_WHITE) : UI_RED) : ST_EDGE);
        }
    } else if (g_opt[OPT_PHASE] != 2)
        ui_phase(i, 287, 65);
    if (g_stems_on) ui_button(664, 64, 128, 24, "STEMS", 11, UI_WHITE, ST_EDGE, ST_FILL);
    for (int k = 0; k < 8; k++) {
        int x = 8 + k % 4 * 197, y = 100 + k / 4 * 85;
        int set = mode != 0 || (d->loaded && d->hot[k] >= 0);
        const struct RzxPad *fx = mode == 1 || mode == 5 ? &g_padfx[i][mode == 5][k] : NULL;
        const char *smp = mode == 3 || mode == 7 ? g_sampler[g_sampler_bank * 16 + (i & 1) * 8 + k] : NULL;
        uint32_t c = !set ? 0x2A2C30 : mode == 0 ? rzx_hot_rgb(d, k, UI_HOT[k]) : UI_MODE_RGB[mode];
        if (fx && fx->name[0]) c = cdj_fx_rgb(fx->name, c);
        /* a pad being pressed on the controller lights; a quick tap stays lit briefly */
        int press = !g_opt[OPT_LIGHT_OFF] &&
                    ((g_pad_held[i] >> k & 1) || (g_pad_at[i][k] && GetTickCount() - (DWORD)g_pad_at[i][k] < 150));
        uint32_t fill = filled && set ? c : 0x101113;
        if (press) {
            fill = c;
            if (filled) {
                fill = 0;
                for (int b = 0; b < 24; b += 8) fill |= (((c >> b & 255) * 45 + 255 * 55) / 100) << b;
            }
        }
        int dark = press || (filled && set);
        uint32_t fg = dark ? 0x000000 : UI_WHITE, soft = dark ? 0x000000 : ST_GREY;
        rzx_rect(x, y, 193, 80, fill);
        ui_box(x, y, 193, 80, press && filled ? UI_WHITE : c);
        if (press && filled) ui_box(x + 1, y + 1, 191, 78, UI_WHITE);
        if (mode == 0) {
            snprintf(s, sizeof(s), "%c", 'A' + k);
            ui_text(x + 10, y + 24, 16, W_BOLD, dark ? 0x000000 : set ? c : 0x44474D, AT_LEFT, 20, s);
            if (!set) continue;
            snprintf(s, sizeof(s), "%02d:%02d", (int)d->hot[k] / 60000, (int)d->hot[k] / 1000 % 60);
            ui_text(x + 10, y + 60, 16, W_REG, fg, AT_LEFT, 176, d->note[k][0] ? d->note[k] : s);
            continue;
        }
        if (mode == 4) snprintf(s, sizeof(s), "%s", JUMPS[k]);
        else if (mode == 2 || mode == 6) snprintf(s, sizeof(s), "SLICE %d", k + 1);
        else if (mode == 3 || mode == 7) snprintf(s, sizeof(s), "SAMPLE %d", (i & 1) * 8 + k + 1);
        else snprintf(s, sizeof(s), "PAD %d", k + 1);
        if (smp && smp[0]) {
            ui_text(x + 10, y + 32, 16, W_SEMI, fg, AT_LEFT, 176, smp);
            ui_text(x + 10, y + 64, 15, W_REG, soft, AT_LEFT, 176, s);
        } else if (fx && fx->name[0]) {
            ui_text(x + 10, y + 32, 16, W_SEMI, fg, AT_LEFT, 176, fx->name);
            ui_text(x + 10, y + 64, 15, W_REG, soft, AT_LEFT, 176, fx->value);
        } else
            ui_text(x + 96, y + 47, 17, W_SEMI, fg, AT_CENTER, 180, s);
    }
    rzx_rect(0, 272, 800, 2, ST_EDGE);
}

static void ui_memory_area(int i) {
    const RzxDeck *d = &g_decks[i];
    char s[32];
    ui_button(8, 64, 190, 24, "MEMORY CUE", 13, UI_WHITE, ST_EDGE, ST_FILL);
    rzx_rect(8, 90, 60, 3, ST_RED);
    for (int m = 0; m < 10; m++) {
        int x = 8 + m % 5 * 158, y = 100 + m / 5 * 85;
        rzx_rect(x, y, 154, 80, 0x101113);
        ui_box(x, y, 154, 80, 0x2A2C30);
        if (m >= d->mem_n) continue;
        snprintf(s, sizeof(s), "%02d:%06.3f", (int)d->mem[m] / 60000, (double)((int)d->mem[m] % 60000) / 1000);
        ui_text(x + 10, y + 24, 14, W_REG, UI_WHITE, AT_LEFT, 136, d->mem_note[m][0] ? d->mem_note[m] : s);
        rzx_rect(x + 10, y + 44, 14, 14, ST_RED);
    }
    rzx_rect(0, 272, 800, 2, ST_EDGE);
}

static const char *ui_stars(int rating) {
    static __thread char s[16];
    for (int k = 0; k < 5; k++) memcpy(s + 3 * k, k < rating ? "\xe2\x98\x85" : "\xe2\x98\x86", 3);
    s[15] = 0;
    return s;
}

/* TRACK INFO for one deck: artwork and what is known about the track. */
static void ui_info_one(int i) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    if (d->loaded && d->art[0]) ui_art(i, d->art, 12, 12, 250, 250);
    else ui_box(12, 12, 250, 250, ST_EDGE);
    if (d->loaded) {
        int len = d->wave_n / 150;
        float t = ui_tempo(d);
        ui_text(280, 36, 22, W_SEMI, UI_WHITE, AT_LEFT, 508, d->title);
        ui_text(280, 64, 16, W_REG, ST_GREY, AT_LEFT, 508, d->artist);
        rzx_rect(280, 78, 508, 1, ST_EDGE);
        static const char *KEY[5] = {"TIME", "BPM", "KEY", "TEMPO RANGE", "BAR"};
        for (int k = 0; k < 5; k++) {
            if (k == 0) snprintf(s, sizeof(s), "%02d:%02d", len / 60, len % 60);
            if (k == 1) snprintf(s, sizeof(s), "%.2f", d->bpm / (1 + t / 100));
            if (k == 2) snprintf(s, sizeof(s), "%s", ui_key(d));
            if (k == 3) snprintf(s, sizeof(s), d->tempo_range >= 100 ? "WIDE" : "\xc2\xb1%d %%", d->tempo_range);
            if (k == 4) snprintf(s, sizeof(s), "%d", ui_bar(d));
            ui_text(280, 108 + k * 34, 12, W_SEMI, ST_GREY, AT_LEFT, 120, KEY[k]);
            ui_text(400, 108 + k * 34, 18, W_REG, UI_WHITE, AT_LEFT, 100, s);
        }
        static const char *MORE[4] = {"GENRE", "ALBUM", "RATING", "COMMENT"};
        const char *more[4] = {d->genre, d->album, ui_stars(d->rating), d->comment};
        for (int k = 0; k < 4; k++) {
            ui_text(520, 108 + k * 34, 12, W_SEMI, ST_GREY, AT_LEFT, 80, MORE[k]);
            ui_text(600, 108 + k * 34, 16, W_REG, UI_WHITE, AT_LEFT, 188, more[k]);
        }
    }
    rzx_rect(0, 272, 800, 2, ST_EDGE);
}

/* COMBO FX and SAMPLER REPEAT: two axes and the finger.
 * On real hardware the Combo FX pad's upward direction is named after the
 * selected Sound Color FX type (SPACE, DUB ECHO, CRUSH, JET, PITCH or
 * FILTER); we have no reliable way to read which one is selected from
 * rekordbox's memory yet (tried: the live SingleCfxPanel object does not
 * change when the selection changes, so the state must live elsewhere),
 * so the upward label falls back to the fixed axis name too. */
/* The double-press setup menu ("FX CONTROL SETTING" on real hardware): a
 * Sound Color FX type grid (lit like the buttons' own lamps) plus, for
 * Combo FX, the 3 Beat FX slots (reusing the existing per-slot picker) and
 * an X-Y PAD button back to the pad. */
static void ui_xy_setup(int side, int repeat);

/* The controller's SOUND COLOR FX SETTING screens (middle screen), opened by its
 * SINGLE and MULTI buttons. */
static void ui_cfx_cell(int x, int y, int w, const char *head, const char *name, int lit) {
    ui_button(x, y, w, 84, "", 12, UI_WHITE, ST_EDGE, lit ? ST_ORANGE : ST_FILL);
    if (head) ui_text(x + 12, y + 24, 13, W_SEMI, ST_GREY, AT_LEFT, w - 20, head);
    ui_text(x + w / 2, y + (head ? 60 : 50), 19, W_SEMI, lit ? 0x000000 : UI_WHITE, AT_CENTER, w - 16, name);
}

static void ui_cfx_menu(void) {
    static const char *STRIP[6] = {"SAMPLER", "CH3", "CH1", "CH2", "CH4", "MASTER"};
    int multi = g_cfxmenu == 2, pick = (int)g_cfxpick - 1;
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    ui_text(16, 40, 20, W_SEMI, UI_WHITE, AT_LEFT, 500, "SOUND COLOR FX SETTING");
    ui_text(784, 40, 20, W_SEMI, UI_WHITE, AT_RIGHT, 250, multi ? "MULTI MODE" : "SINGLE MODE");
    rzx_rect(16, 56, 768, 1, ST_EDGE);
    if (!multi)
        for (int k = 0; k < 6; k++)
            ui_cfx_cell(204 + k % 2 * 200, 100 + k / 2 * 92, 192, NULL, UI_CFX[k], g_cfx_single == k + 1);
    else if (pick >= 0 && pick < 6) {
        ui_text(400, 84, 15, W_SEMI, ST_GREY, AT_CENTER, 400, STRIP[pick]);
        for (int k = 0; k < g_cfxm.nitem && k < 9; k++)
            ui_cfx_cell(16 + k % 3 * 260, 100 + k / 3 * 92, 248, NULL, g_cfxm.item[k], g_cfxm.cur[RZX_CFX_AT[pick]] == k);
    } else
        for (int k = 0; k < 6; k++) {
            int cur = g_cfxm.cur[RZX_CFX_AT[k]], wide = k == 0 || k == 5;
            int x = wide ? (k ? 404 : 16) : 16 + (k - 1) * 194;
            ui_cfx_cell(x, wide ? 194 : 100, wide ? 380 : 186, STRIP[k], g_cfxm.nitem && cur >= 0 ? g_cfxm.item[cur] : "--", 0);
        }
    ui_button(660, 430, 124, 40, "CLOSE", 14, UI_WHITE, ST_EDGE, ST_FILL);
}

static void ui_xy_setup(int side, int repeat) {
    ui_text(400, 30, 14, W_SEMI, UI_WHITE, AT_CENTER, 400, repeat ? "SAMPLER REPEAT SETTING" : "FX CONTROL SETTING");
    ui_text(200, 60, 11, W_SEMI, ST_GREY, AT_CENTER, 380, "SOUND COLOR FX");
    for (int k = 0; k < 6; k++) {
        int x = 20 + k % 3 * 128, y = 72 + k / 3 * 56;
        ui_button(x, y, 122, 48, UI_CFX[k], 13, g_cfx[k] ? 0x000000 : UI_WHITE, ST_EDGE, g_cfx[k] ? ST_ORANGE : ST_FILL);
    }
    if (!repeat) {
        ui_text(600, 60, 11, W_SEMI, ST_GREY, AT_CENTER, 360, "BEAT FX");
        static const char *SLOT[3] = {"FX1", "FX2", "FX3"};
        for (int k = 0; k < 3; k++) {
            int y = 72 + k * 56;
            const char *name = g_fx[side].found && g_fx[side].slot[k].effect >= 0 ? UI_FX[g_fx[side].slot[k].effect] : "--";
            ui_text(424, y + 16, 10, W_SEMI, ST_GREY, AT_LEFT, 60, SLOT[k]);
            ui_button(424, y + 20, 350, 28, name, 13, UI_WHITE, ST_EDGE, ST_FILL);
        }
    }
    ui_button(344, 420, 112, 32, "X-Y PAD", 12, UI_WHITE, ST_EDGE, ST_FILL);
    (void)side;
}

static void ui_xy(int side, int repeat) {
    if (g_xy_setup[side]) { ui_xy_setup(side, repeat); return; }
    rzx_rect(400, 30, 1, 420, ST_EDGE);
    rzx_rect(20, 240, 760, 1, ST_EDGE);
    ui_text(400, 22, 12, W_SEMI, ST_GREY, AT_CENTER, 300, repeat ? "SPACE" : "SOUND COLOR FX");
    ui_text(400, 468, 12, W_SEMI, ST_GREY, AT_CENTER, 300, repeat ? "" : "SOUND COLOR FX");
    ui_text(780, 232, 12, W_SEMI, ST_GREY, AT_RIGHT, 120, repeat ? "BEATS" : "BEAT FX");
    if (repeat) {
        static const char *B[8] = {"1/128", "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1"};
        int at = g_xy_on[side] || g_xy_hold[side] ? g_xy_x[side] / 100 : -1;
        for (int k = 0; k < 8; k++) ui_text(48 + k * 100, 262, at == k ? 16 : 11, at == k ? W_BOLD : W_REG, at == k ? ST_ORANGE : ST_GREY, AT_CENTER, 90, B[k]);
        int deck = (int)g_side_deck[side], pad = (int)g_last_sample[deck];
        char what[128];
        rzx_read_sampler();
        const char *name = g_sampler[g_sampler_bank * 16 + (deck & 1) * 8 + pad];
        snprintf(what, sizeof(what), "REPEATS PAD %d  %s", pad + 1, name);
        ui_text(12, 468, 13, W_SEMI, UI_WHITE, AT_LEFT, 300, what);
    } else {
        /* the 3 Beat FX slots, highlighting whichever one is switched on */
        for (int k = 0; k < 3; k++) {
            int on = g_fx[side].found && g_fx[side].slot[k].effect >= 0 && g_fx[side].slot[k].on;
            const char *name = g_fx[side].found && g_fx[side].slot[k].effect >= 0 ? UI_FX[g_fx[side].slot[k].effect] : "--";
            ui_text(8, 110 + k * 26, 14, W_SEMI, on ? ST_ORANGE : UI_WHITE, AT_LEFT, 180, name);
        }
    }
    ui_button(8, 8, 56, 28, "CLOSE", 11, UI_WHITE, ST_EDGE, ST_FILL);
    ui_button(736, 8, 56, 28, "HOLD", 11, g_xy_hold[side] ? 0x000000 : UI_WHITE, ST_EDGE, g_xy_hold[side] ? ST_ORANGE : ST_FILL);
    if (g_xy_on[side]) {
        int x = g_xy_x[side], y = g_xy_y[side];
        for (int r = 22; r > 0; r -= 2) {
            uint32_t c = r > 10 ? 0x1A3C7A : 0x6FB4FF;
            for (int dy = -r; dy <= r; dy++) {
                int w = 0;
                while ((w + 1) * (w + 1) + dy * dy <= r * r) w++;
                rzx_rect(x - w, y + dy, 2 * w + 1, 1, c);
            }
            if (r > 10) r -= 10;
        }
    }
}

/* What the knobs do while SHIFT is held, top to bottom as on the mixer. */
static void ui_stems(int deck) {
    static const char *KNOB[4] = {"TRIM", "HI", "MID", "LOW"};
    static const char *STEM[4] = {"BASS", "VOCAL", "INST", "DRUMS"};
    static const uint32_t COL[4] = {0xD81B8C, 0x18D018, 0xE01C10, 0x4050FF};
    char s[32];
    rzx_rect(0, 0, 800, 272, 0x101113);
    snprintf(s, sizeof(s), "STEMS  -  DECK %d", deck + 1);
    ui_text(16, 30, 18, W_SEMI, UI_WHITE, AT_LEFT, 300, s);
    ui_text(690, 30, 13, W_SEMI, ST_GREY, AT_RIGHT, 440, "TAP A NAME TO CUT, SLIDE A BAR, OR SHIFT + KNOB");
    ui_button(712, 8, 80, 30, "CLOSE", 12, UI_WHITE, ST_EDGE, ST_FILL);
    for (int k = 0; k < 4; k++) {
        int y = 44 + k * 56, v = g_stem_level[deck][k];
        ui_box(8, y, 784, 50, ST_EDGE);
        if (k == 0 && g_stems3) {
            ui_text(400, y + 31, 14, W_SEMI, ST_GREY, AT_CENTER, 760, "3 STEMS: TRIM WORKS AS USUAL");
            continue;
        }
        rzx_rect(8, y, 8, 50, COL[k]);
        ui_text(30, y + 32, 18, W_BOLD, UI_WHITE, AT_LEFT, 90, KNOB[k]);
        ui_text(130, y + 32, 18, W_SEMI, COL[k], AT_LEFT, 140, STEM[k]);
        if (k == 0) {
            int off = g_bass_off[deck];
            ui_button(290, y + 9, 120, 32, "ON", 15, off ? ST_GREY : 0x000000, ST_EDGE, off ? ST_FILL : COL[k]);
            ui_button(416, y + 9, 120, 32, "MUTED", 15, off ? 0x000000 : ST_GREY, ST_EDGE, off ? UI_WHITE : ST_FILL);
            ui_text(778, y + 31, 12, W_SEMI, ST_GREY, AT_RIGHT, 220, "LEFT MUTES, RIGHT ON");
        } else {
            rzx_rect(210, y + 19, 350, 12, ST_FILL);
            rzx_rect(210, y + 19, v * 350 / 8192, 12, COL[k]);        /* full = as recorded */
            rzx_rect(207 + v * 350 / 8192, y + 11, 6, 28, UI_WHITE);
            if (v < 200) snprintf(s, sizeof(s), "OFF");
            else snprintf(s, sizeof(s), "%d%%", v * 100 / 8192);
            ui_text(636, y + 32, 16, W_SEMI, UI_WHITE, AT_RIGHT, 64, s);
            int fading = g_stem_ramp[deck][k] && g_stem_ramp_ms[deck][k] > 1;
            ui_button(646, y + 7, 66, 36, "RESET", 11, UI_WHITE, ST_EDGE, ST_FILL);
            ui_button(718, y + 7, 68, 36, "FADE", 11, fading ? 0x000000 : UI_WHITE, ST_EDGE, fading ? ST_ORANGE : ST_FILL);
        }
    }
    rzx_rect(0, 272, 800, 2, ST_EDGE);
}

/* The deck whose STEMS this side's screen shows, or -1. A knob turned with
 * either SHIFT brings up that channel's deck, also one hidden behind the deck
 * on the screen; else a moment of the shown deck's own SHIFT, or the button. */
static int ui_stems_deck(int side) {
    if (!g_stems_on) return -1;
    int shown = (int)g_side_deck[side], turned = -1;
    DWORD first = 0, latest = 0;
    /* tick differences are signed: another thread may stamp one after we look */
    for (int i = 0; i < 4; i++) {                  /* when the first SHIFT went down */
        DWORD down = (DWORD)g_shift[i];
        if (down && (!first || (LONG)(down - first) < 0)) first = down;
    }
    for (int i = side; first && i < 4; i += 2) {   /* the last knob turned since */
        DWORD moved = (DWORD)g_stem_moved[i];
        if (moved && (LONG)(moved - first) >= 0 && (turned < 0 || (LONG)(moved - latest) > 0)) {
            turned = i;
            latest = moved;
        }
    }
    if (turned >= 0) return turned;
    DWORD own = (DWORD)g_shift[shown];
    if ((own && (LONG)(GetTickCount() - own) > 400) || (g_stem_open[side] && !g_sview[side])) return shown;
    return -1;
}

#include "rzx_cdjui.h"

static void ui_side(int i, int side) {
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    int view = g_sview[side];
    if (view >= 3) { ui_xy(side, view == 4); return; }
    if (view == 1 && g_info2[side] && RZX_CDJ_THEME) { cdj_two(i); return; }
    else if (view == 1 && g_info2[side]) {      /* two decks, the one in use below */
        ui_track_area_ex(i ^ 2, 28, 1);
        rzx_rect(0, 240, 800, 2, ST_EDGE);
        ui_track_area_ex(i, 262, 1);
        return;
    }
    if (view == 0 && RZX_CDJ_THEME) { cdj_side(i, side); return; }
    if (view == 1 && RZX_CDJ_THEME) { cdj_info(i); cdj_player(i); }
    else if (view == 1) ui_info_one(i);
    else {
        ui_fx_area(side);
        if (view == 2) ui_memory_area(i);
        else ui_pad_area(i);
    }
    if (view != 1 || !RZX_CDJ_THEME) ui_track_area(i, 278);
    if (view != 1) { ui_fx_list(side); ui_release_list(side); }
    int stems = ui_stems_deck(side);
    if (stems >= 0) ui_stems(stems);
}

/* The start-up screen, on all three screens for the first few seconds. */
#define RZX_BOOT_MS 5000
static void ui_boot(void) {
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    ui_text(400, 262, 64, W_LIGHT, UI_WHITE, AT_CENTER, 700, "DDJ-RZX");
    ui_text(16, 462, 15, W_REG, ST_GREY, AT_LEFT, 500, "DDJ-RZX plugin by kenny-aka-max");
    ui_text(784, 462, 15, W_REG, ST_GREY, AT_RIGHT, 200, RZX_VERSION);
}

/* ---- middle screen: WAVEFORM ---- */
/* SYNC over MASTER, thin, under a narrow deck square */
static void ui_sync_stack(const RzxDeck *d, int x, int y, int w) {
    ui_button(x, y, w, 13, "SYNC", 8, d->sync ? 0x000000 : ST_GREY, ST_EDGE, d->sync ? UI_WHITE : ST_FILL);
    ui_button(x, y + 14, w, 13, "MASTER", 8, d->master ? 0x000000 : ST_GREY, ST_EDGE, d->master ? ST_ORANGE : ST_FILL);
}

/* SYNC over MASTER on the middle screen: how tall each is, for a deck of
 * height h. The taps use the same figure. */
static int ui_sync_h(int h) { return h >= 150 ? 26 : h >= 110 ? 22 : h >= 86 ? 15 : 12; }
/* where SYNC starts in a lying deck lane of height h */
static int ui_sync_y(int n, int colw, int h) {          /* two decks: centred on the waveform */
    int under = colw > 46 ? 56 : 48, mid = h / 2 - ui_sync_h(h);
    int low = h - 2 * ui_sync_h(h) - 5;                  /* four: a gap under them */
    if (n == 4 && under > low) return low;
    return n == 2 && mid > under ? mid : under;
}
static void ui_sync_tall(const RzxDeck *d, int x, int y, int w, int bh) {
    int size = w < 50 ? 8 : bh > 16 ? 11 : 9;             /* narrow: MASTER has to fit */
    ui_button(x, y, w, bh, "SYNC", size, d->sync ? 0x000000 : ST_GREY, ST_EDGE, d->sync ? UI_WHITE : ST_FILL);
    ui_button(x, y + bh + 1, w, bh, "MASTER", size, d->master ? 0x000000 : ST_GREY, ST_EDGE,
              d->master ? ST_ORANGE : ST_FILL);
}

static void ui_middle(void) {
    static const int FOUR[4] = {2, 0, 1, 3};        /* decks 3 1 2 4, as on the mixer */
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    int four = g_view & 1, vert = g_view >> 1 & 1, n = four ? 4 : 2;
    char s[8];
    for (int k = 0; k < n; k++) {
        int i = four ? FOUR[k] : (int)g_side_deck[k];
        const RzxDeck *d = &g_decks[i];
        int bar = ui_bar(d);
        snprintf(s, sizeof(s), "%d", bar);
        if (!vert) {
            int h = 480 / n, y = k * h;
            ui_scroll(d, 0, y + 4, 800, h - 8, 0);
            ui_dbox(i, 2, y + 2, 44, 44, NULL);
            ui_sync_tall(d, n == 4 ? 6 : 2, y + ui_sync_y(n, 46, h), 44, ui_sync_h(h));
            if (bar) ui_text(406, y + h - 6, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(0, y + h - 1, 800, 1, ST_EDGE);
        } else {
            int w = 800 / n, x = k * w;
            ui_dbox(i, x + w / 2 - 22, 2, 44, 38, NULL);
            ui_scroll(d, x + 6, 44, w - 12, 388, 1);
            cdj_sync_bar(d, x + 6, 436, w - 12);
            if (bar) ui_text(x + 10, 248, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(x + w - 1, 0, 1, 480, ST_EDGE);
        }
    }
}

/* ---- middle screen: BROWSE ---- */
/* The path at the top; when too long, the levels nearest to here are kept. */
static void ui_path(const char *path, const char *otherwise) {
    char s[520];
    const char *from = path;
    while (strlen(from) > 72) {
        const char *next = strstr(from, RZX_CRUMB);
        if (!next) break;
        from = next + strlen(RZX_CRUMB);
    }
    snprintf(s, sizeof(s), "%s%s", from != path ? "..." RZX_CRUMB : "", from);
    ui_text(12, 22, 16, W_SEMI, UI_WHITE, AT_LEFT, 660, path[0] ? s : otherwise);
}

static void ui_folders(void) {
    char s[32];
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    ui_path(g_tree.path, "FOLDERS");
    snprintf(s, sizeof(s), "%d / %d", g_tree.sel + 1, g_tree.rows);
    ui_text(788, 22, 14, W_SEMI, ST_GREY, AT_RIGHT, 160, s);
    rzx_rect(8, 49, 784, 1, ST_EDGE);
    for (int k = 0; k < g_tree.n; k++) {
        int y = 52 + k * 34, sel = g_tree.first + k == g_tree.sel;
        int x = 20 + 30 * (g_tree.row[k].depth < 8 ? g_tree.row[k].depth : 8);
        rzx_rect(8, y, 784, 32, sel ? (g_opt[OPT_APPEAR] ? 0x9CCBFF : 0x1D4F91) : k % 2 ? 0x0C0D0F : 0x000000);
        if (sel) rzx_rect(8, y, 4, 32, 0x6FB4FF);
        ui_text(x + 8, y + 22, 14, W_SEMI, g_tree.row[k].open ? 0x8FC7FF : ST_GREY, AT_CENTER, 24,
                g_tree.row[k].open ? "\xe2\x96\xbc" : "\xe2\x80\xa2");
        ui_text(x + 30, y + 22, 17, W_SEMI, UI_WHITE, AT_LEFT, 780 - x - 30, g_tree.row[k].name);
    }
}

static void ui_browse(void) {
    char s[320];
    int picked = -1;
    if (g_tree_mode) { ui_folders(); return; }
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x000000);
    ui_path(g_browse.path, "BROWSE");
    snprintf(s, sizeof(s), "%d / %d", g_browse.sel + 1, g_browse.rows);
    ui_text(788, 22, 14, W_SEMI, ST_GREY, AT_RIGHT, 160, s);
    ui_text(92, 44, 11, W_SEMI, ST_GREY, AT_LEFT, 80, "TITLE");
    int stars = !g_opt[OPT_STARS_OFF];             /* without them title and artist are wider */
    int artist = stars ? 412 : 446;
    ui_text(artist, 44, 11, W_SEMI, ST_GREY, AT_LEFT, 80, "ARTIST");
    if (stars) ui_text(586, 44, 11, W_SEMI, ST_GREY, AT_LEFT, 80, "RATING");
    ui_text(728, 44, 11, W_SEMI, ST_GREY, AT_RIGHT, 80, "BPM");
    ui_text(788, 44, 11, W_SEMI, ST_GREY, AT_RIGHT, 40, "KEY");
    rzx_rect(8, 49, 784, 1, ST_EDGE);
    for (int k = 0; k < g_browse.n; k++) {
        int y = 52 + k * 34, sel = g_browse.first + k == g_browse.sel;
        int played = g_browse.row[k].played;          /* green, with a tick */
        uint32_t dim = sel ? UI_WHITE : ST_GREY, name = played ? (sel ? 0x8CFF8C : 0x3FCB4F) : UI_WHITE;
        if (sel) picked = k;
        rzx_rect(8, y, 784, 32, sel ? (g_opt[OPT_APPEAR] ? 0x9CCBFF : 0x1D4F91) : k % 2 ? 0x0C0D0F : 0x000000);
        if (sel) rzx_rect(8, y, 4, 32, 0x6FB4FF);
        if (played) snprintf(s, sizeof(s), "\xe2\x9c\x93");
        else snprintf(s, sizeof(s), "%d", g_browse.first + k + 1);
        ui_text(66, y + 21, played ? 16 : 12, W_SEMI, played ? name : dim, AT_CENTER, 40, s);
        ui_box(14, y + 1, 30, 30, ST_EDGE);
        if (g_browse.row[k].art[0]) ui_thumb(g_browse.row[k].art, 14, y + 1);
        ui_text(92, y + 22, 16, W_SEMI, name, AT_LEFT, artist - 102, g_browse.row[k].title);
        ui_text(artist, y + 22, 14, W_REG, sel ? UI_WHITE : 0xB4B7BD, AT_LEFT, stars ? 162 : 220, g_browse.row[k].artist);
        if (stars) ui_text(586, y + 22, 15, W_REG, g_browse.row[k].rating ? UI_WHITE : ST_GREY, AT_LEFT, 90, ui_stars(g_browse.row[k].rating));
        if (g_browse.row[k].bpm > 0) snprintf(s, sizeof(s), "%.1f", g_browse.row[k].bpm / 100.0);
        else snprintf(s, sizeof(s), "--");
        ui_text(728, y + 22, 15, W_SEMI, UI_WHITE, AT_RIGHT, 60, s);
        int mix = ui_key_mixes(ui_key_at(g_browse.row[k].key), ui_mix_key());
        if (mix) rzx_rect(744, y + 5, 50, 24, 0x2FD06A);
        ui_text(788, y + 22, 14, W_SEMI, mix ? 0x000000 : sel ? UI_WHITE : 0x8FC7FF, AT_RIGHT, 52,
                ui_key_name(g_browse.row[k].key));
    }
    rzx_rect(8, 430, 784, 1, ST_EDGE);
    if (picked >= 0) {                  /* the rest of what is known about the selected track */
        ui_text(12, 450, 13, W_REG, 0xB4B7BD, AT_LEFT, 250, g_browse.picked.genre);
        ui_text(280, 450, 13, W_REG, 0xB4B7BD, AT_LEFT, 500, g_browse.picked.album);
        ui_text(12, 472, 13, W_REG, ST_GREY, AT_LEFT, 776, g_browse.picked.comment);
    }
}
