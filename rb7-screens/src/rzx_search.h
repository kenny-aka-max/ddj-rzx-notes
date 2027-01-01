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

/* SHIFT + a Beat FX unit's three knobs: VOCAL, INST and DRUMS of the deck that
 * side is on, 0 to 100% up to the knob's middle, as the EQ knobs. Without SHIFT the knob is then
 * ignored until it is back where it was, as below. Returns 1 to keep the message
 * from rekordbox. */
static int rzx_stem_fx_knob(RzxMidiCb cb, HMIDIIN h, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    static int msb[2][3], grabbed[2][3], last[2][3];
    static int at[2][3] = {{-1, -1, -1}, {-1, -1, -1}};        /* where rekordbox has it */
    unsigned status = p1 & 0xFF, d1 = (p1 >> 8) & 0x7F, d2 = (p1 >> 16) & 0x7F;
    unsigned side = status & 1, num = d1 & ~0x20u, plain = num & ~0x10u;
    int fine = (d1 & 0x20) != 0;
    if (plain != 0x02 && plain != 0x04 && plain != 0x06) return 0;
    int n = (int)plain / 2 - 1, k = n + 1;
    int shift = num != plain || g_shift[0] || g_shift[1] || g_shift[2] || g_shift[3];
    if (!fine) msb[side][n] = (int)d2;
    if (g_stems_on && !g_opt[OPT_FXKNOB_OFF] && shift) {
        int deck = (int)g_side_deck[side];
        /* these knobs rest a little short of the middle, so full is reached from 93% */
        int level = (msb[side][n] << 7 | (fine ? (int)d2 : 0)) * 8192 / 7620;
        if (level > 8192) level = 8192;
        grabbed[side][n] = 1;
        if (!fine) last[side][n] = (int)d2;
        InterlockedExchange(&g_stem_moved[deck], (LONG)(GetTickCount() | 1));
        InterlockedExchange(&g_stem_ramp[deck][k], 0);
        InterlockedExchange(&g_stem_level[deck][k], level);
        cb(h, MIM_DATA, inst, (0xB0 + deck) | (0x4Cu + k) << 8 | (unsigned)(level >> 7) << 16, p2);
        cb(h, MIM_DATA, inst, (0xB0 + deck) | (0x6Cu + k) << 8 | (unsigned)(level & 127) << 16, p2);
        return 1;
    }
    if (grabbed[side][n]) {
        if (fine) return 1;
        if (at[side][n] >= 0) {
            int was = last[side][n] - at[side][n], now = (int)d2 - at[side][n];
            last[side][n] = (int)d2;
            if (abs(now) > 2 && was * now > 0) return 1;
        }
        grabbed[side][n] = 0;
    }
    if (!fine) at[side][n] = (int)d2;
    return 0;
}

/* SHIFT + a unit's ON button 1..3 (rekordbox's FX SELECT, taken from it here):
 * VOCAL, INST or DRUMS of that side's deck off, or back to full. */
static int rzx_stem_button(RzxMidiCb cb, HMIDIIN h, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    static int ours[2][3];
    unsigned side = p1 & 1, n = ((p1 >> 8) & 0x7F) - 0x63, d2 = (p1 >> 16) & 0x7F;
    if (n > 2) return 0;
    if ((p1 & 0xF0) != 0x90 || !d2) {               /* let go: ours if the press was */
        int was = ours[side][n];
        ours[side][n] = 0;
        return was;
    }
    if (!g_stems_on || g_opt[OPT_FXON_OFF]) return 0;
    int deck = (int)g_side_deck[side], k = (int)n + 1;
    int level = g_stem_level[deck][k] < 200 ? 8192 : 0;      /* any sound: off */
    ours[side][n] = 1;
    InterlockedExchange(&g_stem_moved[deck], (LONG)(GetTickCount() | 1));
    InterlockedExchange(&g_stem_ramp[deck][k], 0);
    InterlockedExchange(&g_stem_level[deck][k], level);
    cb(h, MIM_DATA, inst, (0xB0 + deck) | (0x4Cu + k) << 8 | (unsigned)(level >> 7) << 16, p2);
    cb(h, MIM_DATA, inst, (0xB0 + deck) | (0x6Cu + k) << 8 | (unsigned)(level & 127) << 16, p2);
    return 1;
}

/* SHIFT + the RELEASE FX lever brings back the stems of the deck that side is on, while
 * any is turned down: they rise for as long as it is held, faster the further
 * it is pulled, and stay where they got to when it is let go; all the way down
 * is at once. rekordbox does not see that pull, so no release effect plays.
 * Without SHIFT, or with all stems up,
 * the lever is rekordbox's as usual. */
static volatile LONG g_lever[2], g_lever_deck[2];   /* how far it is held, and for which deck */
static int rzx_stem_lever(DWORD_PTR p1) {
    static int ours[2], theirs[2];
    unsigned side = p1 & 1, d2 = (p1 >> 16) & 0x7F;
    int shift = (p1 & 0x2000) || g_shift[0] || g_shift[1] || g_shift[2] || g_shift[3];   /* B? 38 */
    if (!ours[side]) {
        int d = (int)g_side_deck[side], down = !g_stems3 && g_bass_off[d];
        for (int k = 1; k < 4; k++) down |= g_stem_level[d][k] < 8100;
        if (theirs[side] || !d2 || !shift || g_opt[OPT_LEVER_OFF] || !g_stems_on || !down) { theirs[side] = d2 != 0; return 0; }
        ours[side] = 1;
        InterlockedExchange(&g_lever_deck[side], d);
    }
    InterlockedExchange(&g_lever[side], (LONG)d2);
    if (!d2) ours[side] = 0;
    return 1;
}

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
    if ((status & 0xEE) == 0x84) return rzx_stem_button(cb, h, inst, p1, p2);     /* 84 85 94 95 */
    if (status == 0xB4 || status == 0xB5) {
        if (num == 0x18) return rzx_stem_lever(p1);
        return rzx_stem_fx_knob(cb, h, inst, p1, p2);
    }
    if ((status & 0xFC) != 0xB0) return 0;
    int k = num == 0x04 ? 0 : num == 0x07 ? 1 : num == 0x0B ? 2 : num == 0x0F ? 3 : -1;
    if (k < 0) return 0;
    if (!fine) msb[deck][k] = (int)d2;
    if (g_stems_on && !g_opt[OPT_SHIFT_OFF] && (k || !g_stems3) && (g_shift[0] | g_shift[1] | g_shift[2] | g_shift[3])) {   /* either SHIFT, any channel */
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
static volatile LONG g_stem_lamps_on;          /* the ON lights are showing stems */

/* rekordbox lights the controller's VINYL buttons itself (note 0x3A, channel =
 * deck): the only place vinyl mode shows. */
static MMRESULT (WINAPI *g_real_out_short)(HMIDIOUT, DWORD);
static MMRESULT WINAPI rzx_hook_out_short(HMIDIOUT h, DWORD msg) {
    if (h == g_midi_out && (msg & 0xFC) == 0x90 && ((msg >> 8) & 0x7F) == 0x3A)
        InterlockedExchange(&g_vinyl[msg & 3], (msg >> 16 & 0x7F) ? 1 : 2);
    unsigned note = (msg >> 8) & 0x7F;
    if (h == g_midi_out && (msg & 0xFE) == 0x94 && note >= 0x47 && note <= 0x49)
        InterlockedExchange(&g_beatfx[msg & 1][note - 0x47], (msg >> 16 & 0x7F) ? 1 : 2);
    if (h == g_midi_out && g_stem_lamps_on && (msg & 0xFE) == 0x94 &&
        ((note >= 0x47 && note <= 0x49) || (note >= 0x63 && note <= 0x65))) return MMSYSERR_NOERROR;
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

#define RZX_LEVER_FULL 0x70
/* the rise for a held lever, from the deck loop: 8 s for a stem's whole way at
 * the lightest touch, under 1 s just short of all the way */
static void rzx_stem_lever_step(void) {
    static DWORD last[2];
    for (int side = 0; side < 2; side++) {
        int v = (int)g_lever[side], d = (int)g_lever_deck[side];
        DWORD now = GetTickCount();
        if (v < 6) { last[side] = 0; continue; }
        if (!last[side]) { last[side] = now | 1; continue; }
        DWORD gone = now - last[side];
        int full = v >= RZX_LEVER_FULL;
        if (!full && gone < 30) continue;
        last[side] = now | 1;
        int whole = 8000 - (v - 6) * 7200 / (RZX_LEVER_FULL - 6);
        int step = full ? 8192 : (int)(8192 * (gone > 200 ? 200 : gone) / (DWORD)whole);
        int rose = 0, short_of = 0;
        for (int k = 1; k < 4; k++) {
            int level = (int)g_stem_level[d][k];
            if (level >= 8192) continue;
            InterlockedExchange(&g_stem_ramp[d][k], 0);
            rzx_stem_set(d, k, level + step);
            rose = 1;
            short_of |= level + step < 8192;
        }
        if (!g_stems3 && g_bass_off[d] && !short_of) {     /* BASS is only on or off */
            InterlockedExchange(&g_bass_off[d], 0);
            rzx_to_rekordbox(0xB0 + d, 0x4A, 0x7F);
            rzx_to_rekordbox(0xB0 + d, 0x4A, 0);
            rose = 1;
        }
        if (rose) InterlockedExchange(&g_stem_moved[d], (LONG)(now | 1));
    }
}

/* While SHIFT is held, a unit's ON lights show its three stems: lit = heard.
 * Both the plain and the SHIFT light of each button are set, and rekordbox's
 * own are held back meanwhile (rzx_hook_out_short). */
static void rzx_stem_lamps(void) {
    static int shown[2];                 /* the lights are ours: bits lit, plus 8 */
    static DWORD sent[2];
    if (!g_midi_out) return;
    int shift = g_shift[0] || g_shift[1] || g_shift[2] || g_shift[3];
    int on = shift && g_stems_on && !g_opt[OPT_FXON_OFF];
    InterlockedExchange(&g_stem_lamps_on, on);
    for (int side = 0; side < 2; side++) {
        int deck = (int)g_side_deck[side], want = 0;
        if (on) {
            want = 8;
            for (int n = 0; n < 3; n++) want |= (g_stem_level[deck][n + 1] >= 200) << n;
        }
        if (!on && !shown[side]) continue;
        if (on && want == shown[side] && GetTickCount() - sent[side] < 100) continue;
        for (int n = 0; n < 3; n++) {
            int plain = on ? want >> n & 1 : g_beatfx[side][n] == 1;
            midiOutShortMsg(g_midi_out, (0x94 + side) | (0x47 + n) << 8 | (plain ? 0x7F : 0) << 16);
            midiOutShortMsg(g_midi_out, (0x94 + side) | (0x63 + n) << 8 | (on && plain ? 0x7F : 0) << 16);
        }
        shown[side] = want;
        sent[side] = GetTickCount();
    }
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
        int lit = 0;                            /* rekordbox sends no lamp: ask its button */
        if (rzx_cfx_onoff(g_fx_reader, -1, &lit) && lit) return;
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

/* How many beats into its track the deck is, or -1 without a grid. */
static double rzx_beat_at(const RzxDeck *d) {
    if (!d->loaded || d->grid_n < 2) return -1;
    double now = d->pos * 1000;
    int lo = 0, hi = d->grid_n - 2;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (rzx_be32(d->grid + 8 * (size_t)m + 4) <= now) lo = m;
        else hi = m - 1;
    }
    double a = rzx_be32(d->grid + 8 * (size_t)lo + 4), b = rzx_be32(d->grid + 8 * (size_t)lo + 12);
    return b > a ? lo + (now - a) / (b - a) : -1;
}

/* SAMPLER REPEAT: rekordbox has no control for it, so the sampler pad last used
 * is pressed again every so many beats while the finger (or HOLD) is on. Timed
 * to the deck's beat grid while it plays, otherwise to its tempo. */
static void rzx_repeat_step(int side, int on, int deck) {
    static const double LEN[8] = {1.0 / 128, 1.0 / 64, 1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1};
    static struct { int down, deck, pad, k; long long step; DWORD since, moved; double pos; } r[2];
    if (!on) {
        if (r[side].down) rzx_to_rekordbox(0x97 + r[side].deck, 0x30 + r[side].pad, 0);
        r[side].down = 0;
        r[side].since = 0;
        return;
    }
    const RzxDeck *d = &g_decks[deck];
    DWORD now = GetTickCount();
    int k = g_xy_x[side] / 100;
    k = k < 0 ? 0 : k > 7 ? 7 : k;
    if (d->pos != r[side].pos) { r[side].pos = d->pos; r[side].moved = now; }
    double beats = now - r[side].moved < 150 ? rzx_beat_at(d) : -1;
    int fresh = !r[side].since || r[side].k != k;
    if (fresh) { r[side].since = now | 1; r[side].k = k; }
    if (beats < 0) beats = (now - r[side].since) * (d->bpm > 40 ? d->bpm : 120) / 60000.0;
    long long step = (long long)floor(beats / LEN[k]);
    if (!fresh && step == r[side].step) return;
    r[side].step = step;
    if (r[side].down) rzx_to_rekordbox(0x97 + r[side].deck, 0x30 + r[side].pad, 0);
    r[side].deck = deck;
    r[side].pad = (int)g_last_sample[deck];
    r[side].down = 1;
    rzx_to_rekordbox(0x97 + deck, 0x30 + r[side].pad, 0x7F);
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
    static DWORD cfx_at;                 /* the CDJ middle screen's Color FX panel */
    if (rzx_cfx_panel_on() && g_cfx_panel && GetTickCount() - cfx_at > 500) {
        cfx_at = GetTickCount();
        rzx_read_cfx(g_fx_reader);
    }
    static DWORD menu_at;                /* what the open setting screen highlights */
    if (g_cfxmenu && g_cfx_panel && GetTickCount() - menu_at > 200) {
        static const char *const NAME[6] = {"SPACE", "DUB ECHO", "CRUSH", "SWEEP", "PITCH", "FILTER"};
        menu_at = GetTickCount();
        rzx_read_cfx(g_fx_reader);
        int on = 0;
        char name[16] = "";
        uintptr_t button = rzx_cfx_onoff(g_fx_reader, -1, &on);
        if (button) rzx_str(g_fx_reader, rzx_q(g_fx_reader, button + 0x198), name, sizeof(name));
        for (int k = 0; k < 6; k++)
            if (!strcmp(name, NAME[k])) InterlockedExchange(&g_cfx_single, k + 1);
    }
    InterlockedExchange(&g_cfx_is_multi, g_cfx_panel && g_cfxm.nitem && rzx_cfx_multi());
    rzx_stem_ramps();
    rzx_stem_lever_step();
    rzx_stem_lamps();
    LONG mode = InterlockedExchange(&g_cfx_mode, 0);
    if (mode) {          /* one press opens its menu, or two quick ones (a setting); one more closes it */
        static LONG before;
        static DWORD before_at;
        DWORD now = GetTickCount();
        int open = !g_opt[OPT_CFX_TWICE] ? g_cfxmenu != mode : !g_cfxmenu && mode == before && now - before_at < 500;
        InterlockedExchange(&g_cfxmenu, open ? mode : 0);
        InterlockedExchange(&g_cfxpick, 0);
        before = mode;
        before_at = now;
    }
    if (mode) rzx_cfx_click(mode == 1 ? 1 : 0);          /* "." is single, "..." multi */
    /* with the mode there, switch its effects on, so the knobs do something */
    static DWORD enable_at;
    static LONG asked;
    if (mode) { asked = mode; enable_at = (GetTickCount() + 300) | 1; }
    if (enable_at && (LONG)(GetTickCount() - enable_at) >= 0) { enable_at = 0; rzx_post(18, asked != 1); }
    /* A Single effect picked on a screen: what its button would send, the same
     * to the controller so that its button flashes, then make sure it is on. */
    static DWORD pick_at;
    LONG want = InterlockedExchange(&g_cfx_want, 0);
    if (want) {
        for (int k = 0; g_midi_out && k < 6; k++)
            midiOutShortMsg(g_midi_out, 0x96 | RZX_CFX_NOTE[k] << 8 | (k == want - 1 ? 0x7F : 0) << 16);
        rzx_press(0x96, RZX_CFX_NOTE[want - 1]);
        pick_at = (GetTickCount() + 400) | 1;
    }
    if (pick_at && (LONG)(GetTickCount() - pick_at) >= 0) {
        pick_at = 0;
        if (!rzx_cfx_multi()) rzx_post(18, 0);
    }
    if (g_send_out != g_send_in && GetTickCount() - sent_at >= 25) {   /* tapped commands */
        DWORD msg = g_send[g_send_out++ & 255];
        sent_at = GetTickCount();
        if (g_rb_midi_cb) g_rb_midi_cb(g_rb_midi_in, MIM_DATA, g_rb_midi_inst, msg, sent_at);
        rzx_log("sent %02X %02X %02X%s", msg & 255, msg >> 8 & 255, msg >> 16 & 255, g_rb_midi_cb ? "" : " (no rekordbox MIDI)");
    }
    static int enabled = -1;
    static DWORD checked;
    if (enabled < 0 || GetTickCount() - checked > 2000) {
        int now = rzx_setting("needle_search", 1) != 0 && !g_opt[OPT_NEEDLE_OFF];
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
        int repeating = g_rb_midi_cb && ((xy && g_sview[side] == 4) || (keep && was[side] && !was_combo[side]));
        if (xy && g_sview[side] == 4) g_xy_x[side] = x;          /* the length under the finger, at once */
        rzx_repeat_step(side, repeating, xy ? deck : was[side] - 1);
        /* stem bars follow the finger, from the bar it landed on */
        static int bar[2];                              /* HI, MID, LOW = 1..3; -1 elsewhere */
        if (!down) bar[side] = 0;
        else if (ui_stems_deck(side) >= 0 && RZX_CDJ_THEME && g_sview[side] == 0) {
            int sd = ui_stems_deck(side), w;
            if (!bar[side]) {
                bar[side] = -1;
                for (int k = 1; y >= 244 && y < 296 && k < 4; k++) {
                    int x0 = cdj_stem_at(k, &w);
                    if (x >= x0 + 54 && x < x0 + w + 4) bar[side] = k;
                }
            }
            if (bar[side] > 0 && g_rb_midi_cb) {
                static DWORD at[2];
                int x0 = cdj_stem_at(bar[side], &w), v = (x - x0 - 58) * 8192 / (w - 66);
                v = v < 0 ? 0 : v > 8192 ? 8192 : v;
                if (v != g_stem_level[sd][bar[side]] && GetTickCount() - at[side] >= 30) {
                    at[side] = GetTickCount();
                    InterlockedExchange(&g_stem_ramp[sd][bar[side]], 0);
                    rzx_stem_set(sd, bar[side], v);
                }
                continue;
            }
        } else if (ui_stems_deck(side) >= 0 && y < 272) {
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
            int cdj = RZX_CDJ_THEME && (g_sview[side] == 0 || (g_sview[side] == 1 && !dual));
            if (RZX_CDJ_THEME && dual) {   /* mirrored halves */
                int over = y < 240 ? 62 : 368, wave = y < 240 ? 118 : 242;
                s[side].zone = y >= over && y < over + 50 && x >= 84 && x < 716 ? 2 : y >= wave && y < wave + 120 ? 3 : 4;
            }
            if (cdj) s[side].zone = !g_fxlist[side] && y >= 370 && x >= 84 && x < 716 ? 2 : g_sview[side] == 0 && y >= 92 + (g_opt[OPT_PHASE] != 2) * 26 && y < (g_menu[side] || ui_stems_deck(side) >= 0 ? 240 : 296) ? 3 : 4;
            rzx_log("needle search: finger on screen %d at %d,%d", screen, x, y);
        }
        double target;
        if (s[side].zone == 2 && RZX_CDJ_THEME && (g_sview[side] == 0 || g_sview[side] == 1)) target = (x - 84) / 632.0 * length;
        else if (s[side].zone == 2) target = (x - 98) / 612.0 * length;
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
