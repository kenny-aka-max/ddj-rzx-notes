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

/* screen 0 left, 1 middle, 2 right; x, y in screen pixels */
static void rzx_tap(int screen, int x, int y) {
    if (screen == 1) {
        if (g_cfxmenu) {                              /* SOUND COLOR FX SETTING */
            static const unsigned char CFX[6] = {0x00, 0x01, 0x02, 0x03, 0x24, 0x25};
            int pick = (int)g_cfxpick - 1;
            if (x >= 660 && y >= 430) { InterlockedExchange(&g_cfxmenu, 0); return; }
            if (g_cfxmenu == 1) {
                if (x >= 204 && x < 596 && y >= 100 && y < 376) rzx_press(0x96, CFX[(y - 100) / 92 * 2 + (x - 204) / 200]);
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
        int four = g_view & 1, vert = g_view >> 1 & 1, n = four ? 4 : 2;
        static const int FOUR[4] = {2, 0, 1, 3};
        int k = vert ? x / (800 / n) : y / (480 / n);
        if (k < 0 || k >= n) return;
        int i = four ? FOUR[k] : (int)g_side_deck[k];
        int tag = 0;
        if (!vert && x >= 740) tag = y % (480 / n) < 480 / n / 2 ? 0x58 : 0x5C;
        else if (vert && y >= 450) tag = x % (800 / n) < 800 / n / 2 ? 0x58 : 0x5C;
        if (tag) rzx_press(0x90 | i, tag);
        /* the deck numbers stand in for the screen buttons without a controller */
        else if (!vert && x < 46) InterlockedExchange(&g_view, g_view ^ (y < 240 ? 1 : 2));
        else if (vert && y < 28) InterlockedExchange(&g_view, g_view ^ (x < 400 ? 1 : 2));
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
            static const unsigned char CFX[6] = {0x00, 0x01, 0x02, 0x03, 0x24, 0x25};
            if (x >= 20 && x < 404 && y >= 72 && y < 184)
                rzx_press(0x96, CFX[(y - 72) / 56 * 3 + (x - 20) / 128]);
            return;
        }
        if (x < 70 && y < 44) InterlockedExchange(&g_sview[side], 0);                 /* CLOSE */
        else if (x >= 730 && y < 44) InterlockedExchange(&g_xy_hold[side], !g_xy_hold[side]);   /* HOLD */
        return;
    }
    if (ui_stems_deck(side) >= 0 && y < 272) {          /* STEMS: the bars themselves are dragged */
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
    int two = view == 1 && g_info2[side], y0 = two ? 262 : 278;
    if (view != 1 && y < 70) {
        if (x >= 590) InterlockedExchange(&g_releaselist[side], 1);
        else if (x < 196 || !g_fx[side].single) rzx_fx_open(side, x / 196);
        return;
    }
    if (view == 0 && g_stems_on && x >= 444 && x < 614 && y >= 80 && y < 104) {     /* STEMS */
        InterlockedExchange(&g_stem_open[side], 1);
        return;
    }
    if (view == 0 && x >= 622 && x < 792 && y >= 80 && y < 104) {     /* COLOR */
        InterlockedExchange(&g_color_off[deck], !g_color_off[deck]);
        return;
    }
    if (view == 0 && y >= 116 && y < 268) {
        int k = (x - 8) / 197 + (y >= 192 ? 4 : 0), mode = g_pads[deck];
        if (k < 0 || k > 7 || (mode == 0 && d->hot[k] < 0)) return;   /* an empty pad would record a cue */
        rzx_press(0x97 + deck, mode * 16 + k);
        return;
    }
    int ty = y - y0;
    if (x < 76 && ty >= 0 && ty < 66)                 /* deck box: stands in for the screen buttons */
        InterlockedExchange(&g_sview[side], (view + 1) % 5);
    else if (x >= 380 && x < 530 && ty >= 0 && ty < 66) InterlockedExchange(&g_flip_remain[deck], !g_flip_remain[deck]);
    else if (x >= 590 && x < 636 && ty >= 0 && ty < 30) rzx_press(0x90 | deck, 0x1A);   /* MT */
    else if (x >= 656 && ty >= 0 && ty < 66) rzx_press(0x90 | deck, 0x5C);              /* BPM box: MASTER */
    else if (x < 98 && ty >= 164) rzx_press(0x90 | deck, 0x35);                         /* QUANTIZE */
    else if (x >= 716 && ty >= 78 && ty < 110) rzx_press(0x90 | deck, 0x60);            /* tempo range */
    else if (x >= 716 && ty >= 116 && ty < 162) rzx_press(0x90 | deck, 0x14);           /* auto loop */
}
