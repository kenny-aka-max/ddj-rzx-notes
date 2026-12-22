/* version_proxy.c - DLL search-order proxy dropped into rekordbox 7's own
 * install directory as "version.dll". Windows searches an app's own
 * directory before System32 for a plain (non-KnownDLLs) import name, so
 * rekordbox.exe loads THIS instead of the real system version.dll.
 *
 * This file does two things:
 *   1. Forwards every real version.dll export rekordbox needs, by
 *      explicit full-path LoadLibrary of the genuine system DLL, so
 *      rekordbox keeps working exactly as before - nothing else changes.
 *   2. On process attach, starts one background thread (rzx_main) that
 *      is the actual DDJ-RZX screen-protocol reimplementation.
 *
 * This is a reversible, file-level change only: delete this one DLL from
 * rekordbox's install directory and rekordbox is back to completely
 * stock. Nothing in rekordbox.exe's own bytes is touched, no device
 * firmware is touched, and no separate program needs to be run - the
 * background thread lives and dies with rekordbox.exe's own process.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>
#include <string.h>
#pragma comment(lib, "ws2_32.lib")
#include "frames.h"
#include "rzx_protocol.h"
#include "rzx_midi.h"
#include "rzx_emu.h"
#include "rzx_prodjlink.h"
#include "rzx_render.h"
#include "rzx_decks.h"
#include "rzx_touch.h"
#include "rzx_mapping.h"
#include "rzx_search.h"

static HMODULE g_real = NULL;

typedef INT (WINAPI *Fn_GetFileVersionInfoA)(LPCSTR, DWORD, DWORD, LPVOID);
typedef INT (WINAPI *Fn_GetFileVersionInfoW)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef INT (WINAPI *Fn_GetFileVersionInfoExA)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
typedef INT (WINAPI *Fn_GetFileVersionInfoExW)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *Fn_GetFileVersionInfoSizeA)(LPCSTR, LPDWORD);
typedef DWORD (WINAPI *Fn_GetFileVersionInfoSizeW)(LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *Fn_GetFileVersionInfoSizeExA)(DWORD, LPCSTR, LPDWORD);
typedef DWORD (WINAPI *Fn_GetFileVersionInfoSizeExW)(DWORD, LPCWSTR, LPDWORD);
typedef INT (WINAPI *Fn_VerQueryValueA)(LPCVOID, LPCSTR, LPVOID *, PUINT);
typedef INT (WINAPI *Fn_VerQueryValueW)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
typedef DWORD (WINAPI *Fn_VerLanguageNameA)(DWORD, LPSTR, DWORD);
typedef DWORD (WINAPI *Fn_VerLanguageNameW)(DWORD, LPWSTR, DWORD);
typedef DWORD (WINAPI *Fn_VerFindFileA)(DWORD, LPSTR, LPSTR, LPSTR, LPSTR, PUINT, LPSTR, PUINT);
typedef DWORD (WINAPI *Fn_VerFindFileW)(DWORD, LPWSTR, LPWSTR, LPWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
typedef DWORD (WINAPI *Fn_VerInstallFileA)(DWORD, LPSTR, LPSTR, LPSTR, LPSTR, LPSTR, LPSTR, PUINT);
typedef DWORD (WINAPI *Fn_VerInstallFileW)(DWORD, LPWSTR, LPWSTR, LPWSTR, LPWSTR, LPWSTR, LPWSTR, PUINT);

static void *real_proc(const char *name) {
    if (!g_real) return NULL;
    return (void *)GetProcAddress(g_real, name);
}

INT WINAPI GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d) {
    Fn_GetFileVersionInfoA p = (Fn_GetFileVersionInfoA)real_proc("GetFileVersionInfoA");
    return p ? p(a, b, c, d) : 0;
}
INT WINAPI GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d) {
    Fn_GetFileVersionInfoW p = (Fn_GetFileVersionInfoW)real_proc("GetFileVersionInfoW");
    return p ? p(a, b, c, d) : 0;
}
INT WINAPI GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e) {
    Fn_GetFileVersionInfoExA p = (Fn_GetFileVersionInfoExA)real_proc("GetFileVersionInfoExA");
    return p ? p(a, b, c, d, e) : 0;
}
INT WINAPI GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e) {
    Fn_GetFileVersionInfoExW p = (Fn_GetFileVersionInfoExW)real_proc("GetFileVersionInfoExW");
    return p ? p(a, b, c, d, e) : 0;
}
DWORD WINAPI GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b) {
    Fn_GetFileVersionInfoSizeA p = (Fn_GetFileVersionInfoSizeA)real_proc("GetFileVersionInfoSizeA");
    return p ? p(a, b) : 0;
}
DWORD WINAPI GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b) {
    Fn_GetFileVersionInfoSizeW p = (Fn_GetFileVersionInfoSizeW)real_proc("GetFileVersionInfoSizeW");
    return p ? p(a, b) : 0;
}
DWORD WINAPI GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c) {
    Fn_GetFileVersionInfoSizeExA p = (Fn_GetFileVersionInfoSizeExA)real_proc("GetFileVersionInfoSizeExA");
    return p ? p(a, b, c) : 0;
}
DWORD WINAPI GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c) {
    Fn_GetFileVersionInfoSizeExW p = (Fn_GetFileVersionInfoSizeExW)real_proc("GetFileVersionInfoSizeExW");
    return p ? p(a, b, c) : 0;
}
INT WINAPI VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID *c, PUINT d) {
    Fn_VerQueryValueA p = (Fn_VerQueryValueA)real_proc("VerQueryValueA");
    return p ? p(a, b, c, d) : 0;
}
INT WINAPI VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID *c, PUINT d) {
    Fn_VerQueryValueW p = (Fn_VerQueryValueW)real_proc("VerQueryValueW");
    return p ? p(a, b, c, d) : 0;
}
DWORD WINAPI VerLanguageNameA(DWORD a, LPSTR b, DWORD c) {
    Fn_VerLanguageNameA p = (Fn_VerLanguageNameA)real_proc("VerLanguageNameA");
    return p ? p(a, b, c) : 0;
}
DWORD WINAPI VerLanguageNameW(DWORD a, LPWSTR b, DWORD c) {
    Fn_VerLanguageNameW p = (Fn_VerLanguageNameW)real_proc("VerLanguageNameW");
    return p ? p(a, b, c) : 0;
}
DWORD WINAPI VerFindFileA(DWORD a, LPSTR b, LPSTR c, LPSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h) {
    Fn_VerFindFileA p = (Fn_VerFindFileA)real_proc("VerFindFileA");
    return p ? p(a, b, c, d, e, f, g, h) : 0;
}
DWORD WINAPI VerFindFileW(DWORD a, LPWSTR b, LPWSTR c, LPWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h) {
    Fn_VerFindFileW p = (Fn_VerFindFileW)real_proc("VerFindFileW");
    return p ? p(a, b, c, d, e, f, g, h) : 0;
}
DWORD WINAPI VerInstallFileA(DWORD a, LPSTR b, LPSTR c, LPSTR d, LPSTR e, LPSTR f, LPSTR g, PUINT h) {
    Fn_VerInstallFileA p = (Fn_VerInstallFileA)real_proc("VerInstallFileA");
    return p ? p(a, b, c, d, e, f, g, h) : 0;
}
DWORD WINAPI VerInstallFileW(DWORD a, LPWSTR b, LPWSTR c, LPWSTR d, LPWSTR e, LPWSTR f, LPWSTR g, PUINT h) {
    Fn_VerInstallFileW p = (Fn_VerInstallFileW)real_proc("VerInstallFileW");
    return p ? p(a, b, c, d, e, f, g, h) : 0;
}

/* One thread per full-frame screen, so the three JPEG encodes run in
 * parallel. Each owns its socket while connected; the main loop below only
 * reconnects a port after this thread has dropped it. */
/* Frames a second per screen: 60, or fps= in rzx.ini. */
static int rzx_fps(void) {
    int fps = rzx_setting("fps", 60);
    return fps >= 5 && fps <= 60 ? fps : 60;
}

static DWORD WINAPI rzx_screen_thread(LPVOID arg) {
    RzxPortConn *c = (RzxPortConn *)arg;
    uint8_t *jpeg = malloc(262144);
    LARGE_INTEGER freq, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    int fps = rzx_fps();
    LONGLONG next = now.QuadPart, step = freq.QuadPart / fps, worst = 0, report = now.QuadPart;
    /* rekordbox's own threads come first: a late screen frame does no harm */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (jpeg) {
        if (c->connected) {
            LARGE_INTEGER t0, t1;
            QueryPerformanceCounter(&t0);
            unsigned len = rzx_render_screen(c->port, jpeg, 262144);
            QueryPerformanceCounter(&t1);
            if (t1.QuadPart - t0.QuadPart > worst) worst = t1.QuadPart - t0.QuadPart;
            if (t1.QuadPart - report > 30 * freq.QuadPart) {
                rzx_log("screen %d: slowest frame %lld ms (limit %d fps)", c->port, worst * 1000 / freq.QuadPart, fps);
                report = t1.QuadPart;
                worst = 0;
            }
            rzx_emu_read(c->sock, c->port);
            u_long waiting = 0;
            static volatile LONG heard;
            if (heard < 200 && !ioctlsocket(c->sock, FIONREAD, &waiting) && waiting) {
                unsigned char in[48];
                int n = recv(c->sock, (char *)in, sizeof(in), 0);
                char hex[sizeof(in) * 3 + 1] = "";
                for (int i = 0; i < n; i++) sprintf(hex + i * 3, "%02X ", in[i]);
                if (n > 0) rzx_log("from screen port %d (%lu bytes waiting): %s", c->port, waiting, hex);
                InterlockedIncrement(&heard);
            }
            if (len && !rzx_send_draw_video(c->sock, jpeg, len)) {
                rzx_log("send failed on port %d, dropping connection", c->port);
                closesocket(c->sock);
                c->connected = 0;
            }
        }
        next += step;
        QueryPerformanceCounter(&now);
        if (next > now.QuadPart) Sleep((DWORD)((next - now.QuadPart) * 1000 / freq.QuadPart));
        else next = now.QuadPart;   /* running behind: do not try to catch up */
    }
    return 0;
}

/* ---- milestone 2: the real DDJ-RZX screen protocol -----------------
 * Milestone 1 (proof the injection mechanism works inside the real
 * rekordbox.exe process) is confirmed and kept as the startup log line
 * below. This replaces the placeholder thread with the actual
 * protocol: only runs/does anything if a real DDJ-RZX ever sends a
 * discovery beacon - harmless no-op otherwise. */
static DWORD WINAPI rzx_tcp_thread(LPVOID unused) {
    (void)unused;
    WaitForSingleObject(g_discovery_event, INFINITE);

    struct in_addr device_ip;
    device_ip.s_addr = (ULONG)InterlockedCompareExchange(&g_device_ip, 0, 0);
    char ipstr[64];
    inet_ntop(AF_INET, &device_ip, ipstr, sizeof(ipstr));

    for (int i = 0; i < RZX_NUM_PORTS; i++) {
        int port = RZX_PORTS[i];
        int s = rzx_connect_port(port, device_ip);
        if (s < 0) {
            rzx_log("connect to %s:%d FAILED", ipstr, port);
            g_conns[i].sock = INVALID_SOCKET;
            g_conns[i].connected = 0;
            continue;
        }
        g_conns[i].sock = (SOCKET)s;
        g_conns[i].port = port;
        g_conns[i].connected = 1;
        rzx_log("connected to %s:%d", ipstr, port);
        rzx_send_clear_video((SOCKET)s);
    }

    int all_ok = 1;
    for (int i = 0; i < RZX_NUM_PORTS; i++) {
        if (!g_conns[i].connected) all_ok = 0;
    }
    rzx_log(all_ok ? "all six ports connected; streaming test pattern"
                    : "NOT all six ports connected; streaming what we have");

    timeBeginPeriod(1);   /* so Sleep() can pace frames */
    for (int i = 0; i < RZX_NUM_PORTS; i++) {
        g_conns[i].port = RZX_PORTS[i];
        if (rzx_is_full_frame_port(g_conns[i].port))
            CreateThread(NULL, 0, rzx_screen_thread, &g_conns[i], 0, NULL);
    }

    DWORD last_reconnect_attempt = GetTickCount();
    for (;;) {
        /* Reconnect any dropped port every ~5s (device power-cycled, cable
         * unplugged, etc.) instead of leaving it dead for the rest of the
         * session - this never ran before, so any real-world drop was
         * permanent until rekordbox itself was restarted. */
        if (GetTickCount() - last_reconnect_attempt > 5000) {
            last_reconnect_attempt = GetTickCount();
            for (int i = 0; i < RZX_NUM_PORTS; i++) {
                if (g_conns[i].connected) continue;
                int port = RZX_PORTS[i];
                /* a replugged controller may come back on another address */
                device_ip.s_addr = (ULONG)InterlockedCompareExchange(&g_device_ip, 0, 0);
                inet_ntop(AF_INET, &device_ip, ipstr, sizeof(ipstr));
                int s = rzx_connect_port(port, device_ip);
                if (s < 0) continue;
                /* clear before the screen thread may write to the socket */
                rzx_send_clear_video((SOCKET)s);
                g_conns[i].sock = (SOCKET)s;
                g_conns[i].port = port;
                InterlockedExchange(&g_conns[i].connected, 1);
                rzx_log("reconnected to %s:%d", ipstr, port);
            }
        }
        static LONG logged;
        for (; logged < g_midi_seen_n && logged < 1500; logged++) {
            DWORD m = g_midi_seen[logged & 63];
            rzx_log("midi in: %02lX %02lX %02lX (screens show deck %ld / %ld)", m & 255, m >> 8 & 255, m >> 16 & 255,
                    g_side_deck[0] + 1, g_side_deck[1] + 1);
        }
        static int sysex_logged;
        uint8_t sx[RZX_MIDI_MSG_MAX];
        int sn;
        while (!g_arming && g_midi_out && sysex_logged < 100 && (sn = rzx_midi_q_pop(sx, sizeof(sx))) > 0) {
            char hex[40 * 3 + 1] = "";
            for (int i = 0; i < sn && i < 40; i++) sprintf(hex + i * 3, "%02X ", sx[i]);
            rzx_log("sysex in (%d bytes): %s", sn, hex);
            sysex_logged++;
        }
        static LONG tapped;
        for (; tapped < g_taps_n; tapped++) {
            DWORD t = g_taps[tapped & 15];
            int screen = (int)(t >> 28), x = (int)(t >> 14 & 16383), y = (int)(t & 16383);
            rzx_log("tap: screen %d at %d,%d", screen, x, y);
            rzx_tap(screen, x, y);
        }
        static int reading;
        static DWORD beat;              /* a long gap here means the whole process froze */
        if (beat && GetTickCount() - beat > 700) rzx_log("stall: deck loop was held for %lu ms", GetTickCount() - beat);
        beat = GetTickCount();
        AcquireSRWLockExclusive(&g_deck_lock);
        int got = rzx_read_decks(GetCurrentProcess(), (uintptr_t)GetModuleHandleA(NULL));
        ReleaseSRWLockExclusive(&g_deck_lock);
        rzx_search_step();
        if (got != reading) {
            reading = !reading;
            rzx_log("decks: reading rekordbox deck data");
        }
        static DWORD last_deck_log;
        if (GetTickCount() - last_deck_log > 10000) {   /* for checking a new rekordbox version */
            last_deck_log = GetTickCount();
            if (!reading) rzx_log("decks: no known memory locations match (or no track loaded)");
            for (int i = 0; reading && i < 4; i++)
                rzx_log("deck %d: loaded=%d bpm=%.2f pos=%.1f wave=%d title=\"%s\" path=%s", i + 1,
                        g_decks[i].loaded, g_decks[i].bpm, g_decks[i].pos, g_decks[i].wave_n,
                        g_decks[i].title, g_decks[i].path);
        }
        Sleep(8);
    }
    return 0;
}

/* Screen handshake, each time rekordbox opens the controller. An empty file
 * handshake=0 in rzx.ini leaves the MIDI output entirely to rekordbox. */
static DWORD WINAPI rzx_arm_thread(LPVOID unused) {
    (void)unused;
    for (HMIDIOUT armed = NULL;; Sleep(500)) {
        HMIDIOUT out = g_midi_out;
        if (!out || out == armed || !g_rb_midi_cb) continue;
        Sleep(5000);                    /* let rekordbox finish its own greeting */
        if (g_midi_out != out) continue;
        armed = out;
        if (!rzx_setting("handshake", 1)) {
            rzx_log("midi: handshake skipped (rzx.ini)");
            continue;
        }
        static int started;
        if (started) continue;          /* its keepalive threads follow g_midi_out */
        started = 1;
        rzx_log("midi: running handshake on rekordbox's connection");
        InterlockedExchange(&g_arming, 1);
        rzx_log("midi: handshake %s", rzx_midi_run_handshake(rzx_log) ? "succeeded" : "failed");
        InterlockedExchange(&g_arming, 0);
    }
}

static DWORD WINAPI rzx_main(LPVOID unused) {
    (void)unused;
    Sleep(1500); /* let rekordbox finish its own early startup first */
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    rzx_log("rzx_main alive inside %s (pid=%lu)", path, GetCurrentProcessId());

    /* Other rekordbox-shipped processes (e.g. "Upmgr rekordbox.exe", the
     * updater helper) sit in the same install folder and load this same
     * search-order-hijacked version.dll too. If we let every one of them
     * run the full network protocol independently, multiple clients end up
     * opening the same six ports and streaming interleaved, conflicting
     * frames at once - likely enough on its own to corrupt the framing on
     * the device side and explain why nothing renders even when the
     * handshake succeeds. Only run the real protocol inside rekordbox.exe
     * itself. */
    {
        const char *base = strrchr(path, '\\');
        base = base ? base + 1 : path;
        if (_stricmp(base, "rekordbox.exe") != 0) {
            rzx_log("not rekordbox.exe (this is %s) - skipping network/MIDI protocol", base);
            return 0;
        }
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        rzx_log("WSAStartup failed");
        return 1;
    }

    /* MIDI SysEx handshake + screen-arming: per tools/ddj_rzx_rgb_midi.py,
     * the UDP beacon alone only gets the six TCP ports to accept connections
     * - it does NOT make the device actually draw anything. This handshake
     * (keepalive poll, challenge/response, then arm types 0x31-0x34) is the
     * separate step that's required for real screen content. */
    CreateThread(NULL, 0, rzx_arm_thread, NULL, 0, NULL);

    g_scan_log = rzx_log;
    rzx_log("touch search: rekordbox MIDI hook %s", g_real_midi_open ? "in place" : "not installed");

    g_discovery_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < RZX_NUM_PORTS; i++) {
        g_conns[i].sock = INVALID_SOCKET;
        g_conns[i].connected = 0;
    }
    CreateThread(NULL, 0, rzx_tcp_thread, NULL, 0, NULL);
    rzx_udp_thread(NULL); /* runs forever on this thread */
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hinst);
        {
            char sysdir[MAX_PATH];
            GetSystemDirectoryA(sysdir, MAX_PATH);
            char full[MAX_PATH];
            snprintf(full, sizeof(full), "%s\\version.dll", sysdir);
            g_real = LoadLibraryA(full);
        }
        rzx_hook_midi();   /* before rekordbox opens the controller */
        CreateThread(NULL, 0, rzx_main, NULL, 0, NULL);
        break;
    case DLL_PROCESS_DETACH:
        if (g_real) FreeLibrary(g_real);
        break;
    }
    return TRUE;
}
