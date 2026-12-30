/* DDJ-RZX MIDI SysEx handshake, keepalive and screen-arming sequence.
 * Ported from the already-proven tools/ddj_rzx_rgb_midi.py (mido/Python)
 * to plain Windows MIDI (winmm), byte-for-byte identical protocol.
 *
 * Per that tool's own docstring: the UDP discovery beacon alone is enough
 * to get the device to ACCEPT the six TCP connections, but NOT enough to
 * get it to actually display anything - a separate SysEx handshake plus a
 * "screen-arming" sequence (message types 0x31-0x34) is required for that.
 * This file adds exactly that, alongside the already-working TCP/UDP side.
 */
#ifndef RZX_MIDI_H
#define RZX_MIDI_H

#include "rzx_opt.h"
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <string.h>
#pragma comment(lib, "winmm.lib")

static const uint8_t RZX_SYSEX_HDR[9] = {0xf0,0x00,0x40,0x05,0x00,0x00,0x00,0x14,0x00};
static const uint8_t RZX_TAIL_CONST[20] = {
    0x0f,0x00,0x0a,0x03,0x04,0x06,0x0b,0x0d,0x0e,0x08,
    0x0d,0x08,0x0e,0x01,0x08,0x04,0x00,0x01,0x0b,0x0c
};

static int rzx_is_simple_type(int t) {
    return t == 0x50 || t == 0x03 || t == 0x31 || t == 0x32 || t == 0x33 || t == 0x34;
}

/* Builds a full F0..F7 SysEx message into out, returns its length. */
static int rzx_sysex_msg(uint8_t *out, int max, int typ, const uint8_t *payload, int plen) {
    int n = 0;
    memcpy(out, RZX_SYSEX_HDR, 9); n = 9;
    if (rzx_is_simple_type(typ)) {
        out[n++] = (uint8_t)typ;
        if (plen > 0) { memcpy(out + n, payload, plen); n += plen; }
    } else {
        out[n++] = (uint8_t)typ;
        out[n++] = (uint8_t)(plen + 2);
        if (plen > 0) { memcpy(out + n, payload, plen); n += plen; }
    }
    out[n++] = 0xf7;
    (void)max;
    return n;
}

static int rzx_sysex_field(uint8_t *out, int tag, const uint8_t *val, int vlen) {
    out[0] = (uint8_t)tag;
    out[1] = (uint8_t)(vlen + 2);
    memcpy(out + 2, val, vlen);
    return vlen + 2;
}

static void rzx_bytes2nib(const uint8_t *b, int blen, uint8_t *out_nibbles) {
    for (int i = 0; i < blen; i++) {
        out_nibbles[i * 2] = (uint8_t)(b[i] >> 4);
        out_nibbles[i * 2 + 1] = (uint8_t)(b[i] & 0xF);
    }
}

static void rzx_pack_nibbles(const uint8_t *nibbles, int nlen, uint8_t *out) {
    for (int i = 0; i < nlen; i += 2) out[i / 2] = (uint8_t)((nibbles[i] << 4) | nibbles[i + 1]);
}

static uint32_t rzx_fnv1a_32(const uint8_t *data, int len) {
    uint32_t h = 0x811C9DC5u;
    for (int i = 0; i < len; i++) { h ^= data[i]; h *= 0x01000193u; }
    return h;
}

/* device_challenge_nibbles must be 8 nibbles (4 packed bytes); resp_nibbles_out gets 8 nibbles. */
static void rzx_compute_handshake_response(const uint8_t *device_challenge_nibbles, uint8_t *resp_nibbles_out) {
    uint8_t p[4];
    rzx_pack_nibbles(device_challenge_nibbles, 8, p);
    static const uint8_t key[4] = {0x68, 0x01, 0x31, 0xFB};
    uint8_t buf[8];
    memcpy(buf, p, 4);
    for (int i = 0; i < 4; i++) buf[4 + i] = (uint8_t)(p[i] ^ key[i]);
    uint32_t h = rzx_fnv1a_32(buf, 8);
    uint8_t hbytes[4] = { (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h };
    rzx_bytes2nib(hbytes, 4, resp_nibbles_out);
}

/* ---- Inbound SysEx queue (filled by the winmm callback) ---- */
#define RZX_MIDI_Q_CAP 64
#define RZX_MIDI_MSG_MAX 256
typedef struct { uint8_t data[RZX_MIDI_MSG_MAX]; int len; } RzxMidiMsg;
static RzxMidiMsg g_midi_q[RZX_MIDI_Q_CAP];
static volatile LONG g_midi_q_head = 0, g_midi_q_tail = 0;
static CRITICAL_SECTION g_midi_q_lock;

static void rzx_midi_q_push(const uint8_t *data, int len) {
    if (len > RZX_MIDI_MSG_MAX) len = RZX_MIDI_MSG_MAX;
    EnterCriticalSection(&g_midi_q_lock);
    int next = (g_midi_q_head + 1) % RZX_MIDI_Q_CAP;
    if (next != g_midi_q_tail) {
        memcpy(g_midi_q[g_midi_q_head].data, data, len);
        g_midi_q[g_midi_q_head].len = len;
        g_midi_q_head = next;
    }
    LeaveCriticalSection(&g_midi_q_lock);
}

static int rzx_midi_q_pop(uint8_t *out, int max) {
    int n = -1;
    EnterCriticalSection(&g_midi_q_lock);
    if (g_midi_q_tail != g_midi_q_head) {
        n = g_midi_q[g_midi_q_tail].len;
        if (n > max) n = max;
        memcpy(out, g_midi_q[g_midi_q_tail].data, n);
        g_midi_q_tail = (g_midi_q_tail + 1) % RZX_MIDI_Q_CAP;
    }
    LeaveCriticalSection(&g_midi_q_lock);
    return n;
}

static HMIDIOUT volatile g_midi_out = NULL;     /* rekordbox's own handle, shared */
#define RZX_OURS ((DWORD_PTR)0x525A5853)        /* marks our SysEx buffers */
/* deck shown on the left / right screen, set by the controller's deck buttons */
#define RZX_HAVE_SIDE_DECK
static volatile LONG g_side_deck[2] = { 0, 1 };
static volatile LONG g_flip_remain[4];   /* time display toggled by a tap or button */
static volatile LONG g_flip_cue[4];      /* auto cue, the same way */
static volatile LONG g_flip_mt[4];       /* master tempo, the same way */
static volatile LONG g_vinyl[4];         /* 0 = not told yet, 1 = vinyl mode, 2 = off */
static volatile LONG g_pads[4];          /* pad mode per deck, 0 = hot cue, in note order */
static volatile LONG g_view;             /* middle screen: bit 0 = four decks, bit 1 = vertical */
/* side screen: 0 pad info, 1 track info, 2 memory cues, 3 combo FX, 4 sampler repeat */
static volatile LONG g_sview[2];
static volatile LONG g_info2[2];         /* track info shows two decks */
static volatile LONG g_xy_setup[2];      /* combo FX / sampler repeat: showing its setup menu */
static volatile DWORD g_xy_open_at[2];   /* tick of the last press that opened/reopened it */
static volatile LONG g_color_off[4] = {1, 1, 1, 1};   /* COLOR off by default */
static volatile LONG g_xy_hold[2];       /* HOLD button on the combo FX / sampler repeat pad */
/* Where the hardware knobs that the touch pad also moves were last left, 14 bit,
 * so lifting the finger can put them back. Middle / half until first turned. */
static volatile LONG g_knob_color[4] = {8192, 8192, 8192, 8192}, g_knob_depth[2] = {8192, 8192};
static volatile LONG g_release_used[2];  /* the RELEASE FX lever was just used */
static volatile LONG g_cfx_mode;         /* SOUND COLOR FX: 1 = SINGLE pressed, 2 = MULTI */
static volatile LONG g_cfxmenu;          /* SOUND COLOR FX SETTING on the middle screen: 1 single, 2 multi */
static volatile LONG g_cfx_want;         /* a Single effect tapped on a screen: its number + 1 */
static volatile LONG g_cfxpick;          /* its effect list is open for this channel strip + 1 */
static volatile LONG g_releaselist[2];   /* RELEASE FX list open, like g_fxlist but for it */
static volatile LONG g_pick_release, g_pick_release_want, g_pick_release_left;
static volatile LONG g_zoom = 2;         /* index into RZX_ZOOM */
static const double RZX_ZOOM[6] = { 1, 1.5, 2, 3, 4, 6 };   /* waveform entries per pixel */
static volatile LONG g_browse_at;        /* tick of the last browse movement, 0 = none */
static volatile LONG g_back_at, g_push_at;   /* BACK and the browse knob's push, last pressed */
static volatile LONG g_pad_held[4], g_pad_at[4][8];   /* pads pressed on the controller */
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
/* Button presses seen, for the log (the callback itself must not write files). */
static volatile DWORD g_midi_seen[64];
static volatile LONG g_midi_seen_n;
static volatile LONG g_arming;               /* the handshake is reading the SysEx queue */

/* Touch screens (DDJ-RZX.midi.csv, channel 7): note 0x79/7A/7B = left, centre,
 * right pressed; control 0x41..43 = X and 0x4A..4C = Y of the same screens.
 * A tap is reported when the finger lifts. */
static volatile LONG g_touch_x[3], g_touch_y[3];
static volatile DWORD g_taps[16];          /* screen << 28 | x << 14 | y */
static volatile LONG g_taps_n;
static volatile LONG g_touch_down[3], g_touch_fresh[3];   /* finger on it; X seen since it landed */
/* A button, knob or touch message from the controller. */
static void rzx_midi_short(DWORD_PTR dwParam1) {
        /* DeckSelect in DDJ-RZX.midi.csv: note 0x72 on channel 0..3 = deck 1..4 */
        unsigned status = dwParam1 & 0xFF, note = (dwParam1 >> 8) & 0x7F, vel = (dwParam1 >> 16) & 0x7F;
        /* performance pads: status 0x97 + deck, note = mode * 16 + pad (+8 with shift) */
        if ((status >= 0x97 && status <= 0x9A) || (status >= 0x87 && status <= 0x8A)) {
            int deck = (status & 0x0F) - 7, k = note & 7;
            if ((status & 0xF0) == 0x90 && vel) {
                InterlockedOr(&g_pad_held[deck], 1 << k);
                InterlockedExchange(&g_pad_at[deck][k], (LONG)(GetTickCount() | 1));
                if ((note >> 4) == 3 || (note >> 4) == 7) InterlockedExchange(&g_last_sample[deck], k);   /* sampler */
            } else InterlockedAnd(&g_pad_held[deck], ~(1 << k));
        }
        /* browse knob turn (B6 40) or push (96 41) */
        if ((status == 0xB6 && note == 0x40) || (status == 0x96 && note == 0x41 && vel))
            InterlockedExchange(&g_browse_at, GetTickCount() | 1);
        if (status == 0x96 && note == 0x65 && vel) {        /* BACK: to the folders */
            InterlockedExchange(&g_back_at, GetTickCount() | 1);
            InterlockedExchange(&g_browse_at, GetTickCount() | 1);
        }
        if ((status == 0x96 || (status & 0xFC) == 0x90) && note == 0x41 && vel)
            InterlockedExchange(&g_push_at, GetTickCount() | 1);
        if (status == 0xB6 && ((note >= 0x17 && note <= 0x1A) || (note >= 0x37 && note <= 0x3A))) {
            static LONG high[4];
            if (note < 0x37) high[note - 0x17] = vel;
            else InterlockedExchange(&g_knob_color[note - 0x37], high[note - 0x37] << 7 | vel);
        }
        if (status == 0xB4 || status == 0xB5) {
            static LONG high[2];
            if (note == 0x02) high[status & 1] = vel;
            if (note == 0x22) InterlockedExchange(&g_knob_depth[status & 1], high[status & 1] << 7 | vel);
            if (note == 0x18 && vel) InterlockedExchange(&g_release_used[status & 1], 1);
        }
        if (status == 0x96 && vel && (note == 0x76 || note == 0x77)) InterlockedExchange(&g_cfx_mode, note - 0x75);
        /* a pad mode button: the pad area follows. Order of the pad note ranges. */
        if (status >= 0x90 && status <= 0x93 && vel) {
            static const unsigned char MODE[8] = { 0x1B, 0x1E, 0x20, 0x22, 0x69, 0x6B, 0x6D, 0x6F };
            for (int m = 0; m < 8; m++)
                if (note == MODE[m]) {
                                      /* CDJ theme: the same button again hides the menu */
                                      if (g_menu[status & 1] == 1 && g_pads[status & 3] == m) InterlockedExchange(&g_menu[status & 1], 0);
                                      else if (!g_opt[OPT_MENU_OFF]) InterlockedExchange(&g_menu[status & 1], 1);
                                      InterlockedExchange(&g_pads[status & 3], m); InterlockedExchange(&g_sview[status & 1], 0);
                                      InterlockedExchange(&g_stem_open[status & 1], 0); }
            /* the buttons around the side screens (DDJ-RZX.midi.csv) */
            int side = status & 1;
            if (note == 0x74) InterlockedExchange(&g_sview[side], 0);
            if (note == 0x75 && status != 0x96) {          /* TRACK INFO: again = one / two decks */
                if (g_sview[side] == 1) InterlockedExchange(&g_info2[side], !g_info2[side]);
                InterlockedExchange(&g_sview[side], 1);
            }
            if (note == 0x53) {                            /* MEMORY: the CDJ theme has it as a menu row */
                if (RZX_CDJ_THEME) { InterlockedExchange(&g_menu[side], g_menu[side] == 2 ? 0 : 2); InterlockedExchange(&g_sview[side], 0); }
                else InterlockedExchange(&g_sview[side], 2);
            }
            if (note == 0x77 || note == 0x78) {
                LONG target = note - 0x74;
                DWORD now = GetTickCount();
                if (g_sview[side] != target) {
                    InterlockedExchange(&g_sview[side], target);
                    InterlockedExchange(&g_xy_setup[side], 0);
                } else if (now - g_xy_open_at[side] < 500) {
                    /* a second press, quickly: open the setup menu instead of closing */
                    InterlockedExchange(&g_xy_setup[side], !g_xy_setup[side]);
                } else {
                    InterlockedExchange(&g_sview[side], 0);
                    InterlockedExchange(&g_xy_setup[side], 0);
                }
                g_xy_open_at[side] = now;
            }
        }
        /* TIME MODE, one channel per deck. rekordbox may save the change late. */
        if (status >= 0x90 && status <= 0x93 && note == 0x76 && vel && g_opt[OPT_TIME])
            InterlockedExchange(&g_opt[OPT_TIME], g_opt[OPT_TIME] == 1 ? 2 : 1);
        else if (status >= 0x90 && status <= 0x93 && note == 0x76 && vel)
            InterlockedExchange(&g_flip_remain[status & 3], !g_flip_remain[status & 3]);
        if (status >= 0x90 && status <= 0x93 && note == 0x1A && vel)    /* MASTER TEMPO */
            InterlockedExchange(&g_flip_mt[status & 3], !g_flip_mt[status & 3]);
        /* AUTO CUE is TIME MODE held */
        if (status >= 0x90 && status <= 0x93 && note == 0x5D && vel)
            InterlockedExchange(&g_flip_cue[status & 3], !g_flip_cue[status & 3]);
        /* and around the middle one */
        if (status == 0x96 && vel) {
            if (note == 0x74) InterlockedExchange(&g_browse_at, 0);
            if (note == 0x75) InterlockedExchange(&g_view, g_view ^ 1);
            if (note == 0x44) InterlockedExchange(&g_view, g_view ^ 2);
        }
        /* SHIFT + browse knob: zoom, as rekordbox does */
        if (status == 0xB6 && note == 0x64) {
            LONG z = g_zoom + (vel < 64 ? -1 : 1);
            InterlockedExchange(&g_zoom, z < 0 ? 0 : z > 5 ? 5 : z);
        }
        if ((status == 0x96 || status == 0x86) && note >= 0x79 && note <= 0x7B) {
            InterlockedExchange(&g_touch_fresh[note - 0x79], 0);
            InterlockedExchange(&g_touch_down[note - 0x79], status == 0x96 && vel);
        }
        /* position in screen pixels, 14 bit: high 7 bits on 0x41.. / 0x4A..,
         * then low 7 bits 0x20 above them */
        static LONG high_x[3], high_y[3];
        if (status == 0xB6 && note >= 0x41 && note <= 0x43) high_x[note - 0x41] = vel;
        if (status == 0xB6 && note >= 0x4A && note <= 0x4C) high_y[note - 0x4A] = vel;
        if (status == 0xB6 && note >= 0x61 && note <= 0x63) {
            InterlockedExchange(&g_touch_x[note - 0x61], high_x[note - 0x61] << 7 | vel);
            InterlockedExchange(&g_touch_fresh[note - 0x61], 1);
        }
        if (status == 0xB6 && note >= 0x6A && note <= 0x6C) InterlockedExchange(&g_touch_y[note - 0x6A], high_y[note - 0x6A] << 7 | vel);
        if (((status == 0x96 && !vel) || status == 0x86) && note >= 0x79 && note <= 0x7B) {
            unsigned s = note - 0x79;
            g_taps[(InterlockedIncrement(&g_taps_n) - 1) & 15] = s << 28 | (DWORD)g_touch_x[s] << 14 | (DWORD)g_touch_y[s];
        }
        /* everything but clocks and the jog wheels, to find out what a touch sends */
        /* a wheel sends hundreds: note only the first few of each of its controls */
        static unsigned char wheel[16];
        int spin = (status & 0xFC) == 0xB0 && note >= 0x1F && note <= 0x2E;
        int finger = status == 0xB6 && note >= 0x41 && note <= 0x6C;    /* touch position */
        if (status < 0xF0 && !finger && (!spin || (wheel[note - 0x1F] < 12 && ++wheel[note - 0x1F])))
            g_midi_seen[(InterlockedIncrement(&g_midi_seen_n) - 1) & 63] = (DWORD)(dwParam1 & 0xFFFFFF);
        if (status >= 0x90 && status <= 0x93 && note == 0x72 && vel)
            InterlockedExchange(&g_side_deck[status & 1], (LONG)(status - 0x90));
    }
static int rzx_midi_send(const uint8_t *raw, int len) {
    if (!g_midi_out) return 0;
    MIDIHDR hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.lpData = (LPSTR)raw;
    hdr.dwBufferLength = (DWORD)len;
    hdr.dwFlags = 0;
    hdr.dwUser = RZX_OURS;
    if (midiOutPrepareHeader(g_midi_out, &hdr, sizeof(hdr)) != MMSYSERR_NOERROR) return 0;
    if (midiOutLongMsg(g_midi_out, &hdr, sizeof(hdr)) != MMSYSERR_NOERROR) {
        midiOutUnprepareHeader(g_midi_out, &hdr, sizeof(hdr));
        return 0;
    }
    for (int spins = 0; spins < 500 && !(hdr.dwFlags & MHDR_DONE); spins++) Sleep(2);
    midiOutUnprepareHeader(g_midi_out, &hdr, sizeof(hdr));
    return 1;
}

static void rzx_midi_send_short(uint8_t status) {
    if (!g_midi_out) return;
    midiOutShortMsg(g_midi_out, (DWORD)status);
}

typedef void (*RzxLogFn)(const char *fmt, ...);

/* Waits up to timeout_ms for a queued SysEx message whose type byte
 * (position 9, right after the 9-byte header) equals want_typ. */
static int rzx_wait_for(int want_typ, int timeout_ms, uint8_t *out, int max) {
    DWORD end = GetTickCount() + (DWORD)timeout_ms;
    while ((DWORD)GetTickCount() < end) {
        uint8_t buf[RZX_MIDI_MSG_MAX];
        int n = rzx_midi_q_pop(buf, sizeof(buf));
        if (n >= 11 && buf[9] == (uint8_t)want_typ) {
            int cp = n < max ? n : max;
            memcpy(out, buf, cp);
            return n;
        }
        if (n < 0) Sleep(1);
    }
    return -1;
}

static volatile LONG g_midi_poll_stop = 0;

/* Standard MIDI Active Sensing (0xFE): once a device has received even one
 * of these, the MIDI spec has it expect another at least every ~300ms or
 * assume the connection was lost and revert to a default/safe state. The
 * SysEx keepalive above is a separate, higher-level protocol message - if
 * the real device actually relies on the standard Active Sensing mechanism
 * rather than treating SysEx as "still connected" on its own, a periodic
 * multi-second revert (seen live) is exactly what's expected without this. */
static DWORD WINAPI rzx_midi_active_sensing_thread(LPVOID unused) {
    (void)unused;
    while (!g_midi_poll_stop) {
        rzx_midi_send_short(0xFE);
        Sleep(200);
    }
    return 0;
}

static DWORD WINAPI rzx_midi_poll_thread(LPVOID unused) {
    (void)unused;
    uint8_t msg[32];
    uint8_t one = 0x01;
    while (!g_midi_poll_stop) {
        int n = rzx_sysex_msg(msg, sizeof(msg), 0x50, &one, 1);
        rzx_midi_send(msg, n);
        Sleep(100);
    }
    return 0;
}

/* Runs the full handshake. Returns 1 on success (screens armed), 0 on failure.
 * log may be NULL. */
static int rzx_midi_run_handshake(RzxLogFn log) {
    static const char *host_name = "rekordbox";
    uint8_t msg[128];
    uint8_t one = 0x01;

    HANDLE poll_thread = CreateThread(NULL, 0, rzx_midi_poll_thread, NULL, 0, NULL);
    HANDLE as_thread = CreateThread(NULL, 0, rzx_midi_active_sensing_thread, NULL, 0, NULL);
    (void)as_thread;
    Sleep(250);

    int n = rzx_sysex_msg(msg, sizeof(msg), 0x03, &one, 1);
    rzx_midi_send(msg, n);

    uint8_t resp[RZX_MIDI_MSG_MAX];
    if (rzx_wait_for(0x11, 3000, resp, sizeof(resp)) < 0) {
        if (log) log("midi handshake: no 0x11 ready response");
        return 0;
    }

    /* host_chal = bytes.fromhex("2900000023480000") */
    static const uint8_t host_chal[8] = {0x29,0x00,0x00,0x00,0x23,0x48,0x00,0x00};
    uint8_t host_chal_nibbles[16];
    rzx_bytes2nib(host_chal, 8, host_chal_nibbles);

    uint8_t payload12[64];
    int p = 0;
    p += rzx_sysex_field(payload12 + p, 1, (const uint8_t *)"PioneerDJ", 9);
    p += rzx_sysex_field(payload12 + p, 2, (const uint8_t *)host_name, (int)strlen(host_name));
    p += rzx_sysex_field(payload12 + p, 3, host_chal_nibbles, 16);
    n = rzx_sysex_msg(msg, sizeof(msg), 0x12, payload12, p);
    rzx_midi_send(msg, n);

    uint8_t dev_msg[RZX_MIDI_MSG_MAX];
    int dev_len = rzx_wait_for(0x13, 2000, dev_msg, sizeof(dev_msg));
    if (dev_len < 0) {
        if (log) log("midi handshake: no 0x13 device hello");
        return 0;
    }

    /* payload = dev_msg[9:-1][2:]  (strip 9-byte hdr + trailing F7, then [typ,len]) */
    const uint8_t *payload = dev_msg + 9 + 2;
    int payload_len = dev_len - 9 - 1 - 2;
    uint8_t field3[64]; int field3_len = 0;
    int i = 0;
    while (i + 1 < payload_len) {
        int tag = payload[i], length = payload[i + 1];
        int vlen = length - 2;
        if (vlen < 0 || i + 2 + vlen > payload_len) break;
        if (tag == 3) { field3_len = vlen; memcpy(field3, payload + i + 2, vlen); }
        i += length;
    }
    if (field3_len < 8) {
        if (log) log("midi handshake: device hello missing field 3 (challenge)");
        return 0;
    }

    uint8_t resp_nibbles[8];
    rzx_compute_handshake_response(field3, resp_nibbles);

    uint8_t payload14[64];
    p = 0;
    p += rzx_sysex_field(payload14 + p, 1, (const uint8_t *)"PioneerDJ", 9);
    p += rzx_sysex_field(payload14 + p, 2, (const uint8_t *)host_name, (int)strlen(host_name));
    p += rzx_sysex_field(payload14 + p, 4, resp_nibbles, 8);
    p += rzx_sysex_field(payload14 + p, 5, RZX_TAIL_CONST, 20);
    n = rzx_sysex_msg(msg, sizeof(msg), 0x14, payload14, p);
    rzx_midi_send(msg, n);

    if (rzx_wait_for(0x15, 2000, resp, sizeof(resp)) < 0) {
        if (log) log("midi handshake: no 0x15 accept");
        return 0;
    }

    if (log) log("midi handshake accepted (0x15); arming screens");
    uint8_t zero = 0x00;
    int arm_types[4] = {0x31, 0x32, 0x33, 0x34};
    for (int k = 0; k < 4; k++) {
        n = rzx_sysex_msg(msg, sizeof(msg), arm_types[k], &zero, 1);
        rzx_midi_send(msg, n);
    }
    n = rzx_sysex_msg(msg, sizeof(msg), 0x03, &one, 1);
    rzx_midi_send(msg, n);
    (void)poll_thread;
    return 1;
}

#endif
