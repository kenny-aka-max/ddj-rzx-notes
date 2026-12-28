/* Needle search and waveform dragging from the side screens.
 *
 * rekordbox has a real needle search control (controllers with a touch strip),
 * which the DDJ-RZX mapping leaves out. rzx_mapping.h adds it, on codes the
 * RZX does not use: note 9C+deck 0x5B = finger down, control BC+deck 0x5B (+0x20 for the
 * low half) = position, 14 bits of the whole track. Sent to rekordbox's own MIDI
 * input callback as if from the controller. Off unless
 * Needle search can be turned off with needle_search=0 in rzx.ini. */
#pragma once

/* The controller's ports belong to rekordbox: only one program can have them.
 * So rekordbox.exe's calls that open and close them are watched, its input is
 * copied on the way past, and our SysEx goes out through its output handle. */
typedef void (CALLBACK *RzxMidiCb)(HMIDIIN, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);
typedef void (CALLBACK *RzxMidiOutCb)(HMIDIOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);
typedef MMRESULT (WINAPI *RzxInOpenFn)(LPHMIDIIN, UINT, DWORD_PTR, DWORD_PTR, DWORD);
typedef MMRESULT (WINAPI *RzxOutOpenFn)(LPHMIDIOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD);
typedef MMRESULT (WINAPI *RzxInCloseFn)(HMIDIIN);
typedef MMRESULT (WINAPI *RzxOutCloseFn)(HMIDIOUT);
static RzxInOpenFn g_real_midi_open;
static RzxOutOpenFn g_real_out_open;
static RzxInCloseFn g_real_in_close;
static RzxOutCloseFn g_real_out_close;
static RzxMidiCb volatile g_rb_midi_cb;
static RzxMidiOutCb g_rb_out_cb;
static HMIDIIN g_rb_midi_in;
static DWORD_PTR g_rb_midi_inst;

static volatile DWORD g_stamp, g_stamp_tick;   /* last real message: its time stamp, and ours */

/* Either SHIFT + a channel's TRIM / HI / MID / LOW work the stems of that deck: the
 * knob is kept from rekordbox's mixer and sent on as the stem control the
 * installer maps (PART ISOLATOR B? 4D..4F, ACTIVE PART BASS B? 4A). After SHIFT
 * is let go the mixer ignores the knob until it is back where it was, so
 * nothing jumps. Returns 1 to keep the message from rekordbox. */
static int rzx_stem_filter(RzxMidiCb cb, HMIDIIN h, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    static int msb[4][4], grabbed[4][4], last[4][4];
    static int eq[4][4] = {{64, 64, 64, 64}, {64, 64, 64, 64}, {64, 64, 64, 64}, {64, 64, 64, 64}};
    unsigned status = p1 & 0xFF, d1 = (p1 >> 8) & 0x7F, d2 = (p1 >> 16) & 0x7F;
    unsigned deck = status & 3, num = d1 & ~0x20u;
    int fine = (d1 & 0x20) != 0;
    if ((status & 0xFC) == 0x90 && d1 == 0x3F) {                 /* SHIFT */
        InterlockedExchange(&g_shift[deck], d2 ? (LONG)(GetTickCount() | 1) : 0);
        return 0;
    }
    if ((status & 0xFC) != 0xB0) return 0;
    int k = num == 0x04 ? 0 : num == 0x07 ? 1 : num == 0x0B ? 2 : num == 0x0F ? 3 : -1;
    if (k < 0) return 0;
    if (!fine) msb[deck][k] = (int)d2;
    if (g_stems_on && (k || !g_stems3) && (g_shift[0] | g_shift[1] | g_shift[2] | g_shift[3])) {   /* either SHIFT, any channel */
        grabbed[deck][k] = 1;
        InterlockedExchange(&g_stem_moved[deck], (LONG)(GetTickCount() | 1));
        InterlockedExchange(&g_stem_ramp[deck][k], 0);
        /* a stem goes from 0 to 100%: full at the knob's middle, no boost beyond it */
        int level = msb[deck][k] << 7 | (fine ? (int)d2 : 0);
        if (level > 8192) level = 8192;
        InterlockedExchange(&g_stem_level[deck][k], level);
        if (!fine) last[deck][k] = (int)d2;
        if (k) {
            cb(h, MIM_DATA, inst, status | (0x4Cu + k) << 8 | (unsigned)(level >> 7) << 16, p2);
            cb(h, MIM_DATA, inst, status | (0x6Cu + k) << 8 | (unsigned)(level & 127) << 16, p2);
        } else if (!fine && (g_bass_off[deck] ? d2 > 72 : d2 < 56)) {   /* a switch, with some slack */
            InterlockedExchange(&g_bass_off[deck], !g_bass_off[deck]);
            cb(h, MIM_DATA, inst, status | 0x4A << 8 | 0x7Fu << 16, p2);
            cb(h, MIM_DATA, inst, status | 0x4A << 8, p2);
        }
        return 1;
    }
    if (grabbed[deck][k]) {
        if (fine) return 1;
        int was = last[deck][k] - eq[deck][k], now = (int)d2 - eq[deck][k];
        last[deck][k] = (int)d2;
        if (abs(now) > 2 && was * now > 0) return 1;
        grabbed[deck][k] = 0;
    }
    if (!fine) eq[deck][k] = (int)d2;
    return 0;
}

static void CALLBACK rzx_in_tap(HMIDIIN h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    if (msg == MIM_DATA) {
        g_stamp = (DWORD)p2;
        g_stamp_tick = GetTickCount();
        rzx_midi_short(p1);
    }
    if (msg == MIM_LONGDATA) {
        MIDIHDR *hdr = (MIDIHDR *)p1;
        if (hdr->dwBytesRecorded > 0) rzx_midi_q_push((const uint8_t *)hdr->lpData, (int)hdr->dwBytesRecorded);
    }
    RzxMidiCb cb = g_rb_midi_cb;
    if (cb && !(msg == MIM_DATA && rzx_stem_filter(cb, h, inst, p1, p2))) cb(h, msg, inst, p1, p2);
}

static void CALLBACK rzx_out_tap(HMIDIOUT h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    if (msg == MOM_DONE && ((MIDIHDR *)p1)->dwUser == RZX_OURS) return;    /* not rekordbox's buffer */
    if (g_rb_out_cb) g_rb_out_cb(h, msg, inst, p1, p2);
}

static MMRESULT WINAPI rzx_hook_midi_open(LPHMIDIIN ph, UINT id, DWORD_PTR cb, DWORD_PTR inst, DWORD flags) {
    MIDIINCAPSA caps;
    int ours = ph && (flags & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION &&
               midiInGetDevCapsA(id, &caps, sizeof(caps)) == MMSYSERR_NOERROR && strstr(caps.szPname, "DDJ-RZX");
    if (!ours) return g_real_midi_open(ph, id, cb, inst, flags);
    g_rb_midi_cb = (RzxMidiCb)cb;
    MMRESULT r = g_real_midi_open(ph, id, (DWORD_PTR)rzx_in_tap, inst, flags);
    if (r == MMSYSERR_NOERROR) { g_rb_midi_in = *ph; g_rb_midi_inst = inst; }
    else g_rb_midi_cb = NULL;
    rzx_log("midi: rekordbox opened the controller input, result %u", r);
    return r;
}

static MMRESULT WINAPI rzx_hook_out_open(LPHMIDIOUT ph, UINT id, DWORD_PTR cb, DWORD_PTR inst, DWORD flags) {
    MIDIOUTCAPSA caps;
    int ours = ph && midiOutGetDevCapsA(id, &caps, sizeof(caps)) == MMSYSERR_NOERROR && strstr(caps.szPname, "DDJ-RZX");
    if (ours && (flags & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        g_rb_out_cb = (RzxMidiOutCb)cb;
        cb = (DWORD_PTR)rzx_out_tap;
    }
    MMRESULT r = g_real_out_open(ph, id, cb, inst, flags);
    if (ours) {
        if (r == MMSYSERR_NOERROR) g_midi_out = *ph;
        rzx_log("midi: rekordbox opened the controller output, result %u", r);
    }
    return r;
}

static MMRESULT WINAPI rzx_hook_in_close(HMIDIIN h) {
    if (h == g_rb_midi_in) g_rb_midi_in = NULL;       /* stop sending taps to it */
    MMRESULT r = g_real_in_close(h);
    if (!g_rb_midi_in) g_rb_midi_cb = NULL;
    return r;
}

static MMRESULT WINAPI rzx_hook_out_close(HMIDIOUT h) {
    if (h == g_midi_out) g_midi_out = NULL;
    return g_real_out_close(h);
}

/* Points one of rekordbox.exe's imports somewhere else. */
static void rzx_patch_import(const char *dll, const char *name, void *to, void **real) {
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress); dir->Size && d->Name; d++) {
        if (_stricmp((char *)(base + d->Name), dll) || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *slots = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, name)) continue;
            DWORD old;
            if (!VirtualProtect(&slots->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) return;
            *real = (void *)(uintptr_t)slots->u1.Function;
            slots->u1.Function = (uintptr_t)to;
            VirtualProtect(&slots->u1.Function, sizeof(void *), old, &old);
            return;
        }
    }
}

/* Beat FX ON lights, unit x slot: 0 = not told yet, 1 = on, 2 = off. */
/* CFX1On..CFX6On: SPACE, DUB ECHO, CRUSH, SWEEP, PITCH, FILTER (channel 7) */
static const unsigned char RZX_CFX_NOTE[6] = {0x00, 0x01, 0x02, 0x03, 0x24, 0x25};
static volatile LONG g_beatfx[2][3];

/* rekordbox lights the controller's VINYL buttons itself (note 0x3A, channel =
 * deck): the only place vinyl mode shows. */
static MMRESULT (WINAPI *g_real_out_short)(HMIDIOUT, DWORD);
static MMRESULT WINAPI rzx_hook_out_short(HMIDIOUT h, DWORD msg) {
    if (h == g_midi_out && (msg & 0xFC) == 0x90 && ((msg >> 8) & 0x7F) == 0x3A)
        InterlockedExchange(&g_vinyl[msg & 3], (msg >> 16 & 0x7F) ? 1 : 2);
    unsigned note = (msg >> 8) & 0x7F;
    if (h == g_midi_out && (msg & 0xFE) == 0x94 && note >= 0x47 && note <= 0x49)
        InterlockedExchange(&g_beatfx[msg & 1][note - 0x47], (msg >> 16 & 0x7F) ? 1 : 2);
    if (h == g_midi_out && (msg & 0xFC) == 0xB0 && note == 0x4A)     /* BASS part lit = playing */
        InterlockedExchange(&g_bass_off[msg & 3], (msg >> 16 & 0x7F) ? 0 : 1);
    for (int k = 0; h == g_midi_out && (msg & 0xFF) == 0x96 && k < 6; k++)
        if (note == RZX_CFX_NOTE[k]) {
            InterlockedExchange(&g_cfx[k], (msg >> 16 & 0x7F) ? 1 : 0);
            if (msg >> 16 & 0x7F) InterlockedExchange(&g_cfx_last, k);
        }
    return g_real_out_short(h, msg);
}

static void rzx_hook_midi(void) {
    InitializeCriticalSection(&g_midi_q_lock);
    rzx_patch_import("kernel32.dll", "CreateFileW", (void *)rzx_hook_create_file, (void **)&g_real_create_file);
    rzx_patch_import("winmm.dll", "midiInOpen", (void *)rzx_hook_midi_open, (void **)&g_real_midi_open);
    rzx_patch_import("winmm.dll", "midiOutOpen", (void *)rzx_hook_out_open, (void **)&g_real_out_open);
    rzx_patch_import("winmm.dll", "midiOutShortMsg", (void *)rzx_hook_out_short, (void **)&g_real_out_short);
    rzx_patch_import("winmm.dll", "midiInClose", (void *)rzx_hook_in_close, (void **)&g_real_in_close);
    rzx_patch_import("winmm.dll", "midiOutClose", (void *)rzx_hook_out_close, (void **)&g_real_out_close);
}

static void rzx_to_rekordbox(unsigned status, unsigned data1, unsigned data2) {
    RzxMidiCb cb = g_rb_midi_cb;
    if (cb) cb(g_rb_midi_in, MIM_DATA, g_rb_midi_inst, status | data1 << 8 | data2 << 16, g_stamp + (GetTickCount() - g_stamp_tick));
}

/* a stem level set from the screen */
static void rzx_stem_set(int deck, int k, int v) {
    v = v < 0 ? 0 : v > 8192 ? 8192 : v;
    InterlockedExchange(&g_stem_level[deck][k], v);
    rzx_to_rekordbox(0xB0 + deck, 0x4C + k, v >> 7);
    rzx_to_rekordbox(0xB0 + deck, 0x6C + k, v & 127);
}

/* RESET and FADE: move a level back to the middle, at once or over g_stem_ramp_ms */
static void rzx_stem_ramps(void) {
    static int from[4][4];
    static DWORD seen[4][4], sent[4][4];
    if (!g_rb_midi_cb) return;
    for (int deck = 0; deck < 4; deck++)
        for (int k = 1; k < 4; k++) {
            DWORD began = (DWORD)g_stem_ramp[deck][k], now = GetTickCount();
            if (!began) continue;
            if (began != seen[deck][k]) { seen[deck][k] = began; from[deck][k] = g_stem_level[deck][k]; sent[deck][k] = 0; }
            DWORD ms = (DWORD)g_stem_ramp_ms[deck][k], gone = now - began;
            if (now - sent[deck][k] < 30 && gone < ms) continue;
            sent[deck][k] = now;
            if (gone >= ms) {
                rzx_stem_set(deck, k, ms ? 8192 : 0);      /* 0 ms = cut */
                InterlockedCompareExchange(&g_stem_ramp[deck][k], 0, (LONG)began);
            } else
                rzx_stem_set(deck, k, from[deck][k] + (int)((8192 - from[deck][k]) * (double)gone / ms));
        }
}

/* The depth knob does nothing on a unit that is off. While a finger is on
 * COMBO FX, press the unit's first ON button if all three are known to be off,
 * and press it again on lifting. The buttons toggle, so never on a guess. */
static void rzx_beatfx_hold(int side, int want) {
    static int ours[2];
    static DWORD at[2];
    if (want && !ours[side]) {
        for (int k = 0; k < 3; k++)
            if (g_beatfx[side][k] != 2) return;
        ours[side] = 1;
        at[side] = GetTickCount();
    } else if (!want && ours[side]) {
        ours[side] = 0;
        /* switched off by hand meanwhile (the light may lag our own press) */
        if (g_beatfx[side][0] == 2 && GetTickCount() - at[side] > 300) return;
    } else return;
    rzx_to_rekordbox(0x94 + side, 0x47, 0x7F);
    rzx_to_rekordbox(0x94 + side, 0x47, 0);
    rzx_log("beat fx %d: %s for the touch pad", side + 1, want ? "on" : "off");
}

/* Touching a pad puts the colour FX bar in Single mode, as rekordbox 6 does,
 * switches a Sound Color FX on if none is, and off again when no pad wants it
 * any more (HOLD keeps it). */
static void rzx_cfx_touch(int side, int want) {
    static int wants, ours;               /* sides asking; effect + 1 we switched on */
    static DWORD at;
    int before = wants, k;
    wants = want ? wants | 1 << side : wants & ~(1 << side);
    if (wants && !before) {
        if (g_cfx_panel && rzx_cfx_multi()) rzx_cfx_click(1);
        for (k = 0; k < 6; k++)
            if (g_cfx[k]) return;
        if (ours) return;
        k = (int)g_cfx_last;
        ours = k + 1;
        at = GetTickCount();
    } else if (!wants && before && ours) {
        k = ours - 1;
        ours = 0;
        /* changed by hand meanwhile (the lamp may lag our own press) */
        if (!g_cfx[k] && GetTickCount() - at > 300) return;
    } else return;
    rzx_to_rekordbox(0x96, RZX_CFX_NOTE[k], 0x7F);
    rzx_to_rekordbox(0x96, RZX_CFX_NOTE[k], 0);
}

/* The SINGLE and MULTI buttons' own lamps show the mode, as with rekordbox 6.
 * rekordbox 7 sends nothing for them. */
static void rzx_cfx_lamps(void) {
    static DWORD at;
    static int was = -1;
    static DWORD sent;
    if (!g_cfx_panel || !g_midi_out || GetTickCount() - at < 200) return;
    at = GetTickCount();
    int multi = rzx_cfx_multi();
    if (multi == was && at - sent < 3000) return;
    was = multi;
    sent = at;
    midiOutShortMsg(g_midi_out, 0x96 | 0x76 << 8 | (multi ? 0 : 0x7F) << 16);
    midiOutShortMsg(g_midi_out, 0x96 | 0x77 << 8 | (multi ? 0x7F : 0) << 16);
}

/* COMBO FX (note 0x77) and SAMPLER REPEAT (0x78) light while their pad is on
 * that side's screen; a side's buttons answer on both of its decks' channels. */
static void rzx_view_lamps(void) {
    static int was[2] = {-1, -1};
    static DWORD sent[2];
    if (!g_midi_out) return;
    for (int side = 0; side < 2; side++) {
        int view = (int)g_sview[side];
        if (view == was[side] && GetTickCount() - sent[side] < 3000) continue;
        was[side] = view;
        sent[side] = GetTickCount();
        for (int deck = side; deck < 4; deck += 2)
            for (int k = 0; k < 2; k++)
                midiOutShortMsg(g_midi_out, (0x90 | deck) | (0x77 + k) << 8 | (view == 3 + k ? 0x7F : 0) << 16);
    }
}

/* Called from the deck loop, every few milliseconds, after the decks are read. */
static void rzx_search_step(void) {
    static struct {
        int zone, held, value;            /* held: deck + 1 the needle is down on */
        LONG x0;
        double start;
        DWORD landed, sent_at;
    } s[2];
    static DWORD sent_at;
    rzx_pick_step();
    rzx_pick_release_step();
    rzx_cfx_lamps();
    rzx_view_lamps();
    rzx_stem_ramps();
    LONG mode = InterlockedExchange(&g_cfx_mode, 0);
    if (mode) {                  /* the same button again closes its screen */
        InterlockedExchange(&g_cfxmenu, g_cfxmenu == mode ? 0 : mode);
        InterlockedExchange(&g_cfxpick, 0);
    }
    if (mode) rzx_cfx_click(mode == 1 ? 1 : 0);          /* "." is single, "..." multi */
    if (g_send_out != g_send_in && GetTickCount() - sent_at >= 25) {   /* tapped commands */
        DWORD msg = g_send[g_send_out++ & 255];
        sent_at = GetTickCount();
        if (g_rb_midi_cb) g_rb_midi_cb(g_rb_midi_in, MIM_DATA, g_rb_midi_inst, msg, sent_at);
        rzx_log("sent %02X %02X %02X%s", msg & 255, msg >> 8 & 255, msg >> 16 & 255, g_rb_midi_cb ? "" : " (no rekordbox MIDI)");
    }
    static int enabled = -1;
    static DWORD checked;
    if (enabled < 0 || GetTickCount() - checked > 2000) {
        int now = rzx_setting("needle_search", 1) != 0;
        if (now != (enabled > 0)) rzx_log("touch search: %s", now ? "on" : "off");
        enabled = now;
        checked = GetTickCount();
    }
    for (int side = 0; side < 2; side++) {
        int screen = side * 2, deck = (int)g_side_deck[side];
        int x = (int)g_touch_x[screen], y = (int)g_touch_y[screen];
        int dual = g_sview[side] == 1 && g_info2[side];     /* two decks stacked: which half? */
        if (dual) deck ^= y < 240 ? 2 : 0;
        const RzxDeck *d = &g_decks[deck];
        double length = d->wave_n / 150.0;
        int down = g_touch_down[screen] && g_touch_fresh[screen];

        static int was[2];                  /* deck + 1 whose knobs the pad has moved */
        static int was_combo[2];
        static DWORD released_at[2];
        /* RELEASE FX ends a held effect. Wait a moment for rekordbox's lamps. */
        if (InterlockedExchange(&g_release_used[side], 0)) released_at[side] = GetTickCount() | 1;
        int released = released_at[side] && GetTickCount() - released_at[side] > 300;
        if (released) {
            released_at[side] = 0;
            InterlockedExchange(&g_xy_hold[side], 0);
        }
        /* HOLD keeps the effect on and both knobs where the finger left them,
         * also when another view is shown meanwhile */
        int keep = g_xy_hold[side] && !released;
        int xy = down && g_sview[side] >= 3;
        /* (after RELEASE FX the lamps may already say off; only press if they say on) */
        if (!released || g_beatfx[side][0] == 1)
            rzx_beatfx_hold(side, g_rb_midi_cb && ((xy && g_sview[side] == 3) || (keep && was[side] && was_combo[side])));
        if (!xy && !keep && was[side] && g_rb_midi_cb) {      /* put the knobs back */
            LONG color = g_knob_color[was[side] - 1], depth = g_knob_depth[side];
            rzx_to_rekordbox(0xB6, 0x17 + was[side] - 1, color >> 7);
            rzx_to_rekordbox(0xB6, 0x37 + was[side] - 1, color & 127);
            if (was_combo[side]) {
                rzx_to_rekordbox(0xB4 + side, 0x02, depth >> 7);
                rzx_to_rekordbox(0xB4 + side, 0x22, depth & 127);
            }
            was[side] = 0;
        }
        rzx_cfx_touch(side, g_rb_midi_cb && (xy || (keep && was[side])));
        if (!xy) g_xy_on[side] = 0;
        /* stem bars follow the finger, from the bar it landed on */
        static int bar[2];                              /* HI, MID, LOW = 1..3; -1 elsewhere */
        if (!down) bar[side] = 0;
        else if (ui_stems_deck(side) >= 0 && y < 272) {
            int sd = ui_stems_deck(side);
            if (!bar[side]) {
                int k = y >= 44 ? (y - 44) / 56 : 0;
                bar[side] = k >= 1 && k <= 3 && x >= 196 && x < 574 ? k : -1;
            }
            if (bar[side] > 0 && g_rb_midi_cb) {
                static DWORD at[2];
                int v = (x - 210) * 8192 / 350;
                if (x > 552) v = 8192;                     /* the ends catch */
                if (x < 218) v = 0;
                v = v < 0 ? 0 : v > 8192 ? 8192 : v;
                if (v != g_stem_level[sd][bar[side]] && GetTickCount() - at[side] >= 30) {
                    at[side] = GetTickCount();
                    InterlockedExchange(&g_stem_ramp[sd][bar[side]], 0);
                    rzx_stem_set(sd, bar[side], v);
                }
            }
            continue;
        }

        if (g_sview[side] >= 3) {                       /* X/Y screen: two controls follow the finger */
            static DWORD xy_at[2];
            if (down && GetTickCount() - xy_at[side] >= 30) {
                int vx = x * 16383 / 799, vy = (479 - y) * 16383 / 479;
                vx = vx < 0 ? 0 : vx > 16383 ? 16383 : vx;
                vy = vy < 0 ? 0 : vy > 16383 ? 16383 : vy;
                static int logged[2];
                if (!logged[side]++) rzx_log("xy touch: screen %d deck %d view %d, cb=%s", screen, deck,
                                              g_sview[side], g_rb_midi_cb ? "set" : "NULL (nothing will happen)");
                if (g_rb_midi_cb) {
                    if (g_sview[side] == 3) {      /* COMBO FX only: SAMPLER REPEAT's X is beats */
                        rzx_to_rekordbox(0xB4 + side, 0x02, vx >> 7);
                        rzx_to_rekordbox(0xB4 + side, 0x22, vx & 127);
                    }
                    rzx_to_rekordbox(0xB6, 0x17 + deck, vy >> 7);
                    rzx_to_rekordbox(0xB6, 0x37 + deck, vy & 127);
                }
                xy_at[side] = GetTickCount();
                was[side] = deck + 1;
                was_combo[side] = g_sview[side] == 3;
            }
            if (down) { g_xy_x[side] = x; g_xy_y[side] = y; }
            g_xy_on[side] = down;
            continue;
        }

        if (!enabled) continue;         /* needle search only, from here down */

        if (!down) {
            if (s[side].held) {
                rzx_to_rekordbox(0x9C + s[side].held - 1, 0x5B, 0);
                rzx_log("needle search: lifted, deck %d at %.2f s (asked %.2f s)", s[side].held, d->pos,
                        s[side].value / 16383.0 * length);
                s[side].held = 0;
            }
            s[side].landed = 0;
            s[side].zone = 0;
            continue;
        }
        /* X and Y come as separate messages: give both time to arrive */
        if (!s[side].landed) s[side].landed = GetTickCount() | 1;
        if (GetTickCount() - s[side].landed < 40 || !d->loaded || length <= 0) continue;

        if (!s[side].zone) {                            /* finger just landed */
            s[side].x0 = x;
            s[side].start = d->pos;
            s[side].value = -1;
            int top = dual ? (y < 240 ? 28 : 262) : 278;
            s[side].zone = !g_fxlist[side] && y >= top + 70 && y < top + 190 && x >= 98 && x < 716 ? 2 : 3;   /* overview, other */
            rzx_log("needle search: finger on screen %d at %d,%d", screen, x, y);
        }
        double target;
        if (s[side].zone == 2) target = (x - 98) / 612.0 * length;
        else if (s[side].zone == 3 && (s[side].held || abs(x - (int)s[side].x0) > 6))
            target = s[side].start - (x - s[side].x0) * RZX_ZOOM[g_zoom] / 150.0;      /* drag the waveform */
        else continue;

        int value = (int)(target / length * 16383 + 0.5);
        value = value < 0 ? 0 : value > 16383 ? 16383 : value;
        if (!g_rb_midi_cb || value == s[side].value || GetTickCount() - s[side].sent_at < 30) continue;
        if (!s[side].held) {
            s[side].held = deck + 1;
            rzx_to_rekordbox(0x9C + deck, 0x5B, 0x7F);
        }
        s[side].value = value;
        s[side].sent_at = GetTickCount();
        rzx_to_rekordbox(0xBC + s[side].held - 1, 0x5B, value >> 7);
        rzx_to_rekordbox(0xBC + s[side].held - 1, 0x7B, value & 127);
    }
}
