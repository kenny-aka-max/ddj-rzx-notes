/* Mouse touch from the on-screen emulator (preview.py), which stands in for the
 * controller's screens. It sends "T x y down\n" back on a screen's connection;
 * that is turned into the controller's own touch messages. Only accepted from
 * this computer. */
#pragma once

static void rzx_emu_touch(int screen, int x, int y, int down) {
    static int held[3];
    if (x < 0 || x > 799 || y < 0 || y > 479) return;
#define RZX_EMU(s, n, v) rzx_midi_short((s) | (n) << 8 | (DWORD)(v) << 16)
    if (down && !held[screen]) RZX_EMU(0x96, 0x79 + screen, 127);
    if (down) {
        RZX_EMU(0xB6, 0x41 + screen, x >> 7);
        RZX_EMU(0xB6, 0x61 + screen, x & 127);
        RZX_EMU(0xB6, 0x4A + screen, y >> 7);
        RZX_EMU(0xB6, 0x6A + screen, y & 127);
    } else if (held[screen])
        RZX_EMU(0x96, 0x79 + screen, 0);
#undef RZX_EMU
    held[screen] = down;
}

static void rzx_emu_read(SOCKET s, int port) {
    u_long waiting = 0;
    struct sockaddr_in peer;
    int len = sizeof(peer);
    if (ioctlsocket(s, FIONREAD, &waiting) || !waiting) return;
    if (getpeername(s, (struct sockaddr *)&peer, &len) || (ntohl(peer.sin_addr.s_addr) >> 24) != 127) return;
    char in[2048];
    int n = recv(s, in, sizeof(in) - 1, 0);
    if (n <= 0) return;
    in[n] = 0;
    int screen = port == 45123 ? 1 : port == 45124 ? 0 : port == 45125 ? 2 : -1;
    for (char *line = in; screen >= 0 && line; line = strchr(line, '\n')) {
        int x, y, down;
        if (*line == '\n') line++;
        if (sscanf(line, "T %d %d %d", &x, &y, &down) == 3) rzx_emu_touch(screen, x, y, down != 0);
    }
}
