/* What a tap does. Commands are queued as the controller's own MIDI messages
 * (DDJ-RZX.midi.csv) and handed to rekordbox by rzx_search.h. */
#pragma once

static uint32_t g_send[256];           /* short MIDI messages, used by one thread */
static unsigned g_send_in, g_send_out;

/* a button press and release */
static void rzx_press(unsigned status, unsigned note) {
    if (g_send_in - g_send_out > 254) return;
    g_send[g_send_in++ & 255] = status | note << 8 | 0x7Fu << 16;
    g_send[g_send_in++ & 255] = status | note << 8;
}

/* The effect picked from a list. rekordbox has one control per effect
 * (FX1-1Select.ECHO ...), which the installer adds to the RZX mapping as
 * CC BA xx, xx = 0x40 + slot * 16 + the effect's place in UI_FX. rekordbox
 * ignores notes on that channel. */
static volatile LONG g_pick_side, g_pick_release_side, g_pick_slot, g_pick_effect, g_pick_left, g_pick_direct, g_pick_code, g_pick_native;

/* The CC BA xx that the mapping file gives an effect's by-name control
 * ("FX1-1Select.MTDELAY", FX2- for the right side: the name without its spaces), or -1. */
static int rzx_fx_code(int side, const char *name) {
    char path[MAX_PATH], line[256], want[48] = "FX1-1Select.";
    int n = (int)strlen(want), code = -1;
    want[2] = (char)('1' + side);
    for (; *name && n < 45; name++)
        if (*name != ' ') want[n++] = *name;
    want[n++] = ',';
    want[n] = 0;
    DWORD len = GetModuleFileNameA(NULL, path, MAX_PATH - 40);
    while (len && path[len - 1] != '\\') len--;
    strcpy(path + len, "MidiMappings\\DDJ-RZX.midi.csv");
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    while (code < 0 && fgets(line, sizeof(line), f))
        if (!strncmp(line, want, n)) {
            const char *cc = strstr(line, ",Button,BA");
            unsigned v;
            if (cc && sscanf(cc + 10, "%2x", &v) == 1) code = (int)v;
        }
    fclose(f);
    return code;
}

static void rzx_pick_step(void) {
    static DWORD at;
    static char was[32];                 /* the name we last pressed away from */
    if (!g_pick_left) return;
    if (g_pick_native) {                 /* Multi mode: rekordbox's own routine, any slot */
        g_pick_native = 0;
        if (rzx_fx_set(g_pick_side, g_pick_slot, g_pick_effect)) {
            g_pick_direct = 0;
            at = GetTickCount();
            was[0] = 0;
            return;
        }
    }
    if (g_pick_direct) {                 /* slot 1: by name, CC BA 40 + place */
        g_pick_direct = 0;
        rzx_press(0xBA, g_pick_code);
        at = GetTickCount();
        was[0] = 0;
        return;
    }
    /* give the direct control time to act before stepping */
    if (!was[0] && GetTickCount() - at < 300) return;
    /* rekordbox has a by-name control for slot 1 only (and may not know every
     * name). Otherwise there is just "next effect" (9463 + slot), so press until the name matches: by name, so
     * the order and length of the list do not matter. Press again as soon as
     * the name has changed (about 65 ms), or after 300 ms if it has not. */
    char name[32];
    if ((g_fx[g_pick_side].single && g_pick_slot) || !rzx_fx_name(g_pick_side, g_pick_slot, name, sizeof(name)) || !_stricmp(name, UI_FX[g_pick_effect])) {
        g_pick_left = 0;
        was[0] = 0;
        return;
    }
    if (GetTickCount() - at < 300 && !strcmp(name, was)) return;
    at = GetTickCount();
    strcpy(was, name);
    if (--g_pick_left == 0) was[0] = 0;
    rzx_press(0x94 + g_pick_side, 0x63 + g_pick_slot);
}

/* RELEASE FX picked from its list: its type is a relative rotary (BA 00), so
 * turn it one click at a time until the screen's name matches. */
static void rzx_pick_release_step(void) {
    static DWORD at;
    if (!g_pick_release_left || GetTickCount() - at < 250) return;
    at = GetTickCount();
    if (!g_fx[g_pick_release_side].release[0] || !strcmp(g_fx[g_pick_release_side].release, UI_RELEASE[g_pick_release_want])) { g_pick_release_left = 0; return; }
    g_pick_release_left--;
    int have = 0;
    while (have < 3 && strcmp(g_fx[g_pick_release_side].release, UI_RELEASE[have])) have++;
    if (g_send_in - g_send_out > 254) return;
    g_send[g_send_in++ & 255] = 0xBA | (unsigned)g_pick_release_side << 8 | (have < g_pick_release_want ? 1u : 127u) << 16;
}

/* opens a slot's list on the page that holds its effect */
static void rzx_fx_open(int side, int slot) {
    int page = 0;
    for (int k = 0; g_fx[side].found && k < g_nlisted; k++)
        if (rzx_fx_listed(g_fx[side].single, k) == g_fx[side].slot[slot].effect) page = k / 20;
    InterlockedExchange(&g_fxpage[side], page);
    InterlockedExchange(&g_fxlist[side], slot + 1);
}

/* SYNC and MASTER, TIME: what a tap on the screen does with the setting */
static void rzx_tap_time(int deck) {
    if (g_opt[OPT_TIME]) InterlockedExchange(&g_opt[OPT_TIME], g_opt[OPT_TIME] == 1 ? 2 : 1);   /* all decks */
    else InterlockedExchange(&g_flip_remain[deck], !g_flip_remain[deck]);
}

/* a menu row or the stems, from the CDJ side screen */
static void rzx_tap_cdj_row(int side, int deck, int x) {
    int menu = g_menu[side], mode = g_pads[deck] & 7, k = (x - 4) * 8 / 796;
    int sd = ui_stems_deck(side);
    if (sd >= 0) {                                  /* the square: cut, or back */
        for (int s = cdj_stem_first(); s < 4; s++) {
            int w, x0 = cdj_stem_at(s, &w);
            if (x < x0 || x >= x0 + 54) continue;
            if (!s) {
                InterlockedExchange(&g_bass_off[sd], !g_bass_off[sd]);
                rzx_press(0xB0 + sd, 0x4A);
            } else {
                InterlockedExchange(&g_stem_ramp_ms[sd][s], g_stem_level[sd][s] > 0 ? 0 : 1);
                InterlockedExchange(&g_stem_ramp[sd][s], (LONG)(GetTickCount() | 1));
            }
        }
        return;
    }
    if (k < 0 || k > 7) return;
    const RzxDeck *d = &g_decks[deck];
    if (menu == 1 && (mode == 3 || mode == 7)) InterlockedExchange(&g_last_sample[deck], k);
    if (menu == 1 && !(mode == 0 && d->hot[k] < 0)) rzx_press(0x97 + deck, mode * 16 + k);   /* an empty pad would record a cue */
    else if (menu == 3) rzx_press(0xBC + deck, 0x20 + k);          /* beat loop: the installer's lines */
    else if (menu == 4) {                                          /* key shift: from the original key, in semitones */
        if (k == 7) { rzx_press(0xBC + deck, 0x2B); return; }
        rzx_press(0xBC + deck, 0x28);
        for (int n = 0; n < abs(k - 3); n++) rzx_press(0xBC + deck, k < 3 ? 0x29 : 0x2A);
    }
}

/* a top bar button */
static void rzx_tap_top(int side, int deck, int item) {
    int menu = g_menu[side], mode = g_pads[deck] & 7;
    int want = item == 2 ? 3 : item == 3 ? 4 : item == 12 ? 2 : TOP_MODE[item] >= 0 ? 1 : 0;
    if (item == 1) {
        if (g_stems_on) InterlockedExchange(&g_stem_open[side], ui_stems_deck(side) < 0);
    } else if (item == 13) InterlockedExchange(&g_sview[side], 1);
    else if (want) {
        int same = menu == want && (want != 1 || mode == TOP_MODE[item]);
        if (want == 1) InterlockedExchange(&g_pads[deck], TOP_MODE[item]);
        InterlockedExchange(&g_menu[side], same ? 0 : want);
        InterlockedExchange(&g_stem_open[side], 0);
    }
}

/* The CDJ-3000 side screen (rzx_cdjui.h): pad view, and track info's lower part. */
static void rzx_tap_cdj(int side, int deck, int x, int y) {
    if (g_sview[side] == 1 && y < 296) {                           /* track info: back */
        InterlockedExchange(&g_sview[side], 0);
        return;
    }
    if (y < 58) {
        if (x < 58) InterlockedExchange(&g_sview[side], 1);        /* the artwork: track info */
        else if (x >= rzx_top_x()) {
            int k = (x - rzx_top_x()) / (rzx_top_w() + 4);
            if (k < rzx_top_count()) rzx_tap_top(side, deck, g_opt[OPT_TOP + k]);
        }
    } else if (y < 90) {
        if (x >= 604) InterlockedExchange(&g_releaselist[side], 1);
        else if (x < 204 || !g_fx[side].single) rzx_fx_open(side, x / 200 > 2 ? 2 : x / 200);
    } else if (y < 116 && g_opt[OPT_PHASE] != 2) {
        /* one beat back or on: what the first two BEAT JUMP pads send */
        if (g_opt[OPT_JUMP] && x >= 160 && x < 232) rzx_press(0x97 + deck, 4 * 16);
        else if (g_opt[OPT_JUMP] && x >= 596 && x < 668) rzx_press(0x97 + deck, 4 * 16 + 1);
    } else if (y >= 244 && y < 296 && (g_menu[side] || ui_stems_deck(side) >= 0)) {
        rzx_tap_cdj_row(side, deck, x);
    } else if (y >= 300 && y < 366) {
        if (x >= 80 && x < 154) {
            if (y < 331) {
                rzx_press(0x90 | deck, 0x5D);
                InterlockedExchange(&g_flip_cue[deck], !g_flip_cue[deck]);
            } else rzx_press(0x90 | deck, 0x58);
        } else if (x >= 160 && x < 366) rzx_tap_time(deck);
        else if (x >= 372 && x < 442) rzx_press(0x90 | deck, 0x40);       /* SLIP */
        else if (x >= 540 && x < 610 && y < 326) rzx_press(0x90 | deck, 0x60);
        else if (x >= 656) rzx_press(0x90 | deck, 0x5C);                  /* BPM box: MASTER */
    } else if (y >= 366) {
        if (x < 80 && y < 405) rzx_press(0x90 | deck, 0x35);
        else if (x < 80 && y < 450) rzx_press(0x90 | deck, 0x14);
        else if (x >= 720 && y < 410) {
            rzx_press(0x90 | deck, 0x1A);
            InterlockedExchange(&g_flip_mt[deck], !g_flip_mt[deck]);
        }
    }
}

/* the settings pages */
static void rzx_tap_settings(int x, int y) {
    if (y < 46) {
        if (x >= 704) InterlockedExchange(&g_settings_open, 0);
        else if (x >= 8 && x < 688) InterlockedExchange(&g_settings_tab, (x - 8) / 136);
        return;
    }
    int tab = g_settings_tab, n;
    const SetRow *rows = ui_set_rows(&n);
    if (rows) {
        int r = (y - 52) / ui_set_pitch(n);
        if (tab == 4 && y >= 428 && x >= 312 && x < 552) { rzx_opt_defaults(); InterlockedExchange(&g_view, 0); return; }
        if (y < 52 || r >= n || x < 312) return;
        int count = 0;
        while (count < 4 && rows[r].choice[count]) count++;
        int c = (x - 312) / ((count > 3 ? 116 : 156) + 4);
        if (c >= count || rows[r].opt == SET_ALWAYS) return;
        if (rows[r].opt == SET_RZX_PHASE) { InterlockedExchange(&g_opt[OPT_PHASE], c ? 2 : 0); return; }
        if (rows[r].opt == SET_DECKS) InterlockedExchange(&g_view, (g_view & ~1) | c);
        else if (rows[r].opt == SET_DIRECTION) InterlockedExchange(&g_view, (g_view & ~2) | c << 1);
        else InterlockedExchange(&g_opt[rows[r].opt], ui_set_flipped(rows[r].opt) ? !c : c);
    } else if (tab == 2 && RZX_CDJ_THEME) {
        if (y >= 80 && y < 136) InterlockedExchange(&g_top_sel, (x - 8) / 99);
        else if (y >= 146 && y < 182) {
            int k = (x - 8) / 198;
            if (k == 0) rzx_top_move(-1);
            else if (k == 1) rzx_top_move(1);
            else if (k == 2) rzx_top_remove(g_top_sel);
            else for (int t = 0; t < 8; t++) InterlockedExchange(&g_opt[OPT_TOP + t], t < 4 ? t + 1 : 0);
        } else if (y >= 224 && y < 392) {
            int item = (y - 224) / 56 * 5 + (x - 8) / 158 + 1;
            if (item < TOP_ITEMS) rzx_top_add(item);
        }
    } else if (tab == 3) {
        int b = (y - 70) / 66, c = (x - 110) / 76;
        if (y >= 70 && b < 3 && x >= 110 && c < 9) InterlockedExchange(&g_opt[OPT_LOW + b], c);
        else if (y >= 420 && x >= 312 && x < 552)
            for (int k = 0; k < 3; k++) InterlockedExchange(&g_opt[OPT_LOW + k], 0);
    }
}

/* the middle screen as cdj_middle draws it */
static void rzx_tap_middle(int x, int y) {
    CdjMid m = cdj_mid_layout();
    if (m.cfxw && x >= m.W && y < m.H) {            /* Color FX: pick for that channel */
        int k = y >= 30 ? (y - 30) / ((m.H - 30) / 6) : -1;
        if (k >= 0 && k < 6) {
            InterlockedExchange(&g_cfxpick, k + 1);
            InterlockedExchange(&g_cfxmenu, 2);
        }
        return;
    }
    if (y >= m.H) return;
    if (!RZX_CDJ_THEME) {                           /* the RZX theme keeps its own buttons */
        int size = m.vert ? m.W / m.n : m.H / m.n, k = (m.vert ? x : y) / size;
        if (k >= m.n) return;
        int i = m.n == 4 ? MID_FOUR[k] : (int)g_side_deck[k];
        int bh = ui_sync_h(size), sy = ui_sync_y(m.n, m.colw, size);
        if (!m.vert && x < m.colw + 4 && y % size >= sy && y % size < sy + 2 * bh + 1)
            rzx_press(0x90 | i, y % size < sy + bh ? 0x58 : 0x5C);
        else if (m.vert && y >= m.H - 48) rzx_press(0x90 | i, x % size < size / 2 ? 0x58 : 0x5C);
        else if (!m.vert && x < m.colw) InterlockedExchange(&g_view, g_view ^ (y < m.H / 2 ? 1 : 2));
        else if (m.vert && y < 42) InterlockedExchange(&g_view, g_view ^ (x < m.W / 2 ? 1 : 2));
        return;
    }
    int size = m.vert ? m.W / m.n : m.H / m.n, k = (m.vert ? x : y) / size;
    if (k >= m.n) return;
    int i = m.n == 4 ? MID_FOUR[k] : (int)g_side_deck[k];
    if (!m.vert && x < m.colw) {
        int sy = ui_sync_y(m.n, m.colw, size), bh = ui_sync_h(size);
        if (y % size >= sy && y % size < sy + 2 * bh + 1) rzx_press(0x90 | i, y % size < sy + bh ? 0x58 : 0x5C);
        else InterlockedExchange(&g_view, g_view ^ (y < m.H / 2 ? 1 : 2));
    } else if (m.vert && y >= m.H - 48) rzx_press(0x90 | i, x % size < size / 2 ? 0x58 : 0x5C);
    else if (m.vert && y < 30) InterlockedExchange(&g_view, g_view ^ (x < m.W / 2 ? 1 : 2));
}

/* screen 0 left, 1 middle, 2 right; x, y in screen pixels */
static void rzx_tap(int screen, int x, int y) {
    if (screen == 1) {
        if (g_cfxmenu) {                              /* SOUND COLOR FX SETTING */
            int pick = (int)g_cfxpick - 1;
            if (x >= 660 && y >= 430) { InterlockedExchange(&g_cfxmenu, 0); return; }
            if (g_cfxmenu == 1) {
                if (x >= 204 && x < 596 && y >= 100 && y < 376) { InterlockedExchange(&g_cfx_want, (y - 100) / 92 * 2 + (x - 204) / 200 + 1); InterlockedExchange(&g_cfxmenu, 0); }
            } else if (pick >= 0) {
                int k = x >= 16 && x < 796 && y >= 100 && y < 376 ? (y - 100) / 92 * 3 + (x - 16) / 260 : -1;
                if (k >= 0 && k < g_cfxm.nitem) rzx_post(17, RZX_CFX_AT[pick] << 8 | k);
                InterlockedExchange(&g_cfxpick, 0);
            } else if (y >= 100 && y < 184 && x >= 16 && x < 792)
                InterlockedExchange(&g_cfxpick, (x - 16) / 194 + 2);
            else if (y >= 194 && y < 278)
                InterlockedExchange(&g_cfxpick, x < 400 ? 1 : 6);
            return;
        }
        if (rzx_browse_showing()) { InterlockedExchange(&g_browse_at, 0); return; }
        if (g_settings_open) { rzx_tap_settings(x, y); return; }
        if (x >= ui_gear_x() - 14 && x < ui_gear_x() + 70 && y < 44) { InterlockedExchange(&g_settings_open, 1); return; }
        if (RZX_CDJ_THEME || rzx_mid_extras()) { rzx_tap_middle(x, y); return; }
        int four = g_view & 1, vert = g_view >> 1 & 1, n = four ? 4 : 2;
        static const int FOUR[4] = {2, 0, 1, 3};
        int k = vert ? x / (800 / n) : y / (480 / n);
        if (k < 0 || k >= n) return;
        int i = four ? FOUR[k] : (int)g_side_deck[k];
        int tag = 0, size = vert ? 800 / n : 480 / n;
        int bh = ui_sync_h(size), sy = ui_sync_y(n, 46, size);    /* SYNC over MASTER */
        if (!vert && x < 46 && y % size >= sy && y % size < sy + 2 * bh + 1) tag = y % size < sy + bh ? 0x58 : 0x5C;
        else if (vert && y >= 432) tag = x % size < size / 2 ? 0x58 : 0x5C;
        if (tag) rzx_press(0x90 | i, tag);
        /* the deck numbers stand in for the screen buttons without a controller */
        else if (!vert && x < 46) InterlockedExchange(&g_view, g_view ^ (y < 240 ? 1 : 2));
        else if (vert && y < 42) InterlockedExchange(&g_view, g_view ^ (x < 400 ? 1 : 2));
        return;
    }
    int side = screen == 2, deck = (int)g_side_deck[side], view = g_sview[side];
    const RzxDeck *d = &g_decks[deck];
    if (view >= 3) {
        int repeat = view == 4;
        if (g_xy_setup[side]) {                        /* the double-press setup menu */
            if (x >= 344 && x < 456 && y >= 420 && y < 452) InterlockedExchange(&g_xy_setup[side], 0);   /* X-Y PAD */
            else if (!repeat && x >= 424 && x < 774) {
                int k = (y - 92) / 56;
                if (k >= 0 && k < 3) { InterlockedExchange(&g_xy_setup[side], 0); rzx_fx_open(side, k); }
            }
            /* Sound Color FX: what the button of that name would send */
            if (x >= 20 && x < 404 && y >= 72 && y < 184)
                InterlockedExchange(&g_cfx_want, (y - 72) / 56 * 3 + (x - 20) / 128 + 1);
            return;
        }
        if (x < 70 && y < 44) InterlockedExchange(&g_sview[side], 0);                 /* CLOSE */
        else if (x >= 730 && y < 44) InterlockedExchange(&g_xy_hold[side], !g_xy_hold[side]);   /* HOLD */
        return;
    }
    if (ui_stems_deck(side) >= 0 && y < 272 && !(RZX_CDJ_THEME && view == 0)) {          /* STEMS: the bars themselves are dragged */
        deck = ui_stems_deck(side);
        if (x >= 712 && y < 40) { InterlockedExchange(&g_stem_open[side], 0); return; }
        int k = y >= 44 ? (y - 44) / 56 : -1;
        if (k == 0 && g_stems3) {
            return;
        } else if (k == 0 && ((x >= 290 && x < 410 && g_bass_off[deck]) || (x >= 416 && x < 536 && !g_bass_off[deck]))) {
            InterlockedExchange(&g_bass_off[deck], !g_bass_off[deck]);
            rzx_press(0xB0 + deck, 0x4A);
        } else if (k == 0 && x < 200) {                  /* the word BASS: mute, unmute */
            InterlockedExchange(&g_bass_off[deck], !g_bass_off[deck]);
            rzx_press(0xB0 + deck, 0x4A);
        } else if (k >= 1 && k <= 3 && x < 200) {        /* a stem's name: cut, or back if already cut */
            InterlockedExchange(&g_stem_ramp_ms[deck][k], g_stem_level[deck][k] > 0 ? 0 : 1);
            InterlockedExchange(&g_stem_ramp[deck][k], (LONG)(GetTickCount() | 1));
        } else if (k >= 1 && k <= 3 && x >= 646) {       /* RESET at once, FADE over four beats */
            float bpm = g_decks[deck].bpm;
            InterlockedExchange(&g_stem_ramp_ms[deck][k], x < 715 ? 1 : bpm > 40 ? (LONG)(240000 / bpm) : 2000);
            InterlockedExchange(&g_stem_ramp[deck][k], (LONG)(GetTickCount() | 1));
        }
        return;
    }
    int open = g_fxlist[side];
    if (open) {                                       /* the full-screen page takes the next tap */
        if (x >= 742 && y >= 100 && y < 406) {          /* page up, page down */
            int page = g_fxpage[side] + (y < 253 ? -1 : 1);
            if (page >= 0 && page < rzx_fx_pages()) InterlockedExchange(&g_fxpage[side], page);
            return;
        }
        InterlockedExchange(&g_fxlist[side], 0);        /* BACK, or anywhere else, closes */
        if (x < 8 || y < 100 || y >= 412) return;
        int col = (x - 8) / 146, row = (y - 100) / 78;
        int fx = col < 5 ? rzx_fx_listed(g_fx[side].single, g_fxpage[side] * 20 + row * 5 + col) : -1;
        if (fx >= 0) {
            g_pick_side = side;
            g_pick_slot = open - 1;
            g_pick_effect = fx;
            g_pick_code = open == 1 ? rzx_fx_code(side, UI_FX[fx]) : -1;
            g_pick_direct = g_pick_code >= 0;
            g_pick_native = !g_fx[side].single;
            g_pick_left = 64;
        }
        return;
    }
    if (g_releaselist[side]) {                         /* RELEASE FX SELECT */
        InterlockedExchange(&g_releaselist[side], 0);
        int col = (x - 10) / 196;                       /* one row of three, as drawn */
        if (x >= 10 && col >= 0 && col < 3 && y >= 100 && y < 166) {
            g_pick_release_side = side;
            g_pick_release_want = col;
            g_pick_release_left = 4;
        }
        return;
    }
    if ((view == 0 || (view == 1 && !g_info2[side])) && RZX_CDJ_THEME) { rzx_tap_cdj(side, deck, x, y); return; }
    if (view == 1 && g_info2[side] && RZX_CDJ_THEME) {   /* two decks, mirrored */
        int low = y >= 240, head = low ? 424 : 0, over = low ? 368 : 62;
        if (!low) deck ^= 2;
        if (y >= head && y < head + 56) {
            if (x < 98) InterlockedExchange(&g_sview[side], 2);              /* number, artwork: next view */
            else if (x >= 366 && x < 540) rzx_tap_time(deck);
            else if (x >= 672) rzx_press(0x90 | deck, y >= head + 37 && x < 733 ? 0x58 : 0x5C);
        } else if (y >= over && y < over + 50) {
            if (x < 80 && y < over + 25) {
                rzx_press(0x90 | deck, 0x5D);
                InterlockedExchange(&g_flip_cue[deck], !g_flip_cue[deck]);
            } else if (x < 80) rzx_press(0x90 | deck, 0x35);
            else if (x >= 720 && y < over + 25) {
                rzx_press(0x90 | deck, 0x1A);
                InterlockedExchange(&g_flip_mt[deck], !g_flip_mt[deck]);
            } else if (x >= 720) rzx_press(0x90 | deck, 0x14);
        }
        return;
    }
    int two = view == 1 && g_info2[side], y0 = two ? 262 : 278;
    if (two && y < 240) {                                /* the other deck, stacked above */
        deck ^= 2;
        d = &g_decks[deck];
        y0 = 28;
    }
    if (view != 1 && y < 56) {
        if (x >= 642) InterlockedExchange(&g_releaselist[side], 1);
        else if (x >= 118 && (x < 292 || !g_fx[side].single)) rzx_fx_open(side, (x - 118) / 174);
        return;
    }
    int jump = ui_jump_on();
    if (view == 0 && jump && y >= 64 && y < 88) {        /* one beat: the first two BEAT JUMP pads */
        if (x >= 168 && x < 244) rzx_press(0x97 + deck, 4 * 16);
        else if (x >= 476 && x < 552) rzx_press(0x97 + deck, 4 * 16 + 1);
    }
    if (view == 0 && g_stems_on && x >= 664 && x < 792 && y >= 64 && y < 88) {     /* STEMS */
        InterlockedExchange(&g_stem_open[side], 1);
        return;
    }
    if (view == 0 && y >= 100 && y < 265) {
        int k = (x - 8) / 197 + (y >= 185 ? 4 : 0), mode = g_pads[deck];
        if (k < 0 || k > 7 || (mode == 0 && d->hot[k] < 0)) return;   /* an empty pad would record a cue */
        if (mode == 3 || mode == 7) InterlockedExchange(&g_last_sample[deck], k);
        rzx_press(0x97 + deck, mode * 16 + k);
        return;
    }
    int ty = y - y0;
    if (x < 76 && ty >= 0 && ty < 66)                 /* deck box: stands in for the screen buttons */
        InterlockedExchange(&g_sview[side], (view + 1) % 5);
    else if (x >= 430 && x < 492 && ty >= 0 && ty < 34) {          /* A.CUE (TIME MODE held) */
        rzx_press(0x90 | deck, 0x5D);
        InterlockedExchange(&g_flip_cue[deck], !g_flip_cue[deck]);  /* rekordbox saves it late */
    } else if (x >= 380 && x < 530 && ty >= 0 && ty < 66) rzx_tap_time(deck);
    else if (x >= 534 && x < 656 && ty >= 0 && ty < 66) {          /* MT: the whole TEMPO column */
        rzx_press(0x90 | deck, 0x1A);
        InterlockedExchange(&g_flip_mt[deck], !g_flip_mt[deck]);
    }
    else if (x >= 656 && ty >= 0 && ty < 66) rzx_press(0x90 | deck, 0x5C);              /* BPM box: MASTER */
    else if (x < 98 && ty >= 164) rzx_press(0x90 | deck, 0x35);                         /* QUANTIZE */
    else if (x >= 716 && ty >= 78 && ty < 110) rzx_press(0x90 | deck, 0x60);            /* tempo range */
    else if (x >= 716 && ty >= 116 && ty < 162) rzx_press(0x90 | deck, 0x14);           /* auto loop */
}
