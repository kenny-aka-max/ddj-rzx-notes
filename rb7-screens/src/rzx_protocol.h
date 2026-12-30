/* DDJ-RZX screen protocol, reimplemented from finding 148's reverse
 * engineering of RB6's working wire format, and corrected by this
 * project's own QEMU testbed work: a 1024-byte NUL-padded ASCII header
 * ("PioneerDJ=ClearVideo" or "PioneerDJ=DrawVideo,width=W,height=H,
 * size=S,crc=C") followed by JPEG bytes for DrawVideo, over six fixed
 * TCP ports (45123-45128), after a UDP discovery handshake on 45123
 * ("PDJ-Netsearch:DDJ-RZX" -> "PDJ-Netsearch:rekordbox", both 256-byte
 * NUL-padded). crc= is CRC-16/CCITT (poly 0x1021), confirmed byte-for-
 * byte against lcdapp's own in-binary table during this project's QEMU
 * testing - NOT a 32-bit CRC32. The device's discovery-active gate
 * flag expires if not refreshed, so the UDP reply must keep being sent
 * for as long as screens should stay live, not just once at startup.
 */
#ifndef RZX_PROTOCOL_H
#define RZX_PROTOCOL_H

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rzx_files.h"
#include "rzx_opt.h"

#define RZX_DISCOVERY_PORT 45123
#define RZX_NUM_PORTS 6
static const int RZX_PORTS[RZX_NUM_PORTS] = {45123, 45124, 45125, 45126, 45127, 45128};

/* Corrected per the proven, working tools/ddj_rzx_rgb_midi.py standalone
 * tool: it uses PORT_MIDDLE=45123, PORT_LEFT=45124, PORT_RIGHT=45125 for
 * full ClearVideo/DrawVideo 800x480 frames directly, and never touches
 * 45126-45128 at all. (Earlier read of finding 148's RB6 six-port capture
 * had this backwards - RB6 opens all six for its own reasons, but the
 * device's actual full-frame screen ports are 45123/45124/45125.) */
static int rzx_is_full_frame_port(int port) {
    return port == 45123 || port == 45124 || port == 45125;
}

static uint16_t g_crc16_table[256];
static int g_crc16_table_ready = 0;

static void rzx_crc16_init(void) {
    if (g_crc16_table_ready) return;
    for (int i = 0; i < 256; i++) {
        uint16_t crc = (uint16_t)(i << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
        g_crc16_table[i] = crc;
    }
    g_crc16_table_ready = 1;
}

static uint16_t rzx_crc16_ccitt(const uint8_t *data, unsigned len) {
    rzx_crc16_init();
    /* CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) - matches the proven
     * tools/ddj_rzx_rgb_midi.py exactly. Previously started at 0, which is
     * a different variant (plain CRC-16/CCITT) despite sharing the same
     * polynomial/table - every DrawVideo frame's crc= field was wrong. */
    uint16_t crc = 0xFFFF;
    for (unsigned i = 0; i < len; i++) {
        crc = (uint16_t)((crc << 8) ^ g_crc16_table[((crc >> 8) ^ data[i]) & 0xFF]);
    }
    return crc;
}

/* Off unless rzx.ini says log=1 when rekordbox starts. */
static void rzx_log(const char *fmt, ...) {
    static int on = -1;
    if (on < 0) on = rzx_setting("log", 0);
    if (!on && !g_opt[OPT_LOG]) return;
    char path[MAX_PATH];
    FILE *f = fopen(rzx_file(path, "rzx.log"), "a");
    if (!f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d [rzx] ",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fprintf(f, "\n");
    fclose(f);
}

static void rzx_pad_header(char *out, const char *text) {
    memset(out, 0, 1024);
    size_t n = strlen(text);
    if (n > 1023) n = 1023;
    memcpy(out, text, n);
}

typedef struct {
    SOCKET sock;
    int port;
    volatile LONG connected;
} RzxPortConn;

static RzxPortConn g_conns[RZX_NUM_PORTS];
static volatile LONG g_device_ip = 0; /* in_addr, network byte order; 0 = unknown */
static HANDLE g_discovery_event;

static DWORD WINAPI rzx_udp_thread(LPVOID unused) {
    (void)unused;
    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp == INVALID_SOCKET) {
        rzx_log("udp socket() failed, err=%d", WSAGetLastError());
        return 1;
    }
    BOOL reuse = TRUE;
    setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(RZX_DISCOVERY_PORT);
    if (bind(udp, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        rzx_log("udp bind() failed, err=%d", WSAGetLastError());
        closesocket(udp);
        return 1;
    }
    rzx_log("udp listening on 0.0.0.0:%d for PDJ-Netsearch beacon", RZX_DISCOVERY_PORT);

    char reply[1024];          /* rzx_pad_header writes 1024 bytes */
    rzx_pad_header(reply, "PDJ-Netsearch:rekordbox");
    char buf[4096];
    int first_seen = 0;

    for (;;) {
        struct sockaddr_in from;
        int fromlen = sizeof(from);
        int n = recvfrom(udp, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fromlen);
        if (n <= 0) continue;
        if (n >= 14 && memcmp(buf, "PDJ-Netsearch:", 14) == 0) {
            sendto(udp, reply, 256, 0, (struct sockaddr *)&from, sizeof(from));
            InterlockedExchange(&g_device_ip, (LONG)from.sin_addr.s_addr);
            if (!first_seen) {
                first_seen = 1;
                char ipstr[64];
                inet_ntop(AF_INET, &from.sin_addr, ipstr, sizeof(ipstr));
                rzx_log("beacon from %s, replied; starting six-port connect", ipstr);
                SetEvent(g_discovery_event);
            }
        }
    }
    return 0;
}

static int rzx_connect_port(int port, struct in_addr device_ip) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return -1;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr = device_ip;
    addr.sin_port = htons((u_short)port);

    /* Non-blocking connect with a short, explicit timeout - a plain
     * blocking connect() has NO timeout of its own and can stall for
     * Windows' ~21s default if the device is powered off/unreachable,
     * which would freeze the single-threaded send/reconnect loop for
     * every disconnected port in turn. */
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    int cr = connect(s, (struct sockaddr *)&addr, sizeof(addr));
    if (cr != 0 && WSAGetLastError() != WSAEWOULDBLOCK) {
        closesocket(s);
        return -1;
    }
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(s, &wfds);
    struct timeval tv = {1, 0}; /* 1s connect timeout */
    int sel = select(0, NULL, &wfds, NULL, &tv);
    int connected = 0;
    if (sel > 0) {
        int err = 0;
        int errlen = sizeof(err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &errlen) == 0 && err == 0) {
            connected = 1;
        }
    }
    nb = 0;
    ioctlsocket(s, FIONBIO, &nb); /* back to blocking for the existing send()/recv() code */
    if (!connected) {
        closesocket(s);
        return -1;
    }

    DWORD timeout_ms = 1000; /* fail fast rather than freeze the whole send loop */
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout_ms, sizeof(timeout_ms));
    BOOL nodelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    return (int)s;
}

static int rzx_send_all(SOCKET s, const uint8_t *data, unsigned len) {
    unsigned sent = 0;
    while (sent < len) {
        int n = send(s, (const char *)data + sent, (int)(len - sent), 0);
        if (n <= 0) return 0;
        sent += (unsigned)n;
    }
    return 1;
}

static int rzx_send_clear_video(SOCKET s) {
    char hdr[1024];
    rzx_pad_header(hdr, "PioneerDJ=ClearVideo");
    return rzx_send_all(s, (const uint8_t *)hdr, sizeof(hdr));
}

static int rzx_send_draw_video(SOCKET s, const uint8_t *jpeg, unsigned jpeg_len) {
    char text[256];
    uint16_t crc = rzx_crc16_ccitt(jpeg, jpeg_len);
    snprintf(text, sizeof(text),
             "PioneerDJ=DrawVideo,width=800,height=480,size=%u,crc=%u",
             jpeg_len, (unsigned)crc);
    char hdr[1024];
    rzx_pad_header(hdr, text);
    if (!rzx_send_all(s, (const uint8_t *)hdr, sizeof(hdr))) return 0;
    return rzx_send_all(s, jpeg, jpeg_len);
}

#endif
