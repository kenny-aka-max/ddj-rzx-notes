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

/* The effect picked from a list: rekordbox only steps to the next one, so press
 * until the slot shows it. */
static volatile LONG g_pick_slot, g_pick_effect, g_pick_left;

static void rzx_pick_step(void) {
    static DWORD at;
    if (!g_pick_left || GetTickCount() - at < 250) return;
    at = GetTickCount();
    if (!g_fx.found || g_fx.slot[g_pick_slot].effect == g_pick_effect) { g_pick_left = 0; return; }
    g_pick_left--;
    rzx_press(0x94, 0x63 + g_pick_slot);
}

/* screen 0 left, 1 middle, 2 right; x, y in screen pixels */
static void rzx_tap(int screen, int x, int y) {
    if (screen == 1) {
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
        if (x < 70 && y < 44) InterlockedExchange(&g_sview[side], 0);
        return;
    }
    int open = g_fxlist[side];
    if (open) {                                       /* the list takes the next tap */
        int left = 8 + (open - 1) * 194, k = (y - 66) / 28;
        InterlockedExchange(&g_fxlist[side], 0);
        if (x >= left && x < left + 188 && y >= 66 && k < 14) {
            g_pick_slot = open - 1;
            g_pick_effect = UI_FXLIST[k];
            g_pick_left = 16;
        }
        return;
    }
    int two = view == 1 && g_info2[side], y0 = two ? 262 : 278;
    if (view != 1 && y < 70) {
        if (x < 590) InterlockedExchange(&g_fxlist[side], x / 196 + 1);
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
