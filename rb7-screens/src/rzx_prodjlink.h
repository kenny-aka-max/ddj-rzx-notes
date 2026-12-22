/* Passive listener for rekordbox 7's own Pro DJ Link UDP broadcasts, per
 * findings_opencode/177_rb7_prodjlink_udp_and_tcp_dbserver_protocol_map.txt.
 * RB7 (the very process we're injected into) broadcasts:
 *   UDP 50001 (0xc351): Beat packets, type 0x28, 0x60 bytes total.
 *   UDP 50002 (0xc352): Status packets, type 0x29, 0x38 bytes total.
 * Both share a 0x24-byte header: magic "Qspt1WmJOL" (10 bytes) at 0x00,
 * type byte at 0x0a, device name at 0x0b..0x1e, marker/subtype 0x1f..0x20,
 * device number at 0x21, big-endian length at 0x22..0x23, payload at 0x24.
 * This is a passive, read-only sniff of RB7's own broadcast traffic -
 * no rekordbox.exe patch, no packets sent, no process memory touched.
 * Since we're in the same process that sends these broadcasts, binding a
 * second UDP socket to the same port with SO_REUSEADDR receives a copy of
 * every outgoing broadcast the OS loops back locally.
 */
#ifndef RZX_PRODJLINK_H
#define RZX_PRODJLINK_H

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <string.h>

#define RZX_PDJL_BEAT_PORT   50001
#define RZX_PDJL_STATUS_PORT 50002

typedef struct {
    volatile LONG bpm_x100;      /* 0 = no data yet */
    volatile LONG beat_in_bar;   /* 1..4 */
    volatile LONG beat_interval_ms; /* 60000*100/bpm_x100, cached */
    volatile LONG last_beat_tick;   /* GetTickCount() at last Beat packet */
    volatile LONG playing;          /* best-effort, from Status F flags bit6 */
    volatile LONG have_data;
} RzxBeatState;

static RzxBeatState g_rzx_beat;

static uint32_t rzx_pdjl_rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint16_t rzx_pdjl_rd_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static volatile LONG g_rzx_pdjl_last_log_tick = 0;

static void rzx_pdjl_handle_beat(const uint8_t *buf, int len) {
    if (len < 0x60) return;
    uint32_t next_beat_ms = rzx_pdjl_rd_be32(buf + 0x24);
    uint16_t bpm_x100 = rzx_pdjl_rd_be16(buf + 0x5a);
    uint8_t bb = buf[0x5c];
    if (bpm_x100 == 0) return; /* sentinel/uninitialised */

    DWORD now = GetTickCount();
    {
        /* Throttled proof-of-life logging, every ~2s, so a live test can
         * confirm real packets are arriving and parsed sanely without
         * flooding the log on every beat. */
        LONG last = InterlockedCompareExchange(&g_rzx_pdjl_last_log_tick, 0, 0);
        if ((LONG)now - last > 2000) {
            InterlockedExchange(&g_rzx_pdjl_last_log_tick, (LONG)now);
            rzx_log("prodjlink: beat bpm=%.2f bb=%u next_beat_ms=%u",
                     bpm_x100 / 100.0, bb, next_beat_ms);
        }
    }
    InterlockedExchange(&g_rzx_beat.bpm_x100, (LONG)bpm_x100);
    if (bb >= 1 && bb <= 4) {
        InterlockedExchange(&g_rzx_beat.beat_in_bar, (LONG)bb);
    }
    /* Approximate "time of the beat that just occurred": the packet tells
     * us ms-until-next-beat, so the beat we're currently inside of started
     * (beat_interval - next_beat_ms) ago, clamped to avoid going negative
     * on jitter. This is a passive approximation, not a precise PLL. */
    LONG interval = (LONG)(6000000L / (bpm_x100 ? bpm_x100 : 12000));
    InterlockedExchange(&g_rzx_beat.beat_interval_ms, interval);
    LONG since_beat = interval - (LONG)next_beat_ms;
    if (since_beat < 0) since_beat = 0;
    if (since_beat > interval) since_beat = 0;
    InterlockedExchange(&g_rzx_beat.last_beat_tick, (LONG)(now - (DWORD)since_beat));
    InterlockedExchange(&g_rzx_beat.have_data, 1);
}

static void rzx_pdjl_handle_status(const uint8_t *buf, int len) {
    if (len < 0x38) return;
    uint8_t f_flags = buf[0x27];
    /* F default 0xc0 = play bit6 + bit7 set when playing; bit6 (0x40)
     * clear is commonly "paused/stopped" in the public mixer-status docs.
     * Treated as best-effort only (not verified live). */
    InterlockedExchange(&g_rzx_beat.playing, (f_flags & 0x40) ? 1 : 0);
    uint16_t bpm_x100 = rzx_pdjl_rd_be16(buf + 0x2e);
    if (bpm_x100 != 0) {
        InterlockedExchange(&g_rzx_beat.bpm_x100, (LONG)bpm_x100);
    }
}

static volatile LONG g_rzx_pdjl_pkt_count = 0;
static volatile LONG g_rzx_pdjl_last_any_log_tick = 0;

static void rzx_pdjl_handle_packet(const uint8_t *buf, int len) {
    InterlockedIncrement(&g_rzx_pdjl_pkt_count);
    {
        DWORD now = GetTickCount();
        LONG last = InterlockedCompareExchange(&g_rzx_pdjl_last_any_log_tick, 0, 0);
        if ((LONG)now - last > 2000) {
            InterlockedExchange(&g_rzx_pdjl_last_any_log_tick, (LONG)now);
            rzx_log("prodjlink: any-packet probe: len=%d type=0x%02x magic_ok=%d total_count=%ld",
                     len, len >= 0x0b ? buf[0x0a] : 0,
                     len >= 10 && memcmp(buf, "Qspt1WmJOL", 10) == 0,
                     g_rzx_pdjl_pkt_count);
        }
    }
    if (len < 0x24) return;
    if (memcmp(buf, "Qspt1WmJOL", 10) != 0) return;
    uint8_t type = buf[0x0a];
    if (type == 0x28) rzx_pdjl_handle_beat(buf, len);
    else if (type == 0x29) rzx_pdjl_handle_status(buf, len);
}

/* NOTE: we deliberately do NOT bind UDP 50001/50002 ourselves anymore.
 * Confirmed live (2026-12-22): rekordbox's own Pro DJ Link sender binds
 * these exact fixed ports exclusively at startup, and no other socket -
 * not even one requesting SO_REUSEADDR - can share them (WinError 10013
 * when tried from the other direction). Binding them ourselves either
 * wins the race and silently breaks rekordbox's own sender, or loses it
 * and fails outright. See rzx_pcap.h for the raw-capture replacement,
 * which taps the traffic off the wire instead of binding the port.
 * rzx_pdjl_start() just resets state; the capture thread is started
 * separately via rzx_pcap_start() (version_proxy.c), after this header,
 * and feeds packets into rzx_pdjl_handle_packet() above. */
static void rzx_pdjl_start(void) {
    memset((void *)&g_rzx_beat, 0, sizeof(g_rzx_beat));
}

#endif
