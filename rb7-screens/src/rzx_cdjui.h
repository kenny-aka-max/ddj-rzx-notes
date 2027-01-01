/* The CDJ-3000 style screens and the settings pages. Included by rzx_ui.h; touch
 * areas are in rzx_touch.h and follow these positions. */
#pragma once

static const char *const TOP_NAME[TOP_ITEMS][2] = { {"", ""}, {"STEMS", ""}, {"BEAT", "LOOP"}, {"KEY", "SHIFT"},
    {"BEAT", "JUMP"}, {"HOT", "CUE"}, {"PAD", "FX1"}, {"PAD", "FX2"}, {"SLICER", ""}, {"SLICER", "LOOP"},
    {"SAMPLER", ""}, {"VELOCITY", "SAMPLER"}, {"MEMORY", "CUE"}, {"TRACK", "INFO"} };
/* the pad mode a top bar button opens, or -1 */
static const int TOP_MODE[TOP_ITEMS] = { -1, -1, -1, -1, 4, 0, 1, 5, 2, 6, 3, 7, -1, -1 };

/* rekordbox's own colour of a PAD FX effect, from its settings file
 * (PadFxColor<NAME> val=number, the numbers of the hot cue palette) */
static uint32_t cdj_fx_rgb(const char *name, uint32_t otherwise) {
    static struct { char name[24]; int colour; } list[64];
    static int n;
    static DWORD checked;
    if (!checked || GetTickCount() - checked > 3000) {
        checked = GetTickCount() | 1;
        char path[MAX_PATH], line[256];
        DWORD len = GetEnvironmentVariableA("APPDATA", path, sizeof(path) - 64);
        if (len && len < sizeof(path) - 64) {
            strcat(path, "\\Pioneer\\rekordbox6\\rekordbox3.settings");
            FILE *f = fopen(path, "r");
            int count = 0;
            while (f && count < 64 && fgets(line, sizeof(line), f)) {
                char *at = strstr(line, "name=\"PadFxColor"), *end, *val;
                if (!at || !(end = strchr(at + 16, '"')) || !(val = strstr(end, "val=\""))) continue;
                snprintf(list[count].name, sizeof(list[0].name), "%.*s", (int)(end - at - 16), at + 16);
                list[count++].colour = atoi(val + 5);
            }
            if (f) fclose(f);
            if (count) n = count;
        }
    }
    for (int k = 0; k < n; k++) {
        char plain[24];
        snprintf(plain, sizeof(plain), "%s", list[k].name);
        char *tag = strstr(plain, "(RFX)");
        if (tag) *tag = 0;
        if (!strcmp(plain, name) && list[k].colour > 0 && list[k].colour < 63) return RZX_PALETTE[list[k].colour];
    }
    return otherwise;
}

/* one of the eight cells of a menu row */
static void cdj_cell(int k, uint32_t c, int solid, int press, const char *head, const char *main_text, const char *sub) {
    int x = 4 + k * 796 / 8 + 1, y = 244, w = 96, filled = g_opt[OPT_FILLED];
    uint32_t fill = solid ? c : 0x101113;
    if (press) {          /* plain: its own colour; filled: the colour brighter */
        fill = c;
        if (filled) {
            fill = 0;
            for (int b = 0; b < 24; b += 8) fill |= (((c >> b & 255) * 45 + 255 * 55) / 100) << b;
        }
    }
    int dark = solid || press;
    uint32_t fg = dark ? 0x000000 : UI_WHITE;
    rzx_rect(x, y, w, 50, fill);
    ui_box(x, y, w, 50, press && filled ? UI_WHITE : c);
    ui_box(x + 1, y + 1, w - 2, 48, press && filled ? UI_WHITE : c);
    if (head) ui_text(x + 7, y + 18, 15, W_BOLD, dark ? 0x000000 : c, AT_LEFT, 20, head);
    if (sub && sub[0]) {
        ui_text(x + w / 2, y + 22, 13, W_SEMI, fg, AT_CENTER, w - 6, main_text);
        ui_text(x + w / 2, y + 41, 12, W_REG, dark ? 0x000000 : ST_GREY, AT_CENTER, w - 6, sub);
    } else
        ui_text(x + w / 2, y + (head ? 42 : 31), head ? 13 : 14, W_SEMI, fg, AT_CENTER, w - 8, main_text);
}

/* the pads of the deck's mode */
static void cdj_pad_row(int i) {
    const RzxDeck *d = &g_decks[i];
    static const char *JUMPS[8] = {"\xc2\xab 1", "1 \xc2\xbb", "\xc2\xab 2", "2 \xc2\xbb", "\xc2\xab 3", "3 \xc2\xbb", "\xc2\xab 4", "4 \xc2\xbb"};
    static const uint32_t MODE_RGB[8] = {0, 0xF2C01C, 0x2F8AE6, 0xD84FD0, 0xFF6A1A, 0x2FD06A, 0x21C4C4, 0x8C5CFF};
    int mode = g_pads[i] & 7, filled = g_opt[OPT_FILLED];
    char s[32], t[32], head[2] = {0};
    rzx_read_padfx();
    rzx_read_sampler();
    for (int k = 0; k < 8; k++) {
        int press = !g_opt[OPT_LIGHT_OFF] &&
                    ((g_pad_held[i] >> k & 1) || (g_pad_at[i][k] && GetTickCount() - (DWORD)g_pad_at[i][k] < 150));
        if (mode == 0) {
            int set = d->loaded && d->hot[k] >= 0;
            uint32_t c = set ? rzx_hot_rgb(d, k, UI_HOT[k]) : 0x3A3D42;
            head[0] = (char)('A' + k);
            t[0] = 0;
            if (set) snprintf(t, sizeof(t), "%02d:%02d", (int)d->hot[k] / 60000, (int)d->hot[k] / 1000 % 60);
            cdj_cell(k, c, filled && set, press, head, set && d->note[k][0] ? d->note[k] : t, NULL);
            continue;
        }
        const struct RzxPad *fx = mode == 1 || mode == 5 ? &g_padfx[i][mode == 5][k] : NULL;
        const char *smp = mode == 3 || mode == 7 ? g_sampler[g_sampler_bank * 16 + (i & 1) * 8 + k] : NULL;
        const char *main_text = s, *sub = NULL;
        uint32_t c = MODE_RGB[mode];
        if (mode == 4) snprintf(s, sizeof(s), "%s", JUMPS[k]);
        else if (mode == 2 || mode == 6) snprintf(s, sizeof(s), "SLICE %d", k + 1);
        else if (mode == 3 || mode == 7) {
            snprintf(s, sizeof(s), "SAMPLE %d", (i & 1) * 8 + k + 1);
            if (smp && smp[0]) main_text = smp;
        } else {
            snprintf(s, sizeof(s), "PAD %d", k + 1);
            if (fx && fx->name[0]) {
                main_text = fx->name;
                sub = fx->value;
                c = cdj_fx_rgb(fx->name, c);
            }
        }
        cdj_cell(k, c, filled, press, NULL, main_text, sub);
    }
}

static void cdj_memory_row(int i) {
    const RzxDeck *d = &g_decks[i];
    char s[32];
    for (int k = 0; k < 8; k++) {
        if (k >= d->mem_n) { cdj_cell(k, 0x3A3D42, 0, 0, NULL, "", NULL); continue; }
        snprintf(s, sizeof(s), "%02d:%02d", (int)d->mem[k] / 60000, (int)d->mem[k] / 1000 % 60);
        cdj_cell(k, ST_RED, 0, 0, NULL, d->mem_note[k][0] ? d->mem_note[k] : "MEMORY", s);
    }
}

static const float CDJ_LOOPS[8] = {1.f / 16, 1.f / 8, 1.f / 4, 1.f / 2, 1, 2, 4, 8};
static void cdj_loop_row(int i) {
    const RzxDeck *d = &g_decks[i];
    static const char *L[8] = {"1/16", "1/8", "1/4", "1/2", "1", "2", "4", "8"};
    float now = d->loaded && d->loop ? ui_loop_beats(d) : 0;
    for (int k = 0; k < 8; k++)
        cdj_cell(k, 0x2FBF4A, now > CDJ_LOOPS[k] * 0.9f && now < CDJ_LOOPS[k] * 1.1f, 0, NULL, L[k], "BEAT");
}

static void cdj_key_row(void) {
    static const char *L[8] = {"\xe2\x88\x92" "3", "\xe2\x88\x92" "2", "\xe2\x88\x92" "1", "RESET", "+1", "+2", "+3", "KEY SYNC"};
    for (int k = 0; k < 8; k++) cdj_cell(k, 0x0A82E0, 0, 0, NULL, L[k], NULL);
}

/* The stems, in place of the menu row: x and width of the n-th of them. */
static int cdj_stem_first(void) { return g_stems3 ? 1 : 0; }      /* no separate BASS */
static int cdj_stem_at(int k, int *w) {
    int n = 4 - cdj_stem_first();
    *w = (796 - 4 - 8 * (n - 1)) / n;
    return 4 + (k - cdj_stem_first()) * (*w + 8);
}
static void cdj_stem_row(int deck) {
    static const char *STEM[4] = {"BASS", "VOCAL", "INST", "DRUMS"};
    static const uint32_t COL[4] = {0xD81B8C, 0x18D018, 0xE01C10, 0x4050FF};
    char s[16];
    for (int k = cdj_stem_first(); k < 4; k++) {
        int w, x = cdj_stem_at(k, &w), v = k ? g_stem_level[deck][k] : g_bass_off[deck] ? 0 : 8192, off = v < 200;
        rzx_rect(x, 244, 50, 50, off ? 0x141517 : COL[k]);
        ui_box(x, 244, 50, 50, COL[k]);
        ui_text(x + 25, 274, 12, W_SEMI, UI_WHITE, AT_CENTER, 46, "MUTE");
        ui_text(x + 58, 256, 13, W_SEMI, off ? ST_GREY : COL[k], AT_LEFT, w - 100, STEM[k]);
        snprintf(s, sizeof(s), "%d%%", off ? 0 : v * 100 / 8192);
        ui_text(x + w, 256, 14, W_SEMI, off ? ST_GREY : UI_WHITE, AT_RIGHT, 44, s);
        int bars = (w - 58) / 7;
        for (int b = 0; b < bars; b++) {
            int h = 7 + 24 * b / bars;
            rzx_rect(x + 58 + b * 7, 294 - h, 4, h, !off && b * 8192 < v * bars ? COL[k] : 0x44474D);
        }
    }
}

/* a memory cue where a hot cue's square already stands (within 3 s wide view) */
static int cdj_on_hot(const RzxDeck *d, double ms, double length) {
    for (int k = 0; k < 8; k++)
        if (d->hot[k] >= 0 && fabs(d->hot[k] - ms) / 1000.0 / length * 632 < 12) return 1;
    return 0;
}

/* One row of the BARS phase meter: the coming beats, with now at x = 278. */
static void cdj_ticks(int deck, int y, uint32_t c, int down) {
    const RzxDeck *d = &g_decks[deck];
    rzx_rect(262, y, 254, 2, c);
    if (!d->loaded || d->grid_n < 2) return;
    double now = d->pos * 1000;
    int lo = 0, hi = d->grid_n - 1;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (rzx_be32(d->grid + 8 * (size_t)m + 4) < now) lo = m + 1;
        else hi = m;
    }
    if (lo < 1) lo = 1;
    double beat = rzx_be32(d->grid + 8 * (size_t)lo + 4) - (double)rzx_be32(d->grid + 8 * (size_t)lo - 4);
    for (int b = lo - 1; beat > 0 && b < d->grid_n; b++) {
        int x = 278 + (int)((rzx_be32(d->grid + 8 * (size_t)b + 4) - now) / beat * 15);
        if (x >= 516) break;
        if (x >= 262) rzx_rect(x, down ? y + 2 : y - 8, 2, 8, d->grid[8 * (size_t)b + 1] == 1 ? UI_RED : c);
    }
}

static void cdj_phase(int i) {
    int master = -1;
    for (int k = 0; k < 4; k++)
        if (k != i && g_decks[k].master && g_decks[k].loaded) master = k;
    if (g_opt[OPT_PHASE] == 1) {                      /* BARS */
        char s[24];
        if (master >= 0) {
            cdj_ticks(master, 99, ST_ORANGE, 0);
            if (ui_count(&g_decks[master], s, sizeof(s))) ui_text(521, 101, 12, W_SEMI, ST_ORANGE, AT_LEFT, 72, s);
        }
        cdj_ticks(i, 102, 0x0A82E0, 1);
        if (ui_count(&g_decks[i], s, sizeof(s))) ui_text(521, 114, 12, W_SEMI, 0x0A82E0, AT_LEFT, 72, s);
        rzx_rect(278, 90, 2, 24, UI_WHITE);
    } else {                                          /* BLOCKS */
        for (int row = 0; row < 2; row++) {
            int deck = row ? master : i;
            if (deck < 0) break;
            double at = ui_bar_phase(&g_decks[deck]);
            for (int b = 0; b < 4; b++)
                rzx_rect(341 + b * 30, 93 + row * 11, 27, 8,
                         at >= 0 && (int)at == b ? (b ? (row ? ST_ORANGE : UI_WHITE) : UI_RED) : ST_EDGE);
        }
    }
}

/* the player box, time, tempo, BPM and the overview, from y = 298 down */
static void cdj_player(int i) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    double length = d->wave_n / 150.0;
    rzx_rect(0, 298, 800, 1, 0x2A2B2E);
    uint32_t dc = UI_DECK[i];
    ui_box(8, 304, 58, 56, dc);
    ui_box(9, 305, 56, 54, dc);
    ui_text(37, 319, 10, W_SEMI, dc, AT_CENTER, 54, "PLAYER");
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_text(37, 353, 32, W_REG, dc, AT_CENTER, 54, s);
    int cue = d->auto_cue ^ g_flip_cue[i];
    ui_button(80, 308, 74, 20, "A.CUE", 11, cue ? UI_WHITE : ST_GREY, cue ? UI_WHITE : ST_EDGE, 0x000000);
    ui_button(80, 334, 74, 20, "SYNC", 11, d->sync ? 0x000000 : ST_GREY, ST_EDGE, d->sync ? UI_WHITE : 0x000000);
    ui_text(170, 314, 10, W_SEMI, UI_WHITE, AT_LEFT, 60, ui_remain(d) ? "REMAIN" : "TIME");
    ui_time(d, 168, 355, 48, 25);
    ui_button(372, 330, 70, 20, "SLIP", 10, d->slip ? 0x000000 : ST_GREY, ST_EDGE, d->slip ? ST_ORANGE : ST_FILL);
    if (g_vinyl[i] == 1) ui_text(407, 363, 10, W_SEMI, UI_WHITE, AT_CENTER, 70, "VINYL");
    ui_text(462, 314, 10, W_SEMI, UI_WHITE, AT_LEFT, 60, "TEMPO");
    if (d->tempo_range) snprintf(s, sizeof(s), d->tempo_range >= 100 ? "WIDE" : "\xc2\xb1%d", d->tempo_range);
    else snprintf(s, sizeof(s), "--");
    ui_button(548, 304, 52, 16, s, 12, 0x000000, ST_ORANGE, ST_ORANGE);
    ui_tempo_text(d, s, sizeof(s));
    ui_text(628, 355, 30, W_LIGHT, UI_WHITE, AT_RIGHT, 160, s);
    ui_box(656, 304, 138, 56, d->master ? ST_ORANGE : UI_WHITE);
    ui_text(664, 317, 9, W_SEMI, UI_WHITE, AT_LEFT, 40, "BPM");
    if (d->master) ui_button(742, 304, 52, 14, "MASTER", 9, 0x000000, ST_ORANGE, ST_ORANGE);
    snprintf(s, sizeof(s), "%.1f", d->loaded ? d->bpm : 0.0);
    ui_text(786, 354, 38, W_LIGHT, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, 126, s);

    uint32_t q = d->quantize ? ST_RED : ST_GREY, mt = (d->master_tempo ^ g_flip_mt[i]) ? ST_RED : ST_GREY;
    ui_button(8, 372, 66, 30, "QUANTIZE", 10, q, q, 0x000000);
    ui_box(8, 408, 66, 34, d->loop ? ST_ORANGE : UI_WHITE);
    ui_text(41, 420, 9, W_SEMI, d->loop ? ST_ORANGE : UI_WHITE, AT_CENTER, 60, "LOOP");
    ui_beats(ui_loop_beats(d), s, sizeof(s));
    ui_text(41, 437, 16, W_SEMI, d->loop ? ST_ORANGE : UI_WHITE, AT_CENTER, 60, s);
    ui_button(726, 380, 68, 24, "MT", 13, mt, mt, 0x000000);
    ui_text(760, 422, 10, W_SEMI, ST_GREY, AT_CENTER, 60, "KEY");
    ui_text(760, 446, 22, W_SEMI, UI_WHITE, AT_CENTER, 70, ui_key(d));

    ui_overview_phrases(d, 84, 386, 632, 61);
    if (d->loaded && length > 0) {
        for (int k = 0; k < 8; k++) {
            if (d->hot[k] < 0) continue;
            int x = 84 + (int)(d->hot[k] / 1000.0 / length * 632);
            char letter[2] = {(char)('A' + k), 0};
            rzx_rect(x - 7, 372, 14, 14, rzx_hot_rgb(d, k, UI_HOT[k]));
            ui_text(x, 383, 11, W_BOLD, 0x000000, AT_CENTER, 14, letter);
        }
        for (int m = 0; m < d->mem_n; m++) {
            int x = 84 + (int)(d->mem[m] / 1000.0 / length * 632);
            if (!cdj_on_hot(d, d->mem[m], length))
                for (int r = 0; r < 9; r++) rzx_rect(x - 5 + r * 2 / 3, 374 + r, 11 - r * 4 / 3, 1, ST_RED);
            if (d->mem_note[m][0]) {          /* left of the mark where MT would be in the way */
                int left = x + 9 + ui_width(10, W_SEMI, d->mem_note[m]) > 716;
                ui_text(left ? x - 9 : x + 9, 383, 10, W_SEMI, UI_WHITE, left ? AT_RIGHT : AT_LEFT, 90, d->mem_note[m]);
            }
        }
        for (int m = 60; m < length; m += 60) {   /* minutes left */
            int x = 84 + (int)((length - m) / length * 632);
            rzx_rect(x, 452, 2, 10, UI_WHITE);
            snprintf(s, sizeof(s), "-%d:00", m / 60);
            ui_text(x + 5, 461, 9, W_REG, ST_GREY, AT_LEFT, 40, s);
        }
    }
    ui_box(84, 466, 632, 12, ST_EDGE);
    ui_text(400, 476, 8, W_SEMI, ST_EDGE, AT_CENTER, 200, "NEEDLE SEARCH");
}

static void cdj_side(int i, int side) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    double length = d->wave_n / 150.0;
    int stems = ui_stems_deck(side), n = rzx_top_count(), bw = rzx_top_w(), bx = rzx_top_x();

    /* top bar */
    rzx_rect(0, 0, 800, 58, 0x1A1A1C);
    if (d->loaded && d->art[0]) ui_art(i, d->art, 8, 8, 42, 42);
    else ui_box(8, 8, 42, 42, ST_EDGE);
    if (d->loaded) {
        int len = (int)length, room = bx - 68;
        ui_text(60, g_opt[OPT_TITLE] ? 22 : 26, g_opt[OPT_TITLE] ? 17 : 20, W_SEMI, UI_WHITE, AT_LEFT, room, d->title);
        if (g_opt[OPT_TITLE]) ui_text(60, 37, 12, W_REG, ST_GREY, AT_LEFT, room, d->artist);
        snprintf(s, sizeof(s), "%02d:%02d", len / 60, len % 60);
        ui_text(60, 52, 15, W_REG, UI_WHITE, AT_LEFT, 60, s);
        snprintf(s, sizeof(s), "%.1f", d->bpm);
        ui_text(128, 52, 15, W_REG, UI_WHITE, AT_LEFT, 60, s);
        ui_text(196, 52, 15, W_REG, UI_WHITE, AT_LEFT, 60, ui_key(d));
    } else
        ui_text(60, 36, 20, W_SEMI, ST_GREY, AT_LEFT, 200, "Not Loaded");
    int stems_at = -1;
    for (int k = 0; k < n; k++) {
        int x = bx + k * (bw + 4), item = g_opt[OPT_TOP + k], mode = g_pads[i] & 7, menu = g_menu[side];
        int on = item == 1 ? stems >= 0 : item == 2 ? menu == 3 : item == 3 ? menu == 4 : item == 12 ? menu == 2
               : TOP_MODE[item] >= 0 && menu == 1 && mode == TOP_MODE[item];
        uint32_t c = item == 1 && !g_stems_on ? ST_EDGE : UI_WHITE;
        int size = bw < 70 ? 11 : 13;
        if (item == 1) stems_at = x;
        rzx_rect(x, 0, bw, 57, on ? 0x0A82E0 : 0x2C2D30);
        if (TOP_NAME[item][1][0]) {
            ui_text(x + bw / 2, 24, size, W_SEMI, c, AT_CENTER, bw - 2, TOP_NAME[item][0]);
            ui_text(x + bw / 2, 42, size, W_SEMI, c, AT_CENTER, bw - 2, TOP_NAME[item][1]);
        } else
            ui_text(x + bw / 2, 33, size + 1, W_SEMI, c, AT_CENTER, bw - 2, TOP_NAME[item][0]);
        rzx_rect(x + bw / 2 - 17, 52, 34, 2, on ? UI_WHITE : ST_GREY);
    }
    int changed = g_bass_off[i];                  /* a dot: some stem is not as recorded */
    for (int k = 1; k < 4; k++) changed |= g_stem_level[i][k] < 8100;
    if (g_stems_on && changed) {
        int cx = stems_at >= 0 ? stems_at + 11 : 62, cy = stems_at >= 0 ? 11 : 306;
        for (int r = -4; r <= 4; r++) rzx_rect(cx - (4 - abs(r) / 2), cy + r, 2 * (4 - abs(r) / 2) + 1, 1, UI_WHITE);
    }

    /* effects */
    static const int X[4] = {4, 204, 404, 604};
    static const char *HEAD[4] = {"FX1", "FX2", "FX3", "RELEASE"};
    for (int k = 0; k < 4; k++) {
        int w = k < 3 ? 196 : 192;
        int on = k < 3 && g_fx[side].found && g_fx[side].slot[k].on;
        const char *name = k < 3 && g_fx[side].found && g_fx[side].slot[k].effect >= 0 ? UI_FX[g_fx[side].slot[k].effect]
                         : k == 3 && g_fx[side].release[0] ? g_fx[side].release : "--";
        rzx_rect(X[k], 62, w, 24, ST_FILL);
        ui_box(X[k], 62, w, 24, on ? ST_ORANGE : ST_EDGE);
        ui_text(X[k] + 8, 78, 10, W_SEMI, ST_GREY, AT_LEFT, 60, HEAD[k]);
        ui_text(X[k] + w / 2 + 16, 79, 13, W_SEMI, on ? ST_ORANGE : UI_WHITE, AT_CENTER, w - 66, name);
    }

    /* the scrolling waveform takes what the menu and the phase meter leave */
    int menu = g_menu[side], top = g_opt[OPT_PHASE] == 2 ? 92 : 118, bottom = menu || stems >= 0 ? 238 : 294;
    g_ui_head = 278;
    ui_scroll(d, 0, top, 800, bottom - top, 0);
    g_ui_head = 0;
    rzx_rect(278, top, 2, bottom - top, UI_RED);
    int bar = ui_bar(d);
    if (bar) { snprintf(s, sizeof(s), "%d", bar); ui_text(286, bottom - 8, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s); }
    if (g_opt[OPT_PHASE] != 2) {
        cdj_phase(i);
        if (g_opt[OPT_JUMP]) {
            ui_button(160, 92, 72, 20, "< 1 BEAT", 11, UI_WHITE, ST_EDGE, ST_FILL);
            ui_button(596, 92, 72, 20, "1 BEAT >", 11, UI_WHITE, ST_EDGE, ST_FILL);
        }
    }
    if (stems >= 0) {
        cdj_stem_row(stems);
        snprintf(s, sizeof(s), "STEMS - DECK %d", stems + 1);
        if (stems != i) ui_text(792, 236, 12, W_BOLD, UI_DECK[stems], AT_RIGHT, 160, s);
    } else if (menu == 1) cdj_pad_row(i);
    else if (menu == 2) cdj_memory_row(i);
    else if (menu == 3) cdj_loop_row(i);
    else if (menu == 4) cdj_key_row();

    cdj_player(i);
    ui_fx_list(side);
    ui_release_list(side);
}

/* One half of the two deck view. The lower half is the upper one mirrored, so
 * that the two scrolling waveforms meet in the middle of the screen. */
static void cdj_half(int i, int low) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    double length = d->wave_n / 150.0;
    int head = low ? 424 : 0, over = low ? 368 : 62, wave = low ? 242 : 118;
    uint32_t dc = UI_DECK[i];
    ui_box(8, head + 8, 40, 40, dc);
    ui_box(9, head + 9, 38, 38, dc);
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_text(28, head + 39, 28, W_REG, dc, AT_CENTER, 36, s);
    if (d->loaded && d->art[0]) ui_art(i, d->art, 56, head + 8, 40, 40);
    else ui_box(56, head + 8, 40, 40, ST_EDGE);
    ui_text(106, head + (g_opt[OPT_TITLE] ? 25 : 35), 19, W_SEMI, d->loaded ? UI_WHITE : ST_GREY, AT_LEFT, 250,
            d->loaded ? d->title : "Not Loaded");
    if (g_opt[OPT_TITLE] && d->loaded) ui_text(106, head + 45, 13, W_REG, ST_GREY, AT_LEFT, 250, d->artist);
    ui_text(372, head + 16, 10, W_SEMI, UI_WHITE, AT_LEFT, 60, ui_remain(d) ? "REMAIN" : "TIME");
    ui_time(d, 372, head + 47, 32, 18);
    ui_text(540, head + 16, 10, W_SEMI, UI_WHITE, AT_LEFT, 50, "TEMPO");
    ui_tempo_text(d, s, sizeof(s));
    ui_text(540, head + 44, 18, W_REG, UI_WHITE, AT_LEFT, 80, s);
    ui_text(624, head + 16, 10, W_SEMI, UI_WHITE, AT_LEFT, 40, "KEY");
    ui_text(624, head + 44, 18, W_SEMI, UI_WHITE, AT_LEFT, 44, ui_key(d));
    ui_box(672, head + 4, 122, 32, d->master ? ST_ORANGE : UI_WHITE);
    snprintf(s, sizeof(s), "%.1f", d->loaded ? d->bpm : 0.0);
    ui_text(788, head + 31, 28, W_LIGHT, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, 112, s);
    ui_button(672, head + 38, 60, 15, "SYNC", 10, d->sync ? 0x000000 : ST_GREY, ST_EDGE, d->sync ? UI_WHITE : ST_FILL);
    ui_button(734, head + 38, 60, 15, "MASTER", 10, d->master ? 0x000000 : ST_GREY, ST_EDGE, d->master ? ST_ORANGE : ST_FILL);

    int cue = d->auto_cue ^ g_flip_cue[i];
    uint32_t q = d->quantize ? ST_RED : ST_GREY, mt = (d->master_tempo ^ g_flip_mt[i]) ? ST_RED : ST_GREY;
    ui_button(8, over + 3, 68, 20, "A.CUE", 10, cue ? UI_WHITE : ST_GREY, cue ? UI_WHITE : ST_EDGE, 0x000000);
    ui_button(8, over + 27, 68, 20, "QUANTIZE", 10, q, q, 0x000000);
    ui_button(724, over + 3, 68, 20, "MT", 11, mt, mt, 0x000000);
    ui_beats(ui_loop_beats(d), s, sizeof(s));
    char loop[24];
    snprintf(loop, sizeof(loop), "LOOP %s", s);
    ui_button(724, over + 27, 68, 20, loop, 10, d->loop ? 0x000000 : UI_WHITE, ST_EDGE, d->loop ? ST_ORANGE : ST_FILL);
    ui_overview_phrases(d, 84, over + 4, 632, 48);
    for (int k = 0; d->loaded && length > 0 && k < 8; k++) {
        if (d->hot[k] < 0) continue;
        int x = 84 + (int)(d->hot[k] / 1000.0 / length * 632);
        char letter[2] = {(char)('A' + k), 0};
        rzx_rect(x - 6, over, 12, 12, rzx_hot_rgb(d, k, UI_HOT[k]));
        ui_text(x, over + 10, 10, W_BOLD, 0x000000, AT_CENTER, 12, letter);
    }
    for (int m = 0; d->loaded && length > 0 && m < d->mem_n; m++) {
        int x = 84 + (int)(d->mem[m] / 1000.0 / length * 632);
        if (!cdj_on_hot(d, d->mem[m], length))
            for (int r = 0; r < 8; r++) rzx_rect(x - 5 + r * 2 / 3, over + r, 11 - r * 4 / 3, 1, ST_RED);
    }
    g_ui_head = 278;
    ui_scroll(d, 0, wave, 800, 120, 0);
    g_ui_head = 0;
    rzx_rect(278, wave, 2, 120, UI_RED);
    int bar = ui_bar(d);
    if (bar) { snprintf(s, sizeof(s), "%d", bar); ui_text(286, low ? wave + 114 : wave + 16, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s); }
}

static void cdj_two(int i) {
    cdj_half(i ^ 2, 0);
    cdj_half(i, 1);
    rzx_rect(0, 239, 800, 2, ST_EDGE);
}

/* TRACK INFO for one deck; the player area goes under it. */
static void cdj_info(int i) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    if (d->loaded && d->art[0]) ui_art(i, d->art, 12, 24, 250, 250);
    else ui_box(12, 24, 250, 250, ST_EDGE);
    if (!d->loaded) { ui_text(280, 56, 26, W_SEMI, ST_GREY, AT_LEFT, 500, "Not Loaded"); return; }
    ui_text(280, 56, 26, W_SEMI, UI_WHITE, AT_LEFT, 508, d->title);
    ui_text(280, 86, 17, W_REG, ST_GREY, AT_LEFT, 508, d->artist);
    rzx_rect(280, 102, 508, 1, ST_EDGE);
    int len = (int)(d->wave_n / 150);
    static const char *LEFT[5] = {"TIME", "BPM", "KEY", "TEMPO RANGE", "BAR"};
    for (int k = 0; k < 5; k++) {
        if (k == 0) snprintf(s, sizeof(s), "%02d:%02d", len / 60, len % 60);
        if (k == 1) snprintf(s, sizeof(s), "%.2f", d->bpm / (1 + ui_tempo(d) / 100));
        if (k == 2) snprintf(s, sizeof(s), "%s", ui_key(d));
        if (k == 3) {
            if (!d->tempo_range) snprintf(s, sizeof(s), "--");
            else snprintf(s, sizeof(s), d->tempo_range >= 100 ? "WIDE" : "\xc2\xb1%d %%", d->tempo_range);
        }
        if (k == 4) snprintf(s, sizeof(s), "%d", ui_bar(d));
        ui_text(280, 134 + k * 34, 11, W_SEMI, ST_GREY, AT_LEFT, 110, LEFT[k]);
        ui_text(396, 135 + k * 34, 19, W_REG, UI_WHITE, AT_LEFT, 110, s);
    }
    static const char *RIGHT[4] = {"GENRE", "ALBUM", "RATING", "COMMENT"};
    const char *more[4] = {d->genre, d->album, ui_stars(d->rating), d->comment};
    for (int k = 0; k < 4; k++) {
        ui_text(530, 134 + k * 34, 11, W_SEMI, ST_GREY, AT_LEFT, 80, RIGHT[k]);
        ui_text(620, 135 + k * 34, 17, W_REG, UI_WHITE, AT_LEFT, 170, more[k]);
    }
}

/* ---- middle screen ---- */
typedef struct { int n, vert, cfxw, infoh, colw, W, H; } CdjMid;
static const int MID_FOUR[4] = {2, 0, 1, 3};        /* decks 3 1 2 4, as on the mixer */

static CdjMid cdj_mid_layout(void) {
    CdjMid m;
    m.n = (g_view & 1) ? 4 : 2;
    m.vert = g_view >> 1 & 1;
    m.cfxw = rzx_cfx_panel_on() && g_cfx_is_multi ? 124 : 0;
    m.infoh = !g_opt[OPT_INFO] || m.vert ? 0 : m.n == 4 ? 128 : 76;    /* no room upright */
    m.colw = (RZX_CDJ_THEME ? !g_opt[OPT_COLUMN_OFF] : g_opt[OPT_RZX_COLUMN]) ? 112 : 46;
    m.W = 800 - m.cfxw;
    m.H = 480 - m.infoh;
    return m;
}

/* the thin SYNC | MASTER bar; it lights up */
static void cdj_sync_bar(const RzxDeck *d, int x, int y, int w) {
    ui_button(x, y, w / 2 - 1, 36, "SYNC", 15, d->sync ? 0x000000 : ST_GREY, ST_EDGE, d->sync ? UI_WHITE : ST_FILL);
    ui_button(x + w / 2 + 1, y, w - w / 2 - 1, 36, "MASTER", 15, d->master ? 0x000000 : ST_GREY, ST_EDGE,
              d->master ? ST_ORANGE : ST_FILL);
}

static void cdj_info_panel(int i, int x, int y, int w, int h) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    int art = h - 10, left = x + 14 + art, room = w - art - 130;
    rzx_rect(x + 1, y + 1, w - 2, h - 2, 0x141517);
    rzx_rect(x + 1, y + 1, 4, h - 2, UI_DECK[i]);
    ui_overview(d, left, y + 40, x + w - 4 - left, h - 43);   /* under the text */
    rzx_rect(x + 8, y + 5, art, art, ST_FILL);          /* stands in for missing artwork */
    ui_box(x + 8, y + 5, art, art, ST_EDGE);
    ui_text(x + 8 + art / 2, y + 5 + art / 2 + art / 6, art / 2, W_REG, ST_GREY, AT_CENTER, art, "\xe2\x99\xaa");
    if (d->loaded && d->art[0]) ui_art(i, d->art, x + 8, y + 5, art, art);
    ui_text(left, y + 18, 14, W_SEMI, d->loaded ? UI_WHITE : ST_GREY, AT_LEFT, room, d->loaded ? d->title : "Not Loaded");
    if (g_opt[OPT_TITLE]) ui_text(left, y + 33, 11, W_REG, ST_GREY, AT_LEFT, room, d->loaded ? d->artist : "");
    ui_time(d, x + w - 100, y + 20, 18, 12);
    snprintf(s, sizeof(s), "%.1f  %s", d->loaded ? d->bpm : 0.0, ui_key(d));
    ui_text(x + w - 8, y + 35, 12, W_SEMI, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, 100, s);
}

static void cdj_cfx_panel(int x, int H) {
    static const char *STRIP[6] = {"SAMPLER", "CH3", "CH1", "CH2", "CH4", "MASTER"};
    rzx_rect(x, 0, 800 - x, H, 0x101113);
    rzx_rect(x, 0, 1, H, ST_EDGE);
    ui_text(x + 8, 19, 12, W_BOLD, UI_WHITE, AT_LEFT, 90, "COLOR FX");
    int h = (H - 30) / 6;
    for (int k = 0; k < 6; k++) {
        int y = 30 + k * h, cur = g_cfxm.cur[RZX_CFX_AT[k]];
        rzx_rect(x + 6, y, 112, h - 4, ST_FILL);
        ui_box(x + 6, y, 112, h - 4, ST_EDGE);
        ui_text(x + 62, y + 15, 10, W_SEMI, ST_GREY, AT_CENTER, 108, STRIP[k]);
        ui_text(x + 62, y + h - 12, 14, W_SEMI, UI_WHITE, AT_CENTER, 108,
                g_cfxm.nitem && cur >= 0 ? g_cfxm.item[cur] : "--");
    }
}

/* number, BPM, key, tempo, phase and bars beside or above a waveform */
static void cdj_column(int i, int x, int y, int w, int h) {
    const RzxDeck *d = &g_decks[i];
    char s[32];
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_box(x + 2, y + 2, 26, 26, UI_DECK[i]);
    ui_text(x + 15, y + 22, 18, W_SEMI, UI_DECK[i], AT_CENTER, 24, s);
    snprintf(s, sizeof(s), "%.1f", d->loaded ? d->bpm : 0.0);
    ui_text(x + w - 5, y + 24, 21, W_LIGHT, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, w - 34, s);
    ui_text(x + 5, y + 45, 13, W_SEMI, UI_WHITE, AT_LEFT, 36, ui_key(d));
    ui_tempo_text(d, s, sizeof(s));
    ui_text(x + w - 5, y + 45, 12, W_REG, ST_GREY, AT_RIGHT, w - 44, s);
}

/* the middle screen's phase meter: the four beats in one line over a waveform */
static void cdj_mid_phase(int i, int cx, int y, int bw, int under) {
    char s[32];
    if (ui_count(&g_decks[i], s, sizeof(s)))
        ui_text(under ? cx : cx + 2 * bw + 6, under ? y + 22 : y + 10, 12, W_SEMI, UI_WHITE,
                under ? AT_CENTER : AT_LEFT, 110, s);
    if (g_opt[OPT_PHASE] == 2) return;
    double at = ui_bar_phase(&g_decks[i]);
    for (int b = 0; b < 4; b++)
        rzx_rect(cx - 2 * bw + b * bw, y, bw - 2, 9, at >= 0 && (int)at == b ? (b ? UI_WHITE : UI_RED) : ST_EDGE);
}

static void ui_sync_tall(const RzxDeck *d, int x, int y, int w, int bh);
static int ui_sync_h(int h);

static void cdj_column_four(int i, int y, int rzx) {
    const RzxDeck *d = &g_decks[i];
    char s[32];
    uint32_t c = d->master ? ST_ORANGE : UI_WHITE;
    if (rzx) ui_dbox(i, 2, y + 2, 30, 26, NULL);
    else {
        snprintf(s, sizeof(s), "%d", i + 1);
        ui_box(2, y + 2, 26, 26, UI_DECK[i]);
        ui_text(15, y + 22, 18, W_SEMI, UI_DECK[i], AT_CENTER, 24, s);
    }
    snprintf(s, sizeof(s), rzx ? "%.2f" : "%.1f", d->loaded ? d->bpm : 0.0);
    ui_text(108, y + 24, 20, W_LIGHT, c, AT_RIGHT, 74, s);
    ui_tempo_text(d, s, sizeof(s));
    ui_text(118, y + 23, 12, W_REG, ST_GREY, AT_LEFT, 90, s);
}

static int ui_sync_y(int n, int colw, int h);

static void cdj_middle(void) {
    CdjMid m = cdj_mid_layout();
    char s[8];
    rzx_rect(0, 0, 800, 480, 0x000000);
    g_ui_nonames = g_opt[OPT_NAMES_OFF];
    for (int k = 0; k < m.n; k++) {
        int i = m.n == 4 ? MID_FOUR[k] : (int)g_side_deck[k];
        const RzxDeck *d = &g_decks[i];
        int bar = ui_bar(d);
        snprintf(s, sizeof(s), "%d", bar);
        if (!m.vert) {
            int h = m.H / m.n, y = k * h;
            int bh = ui_sync_h(h), ph = m.colw > 46, sy = y + ui_sync_y(m.n, m.colw, h);
            ui_scroll(d, 0, y + (ph ? 13 : 3), m.W, h - (ph ? 16 : 6), 0);
            if (ph && m.n == 4) cdj_column_four(i, y, 0);
            else if (ph) cdj_column(i, 0, y, m.colw, sy - y);
            else {
                char num[4];
                snprintf(num, sizeof(num), "%d", i + 1);
                ui_box(2, y + 2, 42, 44, UI_DECK[i]);
                ui_text(23, y + 33, 24, W_REG, UI_WHITE, AT_CENTER, 40, num);
            }
            ui_sync_tall(d, m.n == 4 ? 6 : 2, sy, m.colw - 4, bh);
            if (ph) cdj_mid_phase(i, m.W / 2, y + 2, 44, 0);
            if (bar) ui_text(m.W / 2 + 6, y + h - 8, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(0, y + h - 1, m.W, 1, ST_EDGE);
        } else {
            int w = m.W / m.n, x = k * w, head = m.colw > 46 ? 62 : 30;
            int ww = w - 12 > 220 ? 220 : w - 12, wx = x + (w - ww) / 2;
            if (m.colw > 46) {
                int cw = ww > 150 ? 150 : ww, cx = x + (w - cw) / 2;
                if (!k && cx < 60) { cw -= 60 - cx; cx = 60; }          /* the gear is there */
                cdj_column(i, cx, 0, cw, 60);
            }
            else {
                char num[4];
                snprintf(num, sizeof(num), "%d", i + 1);
                ui_box(x + 2, 2, w - 4, 24, UI_DECK[i]);
                ui_text(x + w / 2, 20, 16, W_SEMI, UI_WHITE, AT_CENTER, w - 8, num);
            }
            int ph = m.colw > 46 ? 27 : 0;
            if (ph) cdj_mid_phase(i, wx + ww / 2, head + 1, ww / 4 > 44 ? 44 : ww / 4, 1);
            ui_scroll(d, wx, head + ph, ww, m.H - head - 48 - ph, 1);
            cdj_sync_bar(d, wx, m.H - 44, ww);
            if (bar) ui_text(wx + 8, head + (m.H - head - 20) / 2 - 4, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(x + w - 1, 0, 1, m.H, ST_EDGE);
        }
        if (m.infoh) {
            int rows = m.n / 2, h = m.infoh / rows;
            int at = m.n == 4 ? i : k;      /* four: 1 2 over 3 4, as the decks sit */
            cdj_info_panel(i, at % 2 * 400, m.H + at / 2 * h, 400, h);
        }
    }
    g_ui_nonames = 0;
    if (m.cfxw) cdj_cfx_panel(m.W, m.H);
}

/* ---- the RZX theme's middle screen with any of the extras switched on ---- */
static void rzx_info_panel(int i, int x, int y, int w, int h) {
    const RzxDeck *d = &g_decks[i];
    char s[64];
    int art = h - 10, left = x + 12 + art, room = w - art - 128;
    ui_box(x + 1, y + 1, w - 2, h - 2, ST_EDGE);
    ui_overview(d, left, y + 40, x + w - 4 - left, h - 43);   /* under the text */
    ui_dbox(i, x + 6, y + 5, art, art, d->loaded ? d->art : NULL);
    ui_text(left, y + 19, 15, W_REG, d->loaded ? UI_WHITE : ST_GREY, AT_LEFT, room, d->loaded ? d->title : "Not Loaded");
    if (!g_opt[OPT_RZX_TITLE] && d->loaded) ui_text(left, y + 34, 12, W_REG, ST_GREY, AT_LEFT, room, d->artist);
    ui_time(d, x + w - 100, y + 21, 20, 13);
    snprintf(s, sizeof(s), "%.2f  %s", d->loaded ? d->bpm : 0.0, ui_key(d));
    ui_text(x + w - 8, y + 36, 12, W_REG, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, 100, s);
}

static void rzx_cfx_panel_draw(int x, int H) {
    static const char *STRIP[6] = {"SAMPLER", "CH3", "CH1", "CH2", "CH4", "MASTER"};
    rzx_rect(x, 0, 800 - x, H, 0x000000);
    rzx_rect(x, 0, 2, H, ST_EDGE);
    ui_text(x + 8, 19, 11, W_SEMI, ST_GREY, AT_LEFT, 90, "COLOR FX");
    int h = (H - 30) / 6;
    for (int k = 0; k < 6; k++) {
        int y = 30 + k * h, cur = g_cfxm.cur[RZX_CFX_AT[k]];
        ui_button(x + 6, y, 112, h - 4, "", 12, UI_WHITE, ST_EDGE, ST_FILL);
        ui_text(x + 62, y + 15, 10, W_SEMI, ST_GREY, AT_CENTER, 108, STRIP[k]);
        ui_text(x + 62, y + h - 12, 15, W_SEMI, UI_WHITE, AT_CENTER, 108,
                g_cfxm.nitem && cur >= 0 ? g_cfxm.item[cur] : "--");
    }
}

/* the deck column: the RZX's DECK box over BPM, key, tempo, phase and bars */
static void rzx_column(int i, int x, int y, int w, int h) {
    const RzxDeck *d = &g_decks[i];
    char s[32];
    snprintf(s, sizeof(s), "%d", i + 1);
    ui_dbox(i, x + 2, y + 2, 30, 34, NULL);
    snprintf(s, sizeof(s), "%.2f", d->loaded ? d->bpm : 0.0);
    ui_text(x + w - 4, y + 27, 19, W_LIGHT, d->master ? ST_ORANGE : UI_WHITE, AT_RIGHT, w - 36, s);
    ui_text(x + 4, y + 51, 13, W_REG, UI_WHITE, AT_LEFT, 36, ui_key(d));
    ui_tempo_text(d, s, sizeof(s));
    ui_text(x + w - 4, y + 51, 12, W_REG, ST_GREY, AT_RIGHT, w - 42, s);
}

static void ui_sync_stack(const RzxDeck *d, int x, int y, int w);

static void rzx_middle_more(void) {
    CdjMid m = cdj_mid_layout();
    char s[8];
    rzx_rect(0, 0, 800, 480, 0x000000);
    g_ui_nonames = g_opt[OPT_NAMES_OFF];
    for (int k = 0; k < m.n; k++) {
        int i = m.n == 4 ? MID_FOUR[k] : (int)g_side_deck[k];
        const RzxDeck *d = &g_decks[i];
        int bar = ui_bar(d), column = m.colw > 46;
        snprintf(s, sizeof(s), "%d", bar);
        if (!m.vert) {
            int h = m.H / m.n, y = k * h;
            int bh = ui_sync_h(h);
            ui_scroll(d, 0, y + (column ? 13 : 4), m.W, h - (column ? 17 : 8), 0);
            if (column) {
                if (m.n == 4) cdj_column_four(i, y, 1);
                else rzx_column(i, 0, y, m.colw, 56);
                ui_sync_tall(d, m.n == 4 ? 6 : 2, y + ui_sync_y(m.n, m.colw, h), m.colw - 4, bh);
            } else {
                ui_dbox(i, 2, y + 2, 44, 44, NULL);
                ui_sync_tall(d, m.n == 4 ? 6 : 2, y + ui_sync_y(m.n, m.colw, h), 44, bh);
            }
            if (column) cdj_mid_phase(i, m.W / 2, y + 2, 44, 0);
            if (bar) ui_text(m.W / 2 + 6, y + h - 6, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(0, y + h - 1, m.W, 1, ST_EDGE);
        } else {
            int w = m.W / m.n, x = k * w, head = column ? 70 : 44;
            int ww = w - 12 > 220 && m.infoh ? 220 : w - 12, wx = x + (w - ww) / 2;
            if (column) {
                int cw = w - 8 > 150 ? 150 : w - 8, cx = x + (w - cw) / 2;
                if (!k && cx < 60) { cw -= 60 - cx; cx = 60; }          /* the gear is there */
                rzx_column(i, cx, 0, cw, 66);
            } else
                ui_dbox(i, x + w / 2 - 22, 2, 44, 38, NULL);
            int ph = column ? 27 : 0;
            if (ph) cdj_mid_phase(i, wx + ww / 2, head + 1, ww / 4 > 44 ? 44 : ww / 4, 1);
            ui_scroll(d, wx, head + ph, ww, m.H - head - 48 - ph, 1);
            cdj_sync_bar(d, wx, m.H - 44, ww);
            if (bar) ui_text(wx + 8, head + (m.H - head - 20) / 2 - 4, 12, W_SEMI, UI_WHITE, AT_LEFT, 60, s);
            rzx_rect(x + w - 1, 0, 1, m.H, ST_EDGE);
        }
        if (m.infoh) rzx_info_panel(i, (m.n == 4 ? i : k) % 2 * 400, m.H + (m.n == 4 ? i : k) / 2 * (m.infoh / (m.n / 2)), 400, m.infoh / (m.n / 2));
    }
    g_ui_nonames = 0;
    if (m.cfxw) rzx_cfx_panel_draw(m.W, m.H);
}

/* ---- the settings pages, on the middle screen ---- */
#define SET_DECKS (-1)               /* these two are the middle screen's layout */
#define SET_DIRECTION (-2)
#define SET_RZX_PHASE (-3)          /* the RZX theme has the blocks or nothing */
#define SET_ALWAYS (-4)
/* stored as 1 = on, but ON is always the left button */
static int ui_set_flipped(int opt) {
    return opt == OPT_INFO || opt == OPT_JUMP || opt == OPT_LOG || opt == OPT_RZX_CFX || opt == OPT_RZX_COLUMN;
}
typedef struct { int opt; const char *label; const char *choice[4]; } SetRow;
static const SetRow SET_DISPLAY[] = {
    {OPT_THEME, "Theme", {"RZX", "CDJ-3000"}}, {OPT_APPEAR, "Appearance", {"DARK", "LIGHT"}},
    {OPT_TITLE, "Song title shows", {"NAME", "NAME + ARTIST"}}, {OPT_PHASE, "Beat phase", {"BLOCKS", "BARS", "OFF"}},
    {OPT_JUMP, "Beat Jump buttons", {"ON", "OFF"}}, {OPT_LIGHT_OFF, "Pads light up when pressed", {"ON", "OFF"}},
    {OPT_FILLED, "Pad colours (all pad modes)", {"PLAIN", "FILLED"}},
    {OPT_MENU_OFF, "Open pad mode menu when used", {"AUTOMATIC", "OFF"}},
    {OPT_TIME, "Time shown (all decks)", {"REKORDBOX", "REMAIN", "ELAPSED"}},
    {OPT_KEY, "Key shown as", {"REKORDBOX", "Em", "9A"}} };
static const SetRow SET_DISPLAY_RZX[] = {
    {OPT_THEME, "Theme", {"RZX", "CDJ-3000"}}, {OPT_APPEAR, "Appearance", {"DARK", "LIGHT"}},
    {OPT_RZX_TITLE, "Song title shows", {"NAME + ARTIST", "NAME"}}, {SET_RZX_PHASE, "Beat phase", {"BLOCKS", "OFF"}},
    {OPT_JUMP, "Beat Jump buttons", {"ON", "OFF"}}, {OPT_LIGHT_OFF, "Pads light up when pressed", {"ON", "OFF"}},
    {OPT_FILLED, "Pad colours (all pad modes)", {"PLAIN", "FILLED"}},
    {SET_ALWAYS, "Open pad mode menu when used", {"ALWAYS SHOWN"}},
    {OPT_TIME, "Time shown (all decks)", {"REKORDBOX", "REMAIN", "ELAPSED"}},
    {OPT_KEY, "Key shown as", {"REKORDBOX", "Em", "9A"}} };
static const SetRow SET_MIDDLE[] = {
    {SET_DECKS, "Decks shown", {"2", "4"}}, {SET_DIRECTION, "Waveform direction", {"HORIZONTAL", "VERTICAL"}},
    {OPT_INFO, "Song info (horizontal only)", {"ON", "OFF"}}, {OPT_COLUMN_OFF, "Deck column", {"ON", "OFF"}},
    {OPT_CFX_OFF, "Color FX panel (multi mode)", {"ON", "OFF"}},
    {OPT_NAMES_OFF, "Hot cue names on waveforms", {"ON", "OFF"}},
    {OPT_STARS_OFF, "Star ratings in the track list", {"ON", "OFF"}} };
static const SetRow SET_MIDDLE_RZX[] = {
    {SET_DECKS, "Decks shown", {"2", "4"}}, {SET_DIRECTION, "Waveform direction", {"HORIZONTAL", "VERTICAL"}},
    {OPT_INFO, "Song info (horizontal only)", {"ON", "OFF"}}, {OPT_RZX_COLUMN, "Deck column", {"ON", "OFF"}},
    {OPT_RZX_CFX, "Color FX panel (multi mode)", {"ON", "OFF"}},
    {OPT_NAMES_OFF, "Hot cue names on waveforms", {"ON", "OFF"}},
    {OPT_STARS_OFF, "Star ratings in the track list", {"ON", "OFF"}} };
static const SetRow SET_SYSTEM[] = {
    {OPT_FPS30, "Screen smoothness", {"60 FPS", "30 FPS"}},
    {OPT_QUALITY, "Picture quality", {"HIGH (93%)", "NORMAL (85%)", "LOW (75%)"}},
    {OPT_NEEDLE_OFF, "Touch needle search", {"ON", "OFF"}},
    {OPT_SHIFT_OFF, "SHIFT + EQ knobs control stems", {"ON", "OFF"}},
    {OPT_FXKNOB_OFF, "SHIFT + FX knobs: stems (no BASS)", {"ON", "OFF"}},
    {OPT_FXON_OFF, "SHIFT + FX ON: stems (no BASS)", {"ON", "OFF"}},
    {OPT_LEVER_OFF, "SHIFT + RELEASE FX: stems back", {"ON", "OFF"}},
    {OPT_END, "End of track warning", {"30 s", "15 s", "60 s", "OFF"}},
    {OPT_LOG, "Log file", {"ON", "OFF"}},
    {OPT_CFX_TWICE, "SINGLE / MULTI menu opens on", {"ONE PRESS", "TWO PRESSES"}},
    {OPT_PHRASE_OFF, "Phrase analysis on side screens", {"ON", "OFF"}} };

static const char *const SET_TABS[5] = {"DISPLAY", "MIDDLE", "TOP BAR", "COLOURS", "SYSTEM"};

/* the rows of the open page, or NULL for TOP BAR and COLOURS */
static const SetRow *ui_set_rows(int *n) {
    int tab = g_settings_tab;
    *n = tab == 0 ? 10 : tab == 4 ? 11 : 7;
    return tab == 0 ? (RZX_CDJ_THEME ? SET_DISPLAY : SET_DISPLAY_RZX) : tab == 1 ? (RZX_CDJ_THEME ? SET_MIDDLE : SET_MIDDLE_RZX)
                    : tab == 4 ? SET_SYSTEM : NULL;
}
/* a page of ten or more rows is packed closer, to keep RESET below it */
static int ui_set_pitch(int n) { return n > 10 ? 34 : n > 9 ? 37 : 41; }
static int ui_set_value(int opt) {
    if (opt == SET_ALWAYS) return 0;
    if (opt == SET_RZX_PHASE) return g_opt[OPT_PHASE] == 2;
    if (ui_set_flipped(opt)) return !g_opt[opt];
    return opt == SET_DECKS ? (int)(g_view & 1) : opt == SET_DIRECTION ? (int)(g_view >> 1 & 1) : (int)g_opt[opt];
}

static void ui_settings(void) {
    char s[64];
    rzx_rect(0, 0, 800, 480, 0x101113);
    for (int k = 0; k < 5; k++)
        ui_button(8 + k * 136, 8, 132, 34, SET_TABS[k], 13, g_settings_tab == k ? 0x000000 : UI_WHITE, ST_EDGE,
                  g_settings_tab == k ? UI_WHITE : ST_FILL);
    ui_button(704, 8, 88, 34, "CLOSE", 13, UI_WHITE, ST_EDGE, ST_FILL);
    int n;
    const SetRow *rows = ui_set_rows(&n);
    for (int r = 0; rows && r < n; r++) {
        int y = 52 + r * ui_set_pitch(n), count = 0, value = ui_set_value(rows[r].opt);
        snprintf(s, sizeof(s), "%s", rows[r].label);
        ui_text(16, y + 23, 15, W_REG, UI_WHITE, AT_LEFT, 290, s);
        while (count < 4 && rows[r].choice[count]) count++;
        int w = count > 3 ? 116 : 156;
        for (int c = 0; c < count; c++)
            ui_button(312 + c * (w + 4), y, w, ui_set_pitch(n) - (n > 9 ? 3 : 5), rows[r].choice[c], 13, value == c ? 0x000000 : UI_WHITE, ST_EDGE,
                      value == c ? 0x0A82E0 : ST_FILL);
    }
    if (g_settings_tab == 4) ui_button(312, 428, 240, 40, "RESET ALL SETTINGS", 13, UI_WHITE, ST_RED, ST_FILL);
    if (g_settings_tab == 2 && !RZX_CDJ_THEME) ui_text(400, 240, 18, W_REG, ST_GREY, AT_CENTER, 760, "The RZX theme has no top bar.");
    else if (g_settings_tab == 2) {
        int used = rzx_top_count();
        ui_text(16, 70, 13, W_REG, ST_GREY, AT_LEFT, 700, "Buttons on the side screens, left to right. Tap one to select it.");
        for (int k = 0; k < 8; k++) {
            int x = 8 + k * 99, item = g_opt[OPT_TOP + k];
            rzx_rect(x, 80, 95, 56, k == g_top_sel && item ? 0x0A82E0 : ST_FILL);
            ui_box(x, 80, 95, 56, ST_EDGE);
            if (!item) continue;
            ui_text(x + 47, TOP_NAME[item][1][0] ? 104 : 114, 12, W_SEMI, UI_WHITE, AT_CENTER, 91, TOP_NAME[item][0]);
            ui_text(x + 47, 124, 12, W_SEMI, UI_WHITE, AT_CENTER, 91, TOP_NAME[item][1]);
        }
        static const char *ACT[4] = {"< MOVE", "MOVE >", "REMOVE", "RESET TO DEFAULT"};
        for (int k = 0; k < 4; k++) ui_button(8 + k * 198, 146, 190, 36, ACT[k], 13, UI_WHITE, ST_EDGE, ST_FILL);
        ui_text(16, 214, 13, W_REG, ST_GREY, AT_LEFT, 700, "Tap to add");
        for (int item = 1; item < TOP_ITEMS; item++) {
            int k = item - 1, x = 8 + k % 5 * 158, y = 224 + k / 5 * 56, in = 0;
            for (int t = 0; t < used; t++) in |= g_opt[OPT_TOP + t] == item;
            snprintf(s, sizeof(s), "%s %s", TOP_NAME[item][0], TOP_NAME[item][1]);
            ui_button(x, y, 154, 48, s, 13, in ? ST_GREY : UI_WHITE, ST_EDGE, in ? 0x000000 : ST_FILL);
        }
        if (used > 6) ui_text(16, 420, 13, W_SEMI, ST_ORANGE, AT_LEFT, 760,
                              "More than 6 buttons: they get narrower and long song names are cut short.");
    }
    if (g_settings_tab == 3) {
        static const char *BAND[3] = {"Low", "Mid", "High"};
        for (int b = 0; b < 3; b++) {
            int y = 70 + b * 66;
            ui_text(16, y + 30, 16, W_REG, UI_WHITE, AT_LEFT, 90, BAND[b]);
            for (int c = 0; c < 9; c++) {
                int x = 110 + c * 76, save = g_opt[OPT_LOW + b];
                static const uint32_t stock[3] = { 0x0055E2, 0xF2AA3C, 0xF5F5F5 };
                rzx_rect(x, y, 70, 48, c ? OPT_SWATCH[c] : stock[b]);
                if (!c) ui_text(x + 35, y + 29, 10, W_BOLD, 0x000000, AT_CENTER, 66, "STOCK");
                if (save == c) { ui_box(x - 3, y - 3, 76, 54, UI_WHITE); ui_box(x - 2, y - 2, 74, 52, UI_WHITE); }
            }
        }
        for (int x = 0; x < 760; x++) {                       /* a made-up shape, to preview */
            int beat = x % 24, h[3] = { 46 - beat, 30 - beat / 2, beat < 6 ? 16 - beat * 2 : 6 };
            for (int b = 0; b < 3; b++) rzx_rect(20 + x, 330 - h[b], 1, 2 * h[b], rzx_band(b));
        }
        ui_button(312, 420, 240, 40, "RESET COLOURS", 13, UI_WHITE, ST_EDGE, ST_FILL);
    }
}

/* where the gear is: top right, or top left when the waveforms stand upright */
static int ui_gear_x(void) { return (g_view & 2) ? 2 : 742; }

static void ui_gear(void) {
    ui_button(ui_gear_x(), 1, 56, 29, "\xe2\x9a\x99", 22, UI_WHITE, ST_EDGE, ST_FILL);
}
