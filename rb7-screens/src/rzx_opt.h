/* The screen settings, chosen on the middle screen and kept in
 * rzx.ini as "screen.name=number" lines. Value 0 is the default of every setting. */
#pragma once
#include "rzx_files.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RZX_VERSION "v2.3.2"

enum { OPT_THEME, OPT_APPEAR, OPT_TITLE, OPT_PHASE, OPT_JUMP, OPT_LIGHT_OFF, OPT_FILLED, OPT_MENU_OFF, OPT_TIME, OPT_KEY,
       OPT_INFO, OPT_COLUMN_OFF, OPT_CFX_OFF, OPT_NAMES_OFF, OPT_FPS30, OPT_QUALITY, OPT_NEEDLE_OFF, OPT_SHIFT_OFF,
       OPT_END, OPT_LOG, OPT_LOW, OPT_MID, OPT_HIGH,
       OPT_RZX_TITLE, OPT_RZX_COLUMN, OPT_RZX_CFX, OPT_STARS_OFF, OPT_CFX_TWICE, OPT_PHRASE_OFF,
       OPT_FXKNOB_OFF, OPT_FXON_OFF, OPT_LEVER_OFF, OPT_TOP,          /* eight top bar slots from here */
       OPT_N = OPT_TOP + 8 };
#define TOP_ITEMS 14                 /* 0 = none */
static volatile LONG g_opt[OPT_N] = { [OPT_TOP] = 1, 2, 3, 4 };
static volatile LONG g_settings_open, g_settings_tab, g_top_sel;
static volatile LONG g_menu[2];      /* CDJ side screen: 1 pads, 2 memory cues, 3 beat loop, 4 key shift */
static volatile LONG g_last_sample[4]; /* the sampler pad last used: SAMPLER REPEAT repeats it */
static volatile LONG g_cfx_is_multi; /* Sound Color FX is in MULTI mode */

static const char *const OPT_KEY_NAME[OPT_TOP] = { "theme", "appearance", "title", "phase", "jump_buttons", "pad_light_off",
    "pad_filled", "auto_menu_off", "time_shown", "key_shown", "song_info", "deck_column_off", "cfx_panel_off",
    "cue_names_off", "fps30", "quality", "needle_off", "shift_stems_off", "end_warning", "log", "wave_low", "wave_mid",
    "wave_high", "rzx_title", "rzx_column", "rzx_cfx_panel", "stars_off", "cfx_twice", "phrases_off",
    "fx_knob_stems_off", "fx_on_stems_off",
    "lever_stems_off" };
static const int OPT_CHOICES[OPT_TOP] = { 2, 2, 2, 3, 2, 2, 2, 2, 3, 3, 2, 2, 2, 2, 2, 3, 2, 2, 4, 2, 9, 9, 9, 2, 2, 2, 2, 2, 2, 2, 2 };

#define RZX_CDJ_THEME (g_opt[OPT_THEME] == 1)

static const uint32_t OPT_SWATCH[9] = { 0, 0x0055E2, 0x22C7E8, 0x2FD06A, 0xF2C01C, 0xFF6A1A, 0xE3262B, 0xD84FD0, 0xF5F5F5 };
/* the colour of a waveform band: 0 low, 1 mid, 2 high */
static uint32_t rzx_band(int k) {
    static const uint32_t stock[3] = { 0x0055E2, 0xF2AA3C, 0xF5F5F5 };
    int c = (int)g_opt[OPT_LOW + k];
    return c ? OPT_SWATCH[c] : stock[k];
}

static void rzx_opt_defaults(void) {
    for (int k = 0; k < OPT_N; k++) g_opt[k] = k >= OPT_TOP && k < OPT_TOP + 4 ? k - OPT_TOP + 1 : 0;
}

/* view is the middle screen's layout, which the controller's buttons change */
static void rzx_opt_load(volatile LONG *view) {
    char path[MAX_PATH], line[64];
    FILE *f = fopen(rzx_file(path, "rzx.ini"), "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq || strncmp(line, "screen.", 7)) continue;
        *eq = 0;
        const char *name = line + 7;
        int v = atoi(eq + 1), slot;
        for (int k = 0; k < OPT_TOP; k++)
            if (!strcmp(name, OPT_KEY_NAME[k]) && v >= 0 && v < OPT_CHOICES[k]) g_opt[k] = v;
        if (sscanf(name, "top%d", &slot) == 1 && slot >= 0 && slot < 8 && v >= 0 && v < TOP_ITEMS) g_opt[OPT_TOP + slot] = v;
        if (!strcmp(name, "view") && v >= 0 && v < 4) *view = v;
    }
    fclose(f);
}

/* Writes the file when something has changed since the last call. */
static void rzx_opt_save(LONG view) {
    static LONG was[OPT_N + 1];
    LONG now[OPT_N + 1];
    for (int k = 0; k < OPT_N; k++) now[k] = g_opt[k];
    now[OPT_N] = view;
    if (!memcmp(was, now, sizeof(was))) return;
    memcpy(was, now, sizeof(was));
    /* the file's other lines (log, fps, addresses) are kept as they are */
    char path[MAX_PATH], line[256];
    static char keep[16384];
    size_t used = 0;
    FILE *f = fopen(rzx_file(path, "rzx.ini"), "r");
    while (f && fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "screen.", 7)) continue;
        size_t n = strlen(line);
        if (used + n + 2 >= sizeof(keep)) { fclose(f); return; }     /* too big to keep safely */
        memcpy(keep + used, line, n);
        used += n;
        if (line[n - 1] != '\n') keep[used++] = '\n';
    }
    if (f) fclose(f);
    f = fopen(path, "w");
    if (!f) return;
    fwrite(keep, 1, used, f);
    for (int k = 0; k < OPT_TOP; k++) fprintf(f, "screen.%s=%ld\n", OPT_KEY_NAME[k], now[k]);
    for (int k = 0; k < 8; k++) fprintf(f, "screen.top%d=%ld\n", k, now[OPT_TOP + k]);
    fprintf(f, "screen.view=%ld\n", view);
    fclose(f);
}

/* ---- the top bar's buttons ---- */
static int rzx_top_count(void) {
    int n = 0;
    while (n < 8 && g_opt[OPT_TOP + n]) n++;
    return n;
}
/* width of one button, and x of the first */
static int rzx_top_w(void) { int n = rzx_top_count(); return n <= 6 ? 74 : (800 - 300) / n - 4; }
static int rzx_top_x(void) { return 800 - rzx_top_count() * (rzx_top_w() + 4); }

static int rzx_cfx_panel_on(void) { return RZX_CDJ_THEME ? !g_opt[OPT_CFX_OFF] : (int)g_opt[OPT_RZX_CFX]; }

/* is anything added to the RZX theme's middle screen? */
static int rzx_mid_extras(void) { return g_opt[OPT_INFO] || g_opt[OPT_RZX_COLUMN] || (g_opt[OPT_RZX_CFX] && g_cfx_is_multi); }

/* add, remove and move, keeping the slots filled from the left */
static void rzx_top_add(int item) {
    int n = rzx_top_count();
    for (int k = 0; k < n; k++) if (g_opt[OPT_TOP + k] == item) return;
    if (n < 8) g_opt[OPT_TOP + n] = item;
}
static void rzx_top_remove(int at) {
    int n = rzx_top_count();
    if (at < 0 || at >= n) return;
    for (int k = at; k < 7; k++) g_opt[OPT_TOP + k] = g_opt[OPT_TOP + k + 1];
    g_opt[OPT_TOP + 7] = 0;
}
static void rzx_top_move(int by) {
    int n = rzx_top_count(), a = (int)g_top_sel, b = a + by;
    if (a < 0 || a >= n || b < 0 || b >= n) return;
    LONG t = g_opt[OPT_TOP + a];
    g_opt[OPT_TOP + a] = g_opt[OPT_TOP + b];
    g_opt[OPT_TOP + b] = t;
    g_top_sel = b;
}
