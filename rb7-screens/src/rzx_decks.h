/* Reads the four decks from rekordbox's memory, loads each track's ANLZ
 * waveform, and draws our own three 800x480 screens. Read-only towards
 * rekordbox. The reader takes a process handle so a test exe can share it. */
#ifndef RZX_DECKS_H
#define RZX_DECKS_H

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rzx_render.h"
#include "rzx_opt.h"


typedef struct {
    int loaded;
    float bpm;
    double pos;           /* seconds */
    char title[256], artist[256];
    char path[520];       /* ANLZ0000.DAT, UTF-8 */
    uint8_t *wave;        /* 150 entries/s of {low, mid, high} */
    int wave_n;
    uint8_t *grid;        /* PQTZ entries: u16 beat, u16 bpm*100, u32 ms (big-endian) */
    int grid_n;
    struct { float at; uint8_t kind; } phrase[64];   /* phrase analysis: start ms, PSSI kind */
    int phrase_n, mood;               /* mood 1 high, 2 mid, 3 low */
    float phrase_end;                 /* ms */
    DWORD moved_at;                   /* tick the play position last moved */
    char key[16];
    char album[128], genre[64], comment[128];
    int rating;
    char details_path[520];             /* the track those four belong to */
    int master;
    int sync, slip;
    int mem_n;                        /* memory cues */
    float mem[10];
    char mem_note[10][48];
    char note[8][48];     /* hot cue comments, UTF-8 */
    int quantize;
    int auto_cue;
    int remain;           /* time display counts down */
    int quantize_saved;
    char art[520];        /* artwork jpg, UTF-8; empty = none */
    int tempo_range;      /* percent; 0 = unknown */
    int master_tempo;
    float jump;           /* beat jump size in beats; 0 = unknown */
    float loop_size;      /* selected auto beat loop, beats; 0 = unknown */
    int loop;             /* a loop is running */
    float loop_in, loop_out;   /* ms */
    float cue;            /* CUE point, ms; < 0 = none */
    float hot[8];         /* hot cues A..H, ms; < 0 = empty */
    uint8_t hot_color[8]; /* rekordbox colour number; 0 = unknown */
} RzxDeck;

static RzxDeck g_decks[4];
#ifndef RZX_HAVE_SIDE_DECK
static volatile LONG g_flip_remain[4];   /* time display toggled by a tap or button */
static volatile LONG g_flip_cue[4];      /* auto cue, the same way */
static volatile LONG g_flip_mt[4];       /* master tempo, the same way */
static volatile LONG g_browse_at;        /* tick of the last browse movement, 0 = none */
static volatile LONG g_back_at, g_push_at;   /* BACK and the browse knob's push, last pressed */
static volatile LONG g_side_deck[2] = { 0, 1 };   /* deck shown on the left / right screen */
static volatile LONG g_vinyl[4];         /* 0 = not told yet, 1 = vinyl mode, 2 = off */
static volatile LONG g_pads[4];          /* pad mode per deck, 0 = hot cue, in note order */
static volatile LONG g_view;             /* middle screen: bit 0 = four decks, bit 1 = vertical */
/* side screen: 0 pad info, 1 track info, 2 memory cues, 3 combo FX, 4 sampler repeat */
static volatile LONG g_sview[2];
static volatile LONG g_info2[2];         /* track info shows two decks */
static volatile LONG g_zoom = 2;         /* index into RZX_ZOOM */
static const double RZX_ZOOM[6] = { 1, 1.5, 2, 3, 4, 6 };   /* waveform entries per pixel */
static volatile LONG g_releaselist[2], g_color_off[4] = {1, 1, 1, 1};
static volatile LONG g_xy_setup[2], g_xy_hold[2], g_cfxmenu, g_cfxpick;
static volatile LONG g_pad_held[4], g_pad_at[4][8];
/* Stems by SHIFT + a mixer channel's knobs: [deck][TRIM, HI, MID, LOW] */
static volatile LONG g_stems_on;                 /* track separation is enabled in rekordbox */
static volatile LONG g_stems3;                   /* 3 stems: no separate BASS */
static volatile LONG g_shift[4];                 /* tick SHIFT went down, 0 = up */
static volatile LONG g_stem_moved[4];            /* tick a stem knob last moved */
static volatile LONG g_stem_level[4][4] = {{8192, 8192, 8192, 8192}, {8192, 8192, 8192, 8192},
                                           {8192, 8192, 8192, 8192}, {8192, 8192, 8192, 8192}};
static volatile LONG g_bass_off[4];
static volatile LONG g_stem_open[2];             /* opened by the STEMS button, per side */
/* RESET / FADE: tick it was asked for (0 = none) and how long to take, ms */
static volatile LONG g_stem_ramp[4][4], g_stem_ramp_ms[4][4];
#endif
/* the reader writes g_decks exclusively; the three screen threads draw shared */
static SRWLOCK g_deck_lock = SRWLOCK_INIT;

static int rzx_rd(HANDLE p, uintptr_t addr, void *out, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(p, (LPCVOID)addr, out, n, &got) && got == n;
}

static uintptr_t rzx_q(HANDLE p, uintptr_t addr) {
    uintptr_t v = 0;
    if (!addr || !rzx_rd(p, addr, &v, sizeof(v))) return 0;
    return (v > 0x10000 && v < 0x7FFFFFFFFFFFULL) ? v : 0;
}

static void rzx_str(HANDLE p, uintptr_t addr, char *out, size_t cap) {
    out[0] = 0;
    if (!addr) return;
    size_t n = 0;
    while (n + 1 < cap) {
        char c;
        if (!rzx_rd(p, addr + n, &c, 1) || !c) break;
        out[n++] = c;
    }
    out[n] = 0;
}

#include "rzx_profile.h"

static uint32_t rzx_be32(const uint8_t *b) {
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

/* Loads the 3-band scrolling waveform (PWV7) from the track's .2EX file. */
static uint8_t *rzx_load_wave(const char *dat_path, int *count) {
    char path[520];
    *count = 0;
    snprintf(path, sizeof(path), "%s", dat_path);
    char *dot = strrchr(path, '.');
    if (!dot || strlen(dot) != 4) return NULL;
    memcpy(dot, ".2EX", 4);

    wchar_t wide[520];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 520)) return NULL;
    FILE *f = _wfopen(wide, L"rb");
    if (!f) return NULL;

    uint8_t h[24], *wave = NULL;
    if (fread(h, 1, 12, f) == 12 && memcmp(h, "PMAI", 4) == 0) {
        long at = (long)rzx_be32(h + 4);
        while (!fseek(f, at, SEEK_SET) && fread(h, 1, 24, f) >= 12) {
            uint32_t head = rzx_be32(h + 4), size = rzx_be32(h + 8);
            if (memcmp(h, "PWV7", 4) == 0) {
                uint32_t each = rzx_be32(h + 12), n = rzx_be32(h + 16);
                if (each == 3 && n > 0 && n < 4000000 && !fseek(f, at + (long)head, SEEK_SET)) {
                    wave = malloc((size_t)n * 3);
                    if (wave && fread(wave, 3, n, f) == n) *count = (int)n;
                    else { free(wave); wave = NULL; }
                }
                break;
            }
            if (size < 12) break;
            at += (long)size;
        }
    }
    fclose(f);
    return wave;
}

/* Loads the beat grid (PQTZ) from the track's ANLZ0000.DAT. */
static uint8_t *rzx_load_grid(const char *path, int *count) {
    wchar_t wide[520];
    *count = 0;
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 520)) return NULL;
    FILE *f = _wfopen(wide, L"rb");
    if (!f) return NULL;
    uint8_t h[24], *grid = NULL;
    if (fread(h, 1, 12, f) == 12 && memcmp(h, "PMAI", 4) == 0) {
        long at = (long)rzx_be32(h + 4);
        while (!fseek(f, at, SEEK_SET) && fread(h, 1, 24, f) >= 12) {
            uint32_t head = rzx_be32(h + 4), size = rzx_be32(h + 8);
            if (memcmp(h, "PQTZ", 4) == 0) {
                uint32_t n = rzx_be32(h + 20);
                if (n > 0 && n < 200000 && !fseek(f, at + (long)head, SEEK_SET)) {
                    grid = malloc((size_t)n * 8);
                    if (grid && fread(grid, 8, n, f) == n) *count = (int)n;
                    else { free(grid); grid = NULL; }
                }
                break;
            }
            if (size < 12) break;
            at += (long)size;
        }
    }
    fclose(f);
    return grid;
}

/* Phrase analysis (PSSI in ANLZ0000.EXT), its beat numbers turned into times
 * with the beat grid. Tracks without it have no phrases. */
static void rzx_load_phrases(RzxDeck *d, const char *dat_path) {
    static const uint8_t MASK[19] = {0xCB, 0xE1, 0xEE, 0xFA, 0xE5, 0xEE, 0xAD, 0xEE, 0xE9, 0xD2,
                                     0xE9, 0xEB, 0xE1, 0xE9, 0xF3, 0xE8, 0xE9, 0xF4, 0xE1};
    char path[520];
    d->phrase_n = 0;
    snprintf(path, sizeof(path), "%s", dat_path);
    char *dot = strrchr(path, '.');
    if (!dot || strlen(dot) != 4 || d->grid_n < 1) return;
    memcpy(dot, ".EXT", 4);
    wchar_t wide[520];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 520)) return;
    FILE *f = _wfopen(wide, L"rb");
    if (!f) return;
    uint8_t h[12], tag[32 + 24 * 64];
    if (fread(h, 1, 12, f) == 12 && memcmp(h, "PMAI", 4) == 0) {
        long at = (long)rzx_be32(h + 4);
        while (!fseek(f, at, SEEK_SET) && fread(h, 1, 12, f) == 12) {
            uint32_t size = rzx_be32(h + 8);
            if (size < 12) break;
            if (memcmp(h, "PSSI", 4) != 0) { at += (long)size; continue; }
            size_t got = size < sizeof(tag) ? size : sizeof(tag);
            if (fseek(f, at, SEEK_SET) || fread(tag, 1, got, f) != got || got < 32 || rzx_be32(tag + 12) != 24) break;
            int n = tag[16] << 8 | tag[17];
            if ((tag[18] << 8 | tag[19]) > 20)          /* masked, as in files on USB sticks */
                for (size_t i = 18; i < got; i++) tag[i] ^= (uint8_t)(MASK[(i - 18) % 19] + n);
            d->mood = tag[18] << 8 | tag[19];
            int end = tag[26] << 8 | tag[27];
            for (int k = 0; k < n && k < 64 && 32 + 24 * (size_t)(k + 1) <= got; k++) {
                const uint8_t *e = tag + 32 + 24 * k;
                int beat = e[2] << 8 | e[3];
                if (beat < 1 || beat > d->grid_n) break;
                d->phrase[d->phrase_n].at = (float)rzx_be32(d->grid + 8 * (size_t)(beat - 1) + 4);
                d->phrase[d->phrase_n++].kind = e[5];
            }
            if (end < 1 || end > d->grid_n) end = d->grid_n;
            d->phrase_end = (float)rzx_be32(d->grid + 8 * (size_t)(end - 1) + 4);
            break;
        }
    }
    fclose(f);
}

/* The audio engine's four cue objects sit in no fixed pointer chain, so they are
 * found by their vtable: first the objects, then the array listing them in deck
 * order. Runs on its own thread so the screens keep drawing. */
#define RZX_CUE_VTABLE g_prof.vt_cue

static volatile uintptr_t g_cue_array;    /* 4 pointers, deck 1..4 */
static volatile LONG g_cue_scanning;
static HANDLE g_cue_proc;
static uintptr_t g_cue_vt;

#define RZX_CUE_CANDIDATES 64

static void (*g_scan_log)(const char *, ...);   /* set by the DLL; unused in tests */

/* Memory scans are the heaviest thing done in the background: they run at the
 * lowest priority, rest often, and after a miss wait longer each time. */
static void rzx_scan_breathe(void) {
    static __thread unsigned n;
    if ((++n & 15) == 0) Sleep(2);
}

static void rzx_scan_done(const char *what, DWORD began, int found, volatile LONG *busy) {
    static DWORD wait[2] = { 5000, 5000 };
    DWORD *w = &wait[what[0] == 'c'];
    *w = found ? 5000 : (*w < 60000 ? *w * 2 : 60000);
    if (g_scan_log) g_scan_log("scan %s: %s in %lu ms, next allowed in %lu ms", what,
                               found ? "found" : "NOT found", GetTickCount() - began, *w);
    Sleep(*w);
    *busy = 0;
}

/* One pass over private memory. With find_array 0 it
 * collects 16-aligned addresses that start with the vtable (stale copies included,
 * held inverted so the scan cannot find its own list);
 * with find_array 1 it returns the address of four distinct candidates in a row. */
static uintptr_t rzx_scan(HANDLE p, uintptr_t *objs, int *n, int find_array) {
    int own = GetProcessId(p) == GetCurrentProcessId();
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000, found = 0;
    while (buf && !found && VirtualQueryEx(p, (LPCVOID)at, &m, sizeof(m))) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28) &&
            !(own && (uintptr_t)&m >= start && (uintptr_t)&m < end)) {
            for (uintptr_t c = start; c < end && !found; c += (1 << 20) - 32) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                if (own && c < (uintptr_t)buf + (1 << 20) && c + len > (uintptr_t)buf) continue;
                rzx_scan_breathe();
                if (!rzx_rd(p, c, buf, len)) continue;
                const uint64_t *q = (const uint64_t *)buf;
                for (size_t i = 0; i < len / 8 && !found; i++) {
                    if (!find_array) {
                        uintptr_t here = c + i * 8;
                        if (q[i] != g_cue_vt || (here & 15) || *n >= RZX_CUE_CANDIDATES) continue;
                        int seen = 0;
                        for (int k = 0; k < *n; k++) seen |= objs[k] == ~here;
                        if (!seen) objs[(*n)++] = ~here;
                    } else if (i + 3 < len / 8) {
                        int j = 0;
                        for (; j < 4; j++) {
                            int k = 0;
                            while (k < *n && objs[k] != ~(uintptr_t)q[i + j]) k++;
                            if (k == *n) break;
                            int again = 0;
                            for (int e = 0; e < j; e++) again |= q[i + e] == q[i + j];
                            if (again) break;
                        }
                        if (j == 4) found = c + i * 8;
                    }
                }
            }
        }
        if (end <= at) break;
        at = end;
    }
    free(buf);
    return found;
}

static DWORD WINAPI rzx_cue_thread(LPVOID unused) {
    (void)unused;
    uintptr_t objs[RZX_CUE_CANDIDATES];
    int n = 0;
    DWORD began = GetTickCount();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    rzx_scan(g_cue_proc, objs, &n, 0);
    g_cue_array = n >= 4 ? rzx_scan(g_cue_proc, objs, &n, 1) : 0;
    rzx_scan_done("cues", began, g_cue_array != 0, &g_cue_scanning);
    return 0;
}

/* Cue object of deck i, or 0 while it is still being looked for. */
static uintptr_t rzx_cue_obj(HANDLE p, uintptr_t base, int i) {
    g_cue_vt = base + RZX_CUE_VTABLE;
    uintptr_t o = g_cue_array ? rzx_q(p, g_cue_array + 8 * i) : 0;
    if (o && rzx_q(p, o) == g_cue_vt) return o;
    if (InterlockedCompareExchange(&g_cue_scanning, 1, 0) == 0) {
        g_cue_proc = p;
        HANDLE t = CreateThread(NULL, 0, rzx_cue_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
        else g_cue_scanning = 0;
    }
    return 0;
}

#include "rzx_colors.h"
#include "rzx_browse.h"

/* Beat jump size and auto cue are saved by rekordbox to its settings file as
 * soon as they change; read it again only when it has been rewritten. */
static void rzx_read_settings(void) {
    static DWORD checked;
    static FILETIME seen;
    if (GetTickCount() - checked < 500) return;
    checked = GetTickCount();

    wchar_t path[520];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", path, 400);
    if (!n || n >= 400) return;
    wcscat(path, L"\\Pioneer\\rekordbox6\\rekordbox3.settings");
    WIN32_FILE_ATTRIBUTE_DATA at;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &at) || !CompareFileTime(&at.ftLastWriteTime, &seen)) return;
    FILE *f = _wfopen(path, L"rb");
    if (!f) return;
    static char text[1 << 20];
    size_t len = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[len] = 0;
    if (!strstr(text, "</PROPERTIES>")) return;     /* caught half written: retry */
    seen = at.ftLastWriteTime;
    InterlockedExchange(&g_stems_on, strstr(text, "name=\"TrackSeparationEnable\" val=\"1\"") != NULL);
    InterlockedExchange(&g_stems3, strstr(text, "name=\"Enable4Stems\" val=\"0\"") != NULL);
    for (int i = 0; i < 4; i++) {
        char key[64];
        const char *v;
        snprintf(key, sizeof(key), "name=\"Player%d_BeatJumpBeat\" val=\"", i + 1);
        v = strstr(text, key);
        g_decks[i].jump = v ? (float)atof(v + strlen(key)) : 0;
        /* selected auto loop, decks from 0: 11 = 4 beats, 13 = 16 beats */
        snprintf(key, sizeof(key), "name=\"Player%d_AutoBeatLoopID_PlayerControllPanel\" val=\"", i);
        v = strstr(text, key);
        int id = v ? atoi(v + strlen(key)) : 0;
        g_decks[i].loop_size = id >= 3 && id <= 18 ? (float)(1 << (id - 3)) / 64 : 0;
        snprintf(key, sizeof(key), "name=\"AutoCueEnableDeck%d\" val=\"", i + 1);
        v = strstr(text, key);
        int cue = v && atoi(v + strlen(key)) != 0;
        if (cue != g_decks[i].auto_cue) InterlockedExchange(&g_flip_cue[i], 0);
        g_decks[i].auto_cue = cue;
        /* these two count players from 1 and from 0 respectively */
        snprintf(key, sizeof(key), "name=\"Player%d_Quantize\" val=\"", i + 1);
        v = strstr(text, key);
        g_decks[i].quantize_saved = v && atoi(v + strlen(key)) != 0;
        snprintf(key, sizeof(key), "name=\"Player%d_TimeMode\" val=\"", i);
        v = strstr(text, key);
        int remain = v && atoi(v + strlen(key)) == 1;
        if (remain != g_decks[i].remain) InterlockedExchange(&g_flip_remain[i], 0);
        g_decks[i].remain = remain;
        snprintf(key, sizeof(key), "name=\"Player%d_MasterTempo\" val=\"", i);
        v = strstr(text, key);
        int mt = v && atoi(v + strlen(key)) != 0;
        if (mt != g_decks[i].master_tempo) InterlockedExchange(&g_flip_mt[i], 0);
        g_decks[i].master_tempo = mt;
    }
}

#include "rzx_fx.h"

/* Refreshes all four decks. Returns 0 if no offset set matches this build. */
static int rzx_read_decks(HANDLE p, uintptr_t base) {
    static int ready;
    const RzxProfile *off = &g_prof;
    if (!ready) {
        /* the file's addresses on the first built-in, then each built-in */
        for (int i = -1; i < RZX_BUILTINS && !ready; i++) {
            RzxProfile o = RZX_BUILTIN[i < 0 ? 0 : i].p;
            if (i < 0 && !rzx_profile_file(&o)) continue;
            char s[520];
            for (int d = 0; d < 4 && !ready; d++) {   /* needs a track on any deck */
                rzx_str(p, rzx_q(p, rzx_q(p, rzx_q(p, base + o.anlz) + 8 + 8 * d) + 0x3F0), s, sizeof(s));
                if (strstr(s, "ANLZ")) {
                    g_prof = o;
                    rzx_profile_finish(p, base, i < 0 ? "from file" : RZX_BUILTIN[i].version, i < 0, g_scan_log);
                    ready = 1;
                }
            }
        }
        if (!ready) return 0;
    }

    rzx_read_settings();
    g_fx[0].found = g_fx[1].found = 0;
    if (off->vt_fx_panel != RZX_NONE) rzx_read_fx(p, base);
    for (int i = 0; i < 4; i++) {
        RzxDeck *d = &g_decks[i];
        uintptr_t obj = rzx_q(p, rzx_q(p, rzx_q(p, base + off->bpm) + 8 * i) + off->bpm_obj);
        float bpm = 0;
        long long samples = 0;
        d->loaded = obj && rzx_rd(p, obj + 0x1A0, &bpm, 4) && rzx_rd(p, obj + 0x130, &samples, 8);

        char path[520], title[256], artist[256] = "";
        rzx_str(p, rzx_q(p, rzx_q(p, rzx_q(p, base + off->anlz) + 8 + 8 * i) + 0x3F0), path, sizeof(path));
        uintptr_t info = rzx_q(p, rzx_q(p, rzx_q(p, base + off->title) + off->title_path0) + off->title_path1);
        info = rzx_q(p, info + (off->title_path1 == 0x410 ? 0x80 : 0) + 8 * i);
        rzx_str(p, rzx_q(p, rzx_q(p, info + off->title_tail0) + off->title_tail1), title, sizeof(title));
        if (off->artist)
            rzx_str(p, rzx_q(p, rzx_q(p, info + off->title_tail0) + off->artist), artist, sizeof(artist));

        if (!strstr(path, "ANLZ")) d->loaded = 0;
        /* an emptied deck keeps its last track's analysis path, but has no title or tempo */
        if (!title[0] && bpm <= 0) { d->loaded = 0; path[0] = 0; }
        if (strcmp(path, d->path) != 0) {
            free(d->wave);
            d->wave = rzx_load_wave(path, &d->wave_n);
            free(d->grid);
            d->grid = rzx_load_grid(path, &d->grid_n);
            rzx_load_phrases(d, path);
            snprintf(d->path, sizeof(d->path), "%s", path);
            g_browse_at = 0;            /* a track was loaded: back to the decks */
            g_rows_wanted = 1;          /* and read its cues again */
        }
        rzx_str(p, rzx_q(p, rzx_q(p, rzx_q(p, base + off->anlz) + 8 + 8 * i) + 0x3E8), d->art, sizeof(d->art));
        d->tempo_range = 0;
        d->key[0] = 0;
        d->master = 0;
        d->sync = d->slip = 0;
        memset(d->note, 0, sizeof(d->note));
        d->mem_n = 0;
        d->quantize = d->quantize_saved;   /* replaced by the live button on 7.2.20 */
        d->loop = 0;
        d->cue = -1;
        for (int k = 0; k < 8; k++) d->hot[k] = -1;
        if (off->uiplayer) {                /* SongInfo via UiPlayer */
            uintptr_t ui = rzx_q(p, rzx_q(p, rzx_q(p, base + off->uiplayer) + 0x4C0) + 0x50 + 8 * i);
            rzx_str(p, rzx_q(p, rzx_q(p, ui + 0x4D0) + 0x40), d->key, sizeof(d->key));
            uint32_t range = 0;         /* UiPlayer TempoRange property */
            if (rzx_rd(p, ui + 0x50C, &range, 4) && range <= 100) d->tempo_range = (int)range;
            uint8_t flag = 1;           /* 0 on the master deck, 1 on the others */
            uintptr_t w = rzx_q(p, ui + 0x938);
            d->master = w && rzx_rd(p, w + 0x94, &flag, 1) && flag == 0;
            uint8_t q = 1;              /* same kind of button state: 0 = lit */
            w = rzx_q(p, ui + 0xA10);
            d->quantize = w && rzx_rd(p, w + 0x94, &q, 1) && q == 0;
            uint8_t on = 1;             /* SYNC and SLIP, the same kind of button state */
            w = rzx_q(p, ui + 0x918);
            d->sync = w && rzx_rd(p, w + 0x94, &on, 1) && on == 0;
            on = 1;
            w = rzx_q(p, ui + 0x970);
            d->slip = w && rzx_rd(p, w + 0x94, &on, 1) && on == 0;
            uint8_t l = 1;
            w = rzx_q(p, ui + 0x838);
            d->loop = w && rzx_rd(p, w + 0x94, &l, 1) && l == 0;
        }
        if (off->vt_cue != RZX_NONE) {
            /* audio engine cue list: 16-byte {float ms, ...}; slot 0 = CUE, 5.. = hot cues */
            uintptr_t cues = rzx_cue_obj(p, base, i);
            uint8_t tab[16 * 13];
            if (!cues) d->loop = 0;
            if (d->loaded && cues && rzx_rd(p, cues + 0x230, tab, sizeof(tab))) {
                memcpy(&d->cue, tab, 4);
                memcpy(&d->loop_in, tab + 16, 4);     /* slots 1, 2: loop points */
                memcpy(&d->loop_out, tab + 32, 4);
                if (d->loop_in < 0 || d->loop_out <= d->loop_in) d->loop = 0;
                for (int k = 0; k < 8; k++) memcpy(&d->hot[k], tab + 16 * (5 + k), 4);
                if (off->vt_row != RZX_NONE) rzx_hot_colors(p, base, d);
            }
        }
        double pos = (double)samples / 44100.0;
        rzx_played_step(i, d->path, pos - d->pos, d->loaded);
        if (pos != d->pos) d->moved_at = GetTickCount();
        d->pos = pos;
        d->bpm = bpm;
        snprintf(d->title, sizeof(d->title), "%s", title);
        snprintf(d->artist, sizeof(d->artist), "%s", artist);
    }
    if (off->vt_list != RZX_NONE && off->vt_record != RZX_NONE) {
        rzx_read_browse(p, base);
        static DWORD tried[4];
        for (int i = 0; i < 4; i++) {
            RzxDeck *d = &g_decks[i];
            if (strcmp(d->path, d->details_path) == 0) continue;
            d->album[0] = d->genre[0] = d->comment[0] = 0;
            d->rating = 0;
            if (!d->loaded || !g_browse_records || (tried[i] && GetTickCount() - tried[i] < 5000)) continue;
            tried[i] = GetTickCount() | 1;
            uintptr_t rec = rzx_record_of(p, base, d->path);
            if (!rec) continue;
            RzxDetails info;
            rzx_details(p, rec, &info);
            snprintf(d->album, sizeof(d->album), "%s", info.album);
            snprintf(d->genre, sizeof(d->genre), "%s", info.genre);
            snprintf(d->comment, sizeof(d->comment), "%s", info.comment);
            d->rating = info.rating;
            snprintf(d->details_path, sizeof(d->details_path), "%s", d->path);
            tried[i] = 0;
        }
    }
    return 1;
}

/* ---- drawing ---- */
static __thread HDC g_dc;            /* one canvas per screen thread */
static __thread uint32_t *g_px;
static __thread HFONT g_big, g_small;
static __thread uint8_t *g_rgb;

static void rzx_gfx_init(void) {
    if (g_dc) return;
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = RZX_FRAME_W;
    bi.bmiHeader.biHeight = -RZX_FRAME_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    g_dc = CreateCompatibleDC(NULL);
    SelectObject(g_dc, CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, (void **)&g_px, NULL, 0));
    g_big = CreateFontA(40, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
    g_small = CreateFontA(24, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
    SetBkMode(g_dc, TRANSPARENT);
    g_rgb = malloc(RZX_FRAME_W * RZX_FRAME_H * 3);
}

static void rzx_rect(int x, int y, int w, int h, uint32_t rgb) {
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < RZX_FRAME_H; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < RZX_FRAME_W; xx++)
            g_px[yy * RZX_FRAME_W + xx] = rgb;
}

static void rzx_text(int x, int y, int max_w, HFONT font, COLORREF color, const char *utf8) {
    wchar_t wide[256];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, 256)) return;
    RECT r = { x, y, x + max_w, y + 60 };
    SelectObject(g_dc, font);
    SetTextColor(g_dc, color);
    DrawTextW(g_dc, wide, -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    GdiFlush();
}

/* Draws entries [first, first + per_px * RZX_FRAME_W) around the centre line mid_y. */
static void rzx_wave_span(const RzxDeck *d, double first, double per_px, int x0, int width, int mid_y, int half) {
    const uint32_t color[3] = { rzx_band(0), rzx_band(1), rzx_band(2) };
    for (int x = 0; d->wave && x < width; x++) {
        int a = (int)(first + x * per_px), b = (int)(first + (x + 1) * per_px);
        if (b <= a) b = a + 1;
        if (a < 0) a = 0;
        if (b > d->wave_n) b = d->wave_n;
        for (int k = 0; k < 3; k++) {
            int v = 0;
            for (int i = a; i < b; i++)
                if (d->wave[i * 3 + k] > v) v = d->wave[i * 3 + k];
            int h = v * half / 128;
            if (h > half) h = half;
            if (h) rzx_rect(x0 + x, mid_y - h, 1, 2 * h, color[k]);
        }
    }
}

#include "rzx_jpeg.h"
#include "rzx_padfx.h"
#include "rzx_ui.h"

/* Light appearance: greys, black and white are turned over, colours and artwork stay. */
static void rzx_light(void) {
    for (int y = 0; y < RZX_FRAME_H; y++)
        for (int x = 0; x < RZX_FRAME_W; x++) {
            uint32_t *p = &g_px[y * RZX_FRAME_W + x], c = *p;
            int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
            int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            if (hi - lo >= 40) continue;
            int art = 0;
            for (int k = 0; k < g_art_n; k++) {
                const int *a = g_art_rect[k];
                art |= x >= a[0] && x < a[0] + a[2] && y >= a[1] && y < a[1] + a[3];
            }
            if (!art) *p = (uint32_t)(255 - r) << 16 | (uint32_t)(255 - g) << 8 | (uint32_t)(255 - b);
        }
}

/* port: 45123 = middle overview, 45124 = left deck, 45125 = right deck. */
/* JPEG quality of the screens: quality= in rzx.ini. Lower values show halos
 * around text and coloured edges. */
static __thread int g_quality = 93;
static __thread int rzx_new_picture;    /* the last frame differs from the one before */

/* The screens only show our pictures once the handshake with the controller is
 * done, so the boot screen stays a while past that. */
static volatile LONG g_armed_at;

static unsigned rzx_render_screen(int port, uint8_t *out, unsigned cap) {
    rzx_gfx_init();
    uint8_t *rgb = g_rgb;
    if (!rgb) return 0;
    rzx_rect(0, 0, RZX_FRAME_W, RZX_FRAME_H, 0x0A0A0E);
    AcquireSRWLockShared(&g_deck_lock);
    g_art_n = 0;
    static volatile LONG boot_at;                    /* the first picture drawn */
    if (!boot_at) InterlockedCompareExchange(&boot_at, (LONG)(GetTickCount() | 1), 0);
    static volatile LONG booted;
    if (!booted && (g_armed_at ? (LONG)(GetTickCount() - (DWORD)g_armed_at) >= RZX_BOOT_MS
                               : (LONG)(GetTickCount() - (DWORD)boot_at) >= 20000)) booted = 1;
    if (!booted) ui_boot();
    else if (port == 45123 && g_cfxmenu) ui_cfx_menu();
    else if (port == 45123 && rzx_browse_showing()) ui_browse();
    else if (port == 45123 && g_settings_open) ui_settings();
    else if (port == 45123) { if (RZX_CDJ_THEME) cdj_middle(); else if (rzx_mid_extras()) rzx_middle_more(); else { g_ui_nonames = g_opt[OPT_NAMES_OFF]; ui_middle(); g_ui_nonames = 0; } ui_gear(); }
    else ui_side((int)g_side_deck[port == 45125], port == 45125);
    ReleaseSRWLockShared(&g_deck_lock);
    GdiFlush();
    if (g_opt[OPT_APPEAR]) rzx_light();
    /* an unchanged picture (a stopped deck) reuses the last compression */
    static __thread uint64_t last_hash;
    static __thread uint8_t *last_jpeg;
    static __thread unsigned last_len;
    uint64_t hash = 1469598103934665603ULL ^ (uint64_t)g_quality;
    const uint64_t *q = (const uint64_t *)g_px;
    for (int i = 0; i < RZX_FRAME_W * RZX_FRAME_H / 2; i++) hash = (hash ^ q[i]) * 1099511628211ULL;
    if (hash != last_hash || !last_len) {
        if (!last_jpeg) last_jpeg = malloc(262144);
        last_len = last_jpeg ? rzx_jpeg(g_px, RZX_FRAME_W, RZX_FRAME_H, g_quality, last_jpeg, 262144) : 0;
        if (last_jpeg && !last_len) {   /* too busy a picture to fit */
            int full = g_jpeg_full;
            g_jpeg_full = 0;
            last_len = rzx_jpeg(g_px, RZX_FRAME_W, RZX_FRAME_H, 80, last_jpeg, 262144);
            g_jpeg_full = full;
        }
        rzx_new_picture = 1;
        last_hash = hash;
    }
    if (!last_len || last_len > cap) return 0;
    memcpy(out, last_jpeg, last_len);
    return last_len;
}

#endif
