/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * spidev: a raw Linux /dev/spidev<N>.<C> node, as the DDJ-RZX player uses it
 * to bridge to its AM3352 RTOS over SPI. The stand-in answers the ioctls a
 * spidev client sends:
 *
 *   SPI_IOC_RD_MODE etc.          mode / bits-per-word / speed queries
 *   0x40206b00                    one SPI transfer, {u32 tx_buf, u32 pad,
 *                                 u32 rx_buf, u32 pad, u32 len, ...}: the
 *                                 RX buffer is filled with the bridge's
 *                                 response frame (the panel's state), so the
 *                                 player's panel-poll loop advances.
 *
 * The response frame (findings 94/95/97): 64 bytes, byte-swapped in 32-bit
 * words. Byte 0 carries the play/transport state, bytes 1-2 the faders and
 * knobs, bytes 3-11 the pads/buttons/jog. A bit that CHANGES between two
 * polls triggers an edge-driven UI event in the player (FUN_0002e4e0 etc.).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include "../standin.h"

/* Debug probes for the parser interaction (findings 119-121):
 * - a fatal-signal handler logging the faulting PC/LR/SP, so a SIGSEGV or
 *   SIGILL inside the player is visible on the serial console;
 * - a watchdog thread reporting that the player is still alive and how many
 *   bridge transfers it has made (a stall means the parser thread hung). */
static volatile unsigned spidev_reads;
static volatile int spidev_watch_started;

static void fatal_signal(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = (ucontext_t *)ctx;
    char buf[640];
    /* glibc's mcontext_t layout is per-arch: 32-bit ARM names each register
     * (arm_pc, arm_sp, ...), while aarch64 keeps them in a regs[] array with
     * pc/sp as separate fields and LR as regs[30]. The stand-in's GUEST_ARCH
     * is arm64 for the DDJ-RZX (arm only for the older, 32-bit i.MX6 players
     * this framework also supports), so both must compile. */
#if defined(__aarch64__)
    unsigned long *sp = (unsigned long *)uc->uc_mcontext.sp;
    unsigned long pc = uc->uc_mcontext.pc;
    unsigned long lr = uc->uc_mcontext.regs[30];
    unsigned long r0 = uc->uc_mcontext.regs[0];
    unsigned long r1 = uc->uc_mcontext.regs[1];
    unsigned long r2 = uc->uc_mcontext.regs[2];
    unsigned long r3 = uc->uc_mcontext.regs[3];
#else
    unsigned long *sp = (unsigned long *)uc->uc_mcontext.arm_sp;
    unsigned long pc = uc->uc_mcontext.arm_pc;
    unsigned long lr = uc->uc_mcontext.arm_lr;
    unsigned long r0 = uc->uc_mcontext.arm_r0;
    unsigned long r1 = uc->uc_mcontext.arm_r1;
    unsigned long r2 = uc->uc_mcontext.arm_r2;
    unsigned long r3 = uc->uc_mcontext.arm_r3;
#endif
    int n = snprintf(buf, sizeof(buf),
                     "standin spidev FATAL sig=%d pc=0x%08lx lr=0x%08lx sp=0x%08lx addr=%p r0=0x%08lx r1=0x%08lx r2=0x%08lx r3=0x%08lx\n",
                     sig, pc, lr, (unsigned long)sp, si ? si->si_addr : 0,
                     r0, r1, r2, r3);
    if (n > 0) {
        (void)!write(2, buf, (size_t)n);
    }
    for (int i = 0; i < 24; i += 4) {
        unsigned long a = 0, b = 0, c = 0, d = 0;
        if (sp) {
            a = sp[i]; b = sp[i + 1]; c = sp[i + 2]; d = sp[i + 3];
        }
        n = snprintf(buf, sizeof(buf),
                     "standin spidev stack[%02d]: %08lx %08lx %08lx %08lx\n",
                     i, a, b, c, d);
        if (n > 0) {
            (void)!write(2, buf, (size_t)n);
        }
    }
    _exit(128 + sig);
}

static void *spidev_watchdog(void *arg)
{
    (void)arg;
    for (;;) {
        sleep(3);
        standin_log("standin spidev watchdog: alive, reads=%u\n", spidev_reads);
    }
    return NULL;
}

__attribute__((constructor)) static void spidev_debug_init(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = fatal_signal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    if (!spidev_watch_started) {
        pthread_t t;
        spidev_watch_started = 1;
        if (pthread_create(&t, NULL, spidev_watchdog, NULL) == 0) {
            pthread_detach(t);
        }
    }
}

/* asm-generic ioctl.h on ARM: _IOC_READ=2, _IOC_WRITE=1, size at bit 16. */
#define SPI_IOC_RD_MODE 0x80016b01
#define SPI_IOC_WR_MODE 0x40016b01
#define SPI_IOC_RD_LSB_FIRST 0x80016b02
#define SPI_IOC_WR_LSB_FIRST 0x40016b02
#define SPI_IOC_RD_BITS_PER_WORD 0x80016b03
#define SPI_IOC_WR_BITS_PER_WORD 0x40016b03
#define SPI_IOC_RD_MAX_SPEED_HZ 0x80046b04
#define SPI_IOC_WR_MAX_SPEED_HZ 0x40046b04
#define SPI_IOC_RD_MODE32 0x80046b05
#define SPI_IOC_WR_MODE32 0x40046b05

/* SPI_IOC_MESSAGE(1) = _IOW('k',0,char[32]) with WRITE=1: 0x40206b00. */
#define SPI_TRANSFER_IO 0x40206b00

/* CRC-16/X-25 over the response, as FUN_00039da8 computes it. */
static uint16_t crc_x25(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xffff;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
        }
    }
    return crc;
}

/* ---- Scenario sweep (findings 121-123) --------------------------------
 * Enabled by the spidev row's args ("sweep=1 hold=1800 warmup=5000").
 * Every hold milliseconds the virtual panel presents the next scenario
 * from the table below, and logs "standin spidev SCEN <n>/<count>" as
 * soon as it starts, so a host harness tailing the serial log can take a
 * screenshot of each one. Without sweep=1 the stand-in keeps the older
 * idle/toggling frame. */
#define SWEEP_COUNT 41
static const char *const sweep_names[SWEEP_COUNT] = {
    [0] = "idle",
    [1] = "state=1 (b3&3)",
    [2] = "state=2 (b2&4)",
    [3] = "state=3 (b2&8)",
    [4] = "state=4 (b2&0x80)",
    [5] = "2e508=1 (b2&3)",
    [6] = "2e508=2 (b2&3)",
    [7] = "2e508=3 (b2&3)",
    [8] = "2e508=4 (b3&4)",
    [9] = "2e508=5 (b3&8)",
    [10] = "2e508=6 (b3&0x10)",
    [11] = "37a0c=1 (b2 bits4-6)",
    [12] = "37a0c=2 (b2 bits4-6)",
    [13] = "37a0c=3 (b2 bits4-6)",
    [14] = "37a0c=5 (b2 bits4-6)",
    [15] = "b1=0xa5 special",
    [16] = "2e660 idx0 (b9=0x10)",
    [17] = "2e660 idx1 (b9=0x20)",
    [18] = "2e660 idx2 (b9=0x40)",
    [19] = "2e660 idx3 (b9=0x80)",
    [20] = "2e610 idx0=1 (b8=0x01)",
    [21] = "2e610 idx1=1 (b8=0x04)",
    [22] = "2e610 idx2=1 (b8=0x10)",
    [23] = "2e610 idx2=2 (b8=0x20)",
    [24] = "2e610 idx3=1 (b8=0x40)",
    [25] = "2e610 idx3=2 (b8=0x80)",
    [26] = "2e6b0 idx0=1 (b10=0x40)",
    [27] = "2e6b0 idx1=1 (b10=0x80)",
    [28] = "2e5a0 A b8=1 (b9=0x01)",
    [29] = "2e5a0 A b16=1 (b10=0x01)",
    [30] = "2e5a0 B b9=1 (b9=0x02)",
    [31] = "2e5a0 B b17=1 (b10=0x02)",
    [32] = "2e530 idx0 flag1 val1",
    [33] = "2e530 idx0 flag1 val0",
    [34] = "2e530 idx1 flag1 val1",
    [35] = "2e530 idx1 flag1 val0",
    [36] = "2e710 flag1 val1",
    [37] = "2e710 flag1 val0x1234",
    [38] = "2e710 flag0 val1",
    [39] = "2e7a8 data b14..=0x01",
    [40] = "faders word1=0x3f",
};

static int sweep_enabled = -1;
static unsigned sweep_hold_ms = 2000;
static unsigned sweep_warmup_ms = 5000;
static struct timespec sweep_t0;
static int sweep_last = -1;

static void put_le16(uint8_t *o, unsigned off, unsigned v)
{
    o[off] = (uint8_t)v;
    o[off + 1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *o, unsigned off, uint32_t v)
{
    o[off] = (uint8_t)v;
    o[off + 1] = (uint8_t)(v >> 8);
    o[off + 2] = (uint8_t)(v >> 16);
    o[off + 3] = (uint8_t)(v >> 24);
}

static void fill_sweep(int scen, uint8_t *out, unsigned n)
{
    if (n < 0x20) {
        return;
    }
    switch (scen) {
    case 1:  out[3] = 0x01; break;                       /* byte3&3 -> state 1 */
    case 2:  out[2] = 0x04; break;                       /* byte2&4 -> state 2 */
    case 3:  out[2] = 0x08; break;                       /* byte2&8 -> state 3 */
    case 4:  out[2] = 0x80; break;                       /* byte2&0x80 -> state 4 */
    case 5:  out[2] = 0x01; break;                       /* FUN_2e508 value 1 */
    case 6:  out[2] = 0x02; break;                       /* FUN_2e508 value 2 */
    case 7:  out[2] = 0x03; break;                       /* FUN_2e508 value 3 */
    case 8:  out[3] = 0x04; break;                       /* FUN_2e508 value 4 */
    case 9:  out[3] = 0x08; break;                       /* FUN_2e508 value 5 */
    case 10: out[3] = 0x10; break;                       /* FUN_2e508 value 6 */
    case 11: out[2] = 0x10; break;                       /* word0 bits20-22 = 1 */
    case 12: out[2] = 0x20; break;                       /* = 2 */
    case 13: out[2] = 0x40; break;                       /* = 3 */
    case 14: out[2] = 0x50; break;                       /* = 5 */
    case 15: out[1] = 0xa5; break;                       /* special byte1 path */
    case 16: out[9] = 0x10; break;                       /* FUN_2e660 idx0=1 */
    case 17: out[9] = 0x20; break;                       /* idx1=1 */
    case 18: out[9] = 0x40; break;                       /* idx2=1 */
    case 19: out[9] = 0x80; break;                       /* idx3=1 */
    case 20: out[8] = 0x01; break;                       /* FUN_2e610 idx0=1 */
    case 21: out[8] = 0x04; break;                       /* idx1=1 */
    case 22: out[8] = 0x10; break;                       /* idx2=1 */
    case 23: out[8] = 0x20; break;                       /* idx2=2 */
    case 24: out[8] = 0x40; break;                       /* idx3=1 */
    case 25: out[8] = 0x80; break;                       /* idx3=2 */
    case 26: out[10] = 0x40; break;                      /* FUN_2e6b0 idx0=1 */
    case 27: out[10] = 0x80; break;                      /* idx1=1 */
    case 28: out[9] = 0x01; break;                       /* FUN_2e5a0 A byte8 */
    case 29: out[10] = 0x01; break;                      /* A bit16 */
    case 30: out[9] = 0x02; break;                       /* B bit9 */
    case 31: out[10] = 0x02; break;                      /* B bit17 */
    case 32: out[11] = 0x01; put_le32(out, 12, 1); break;
    case 33: out[11] = 0x01; put_le32(out, 12, 0); break;
    case 34: out[11] = 0x02; put_le32(out, 16, 1); break;
    case 35: out[11] = 0x02; put_le32(out, 16, 0); break;
    case 36: out[3] = 0x80; put_le16(out, 6, 1); break;
    case 37: out[3] = 0x80; put_le16(out, 6, 0x1234); break;
    case 38: put_le16(out, 6, 1); break;
    case 39: for (unsigned i = 0x14; i < 0x1c && i < n; i++) out[i] = 0x01; break;
    case 40: out[4] = 0x3f; break;
    default: break;
    }
}

/* CRC + word swap shared by both frame styles. */
static void finish_frame(uint8_t *out, unsigned n)
{
    if (n >= 0xe6) {
        uint16_t c = crc_x25(out, 0xe4);
        out[0xe4] = (uint8_t)(c & 0xff);
        out[0xe5] = (uint8_t)(c >> 8);
    }
    for (unsigned i = 0; i + 4 <= n; i += 4) {
        uint8_t t;
        t = out[i];     out[i]     = out[i + 3]; out[i + 3] = t;
        t = out[i + 1]; out[i + 1] = out[i + 2]; out[i + 2] = t;
    }
}

/* Build a 208-byte (0xd0) menu/utility table record inside the bridge
 * response at offset 0x14 (parser layout): the AM3352 sends the table as a
 * triplet of record kinds 1,2,3 (byte0 = 0x13/0x23/0x33).  Each record
 * carries up to five 40-byte row blocks:
 *   +0: high nibble = row number 1..14 (0/15 = skipped), low nibble flags
 *   +1..+25: 25-byte text1 (NUL-terminated)
 *   +26..+39: 14-byte text2
 * Rows accumulate in the current staging table; the parser sets header byte
 * table+7+kind, and 0x32de0 only swaps the double buffer once all three
 * flags (table+8..+10) are set. */
static void fill_utility_record(uint8_t *out, unsigned n, unsigned kind,
                                int flag_probe)
{
    static const char *const labels[14] = {
        "DDJ-RZX UTILITY", "MIDI MODE", "CROSS FADER CUT", "MASTER ATT.",
        "BOOTH ATT.", "PEAK LIMITER", "MASTER OUT", "BOOTH OUT",
        "MIC LOW CUT", "TALK OVER", "JOG BRIGHTNESS", "LCD BRIGHTNESS",
        "DEMO / SCREEN SAVER", "AUTO STANDBY",
    };
    static const char *const values[14] = {
        "TEST", "AUTO", "OFF", "0dB", "0dB", "OFF", "STEREO", "STEREO",
        "OFF", "NORMAL", "5", "5", "OFF", "OFF",
    };
    if (n < 0xe4) {
        return;
    }
    uint8_t *r = out + 0x14;
    memset(r, 0, 0xd0);
    r[0] = (uint8_t)((kind << 4) | 0x03);
    unsigned first = (kind - 1) * 5;      /* rows first..first+4 (0-based) */
    for (unsigned blk = 0; blk < 5; blk++) {
        unsigned row0 = first + blk;      /* 0-based row 0..13 */
        if (row0 >= 14) {
            break;
        }
        uint8_t *b = r + 8 + blk * 40;
        uint8_t flags = 0;
        if (flag_probe) {
            if (row0 == 2) flags = 0x1;       /* row+8 = 1 */
            else if (row0 == 3) flags = 0x2;  /* row+8 = 2 */
            else if (row0 == 4) flags = 0x4;  /* row+5 = 1 */
            else if (row0 == 5) flags = 0x8;  /* row+4 = 1 */
            else if (row0 == 6) flags = 0xf;  /* all flag bits */
        }
        b[0] = (uint8_t)(((row0 + 1) << 4) | flags);
        const char *s1 = labels[row0];
        const char *s2 = values[row0];
        size_t l1 = strlen(s1), l2 = strlen(s2);
        if (l1 > 24) l1 = 24;
        if (l2 > 13) l2 = 13;
        memcpy(b + 1, s1, l1);
        memcpy(b + 26, s2, l2);
    }
}

/* The bridge response, byte-swapped in 32-bit words (FUN_00035ef4).
 * The frame is built in the PARSER's layout and each 32-bit word is
 * byte-reversed for the wire, since the player byte-swaps the received
 * buffer before the parser reads it (findings 120-121). */
static void build_response(StandinDev *d, uint8_t *out, unsigned n)
{
    if (sweep_enabled < 0) {
        sweep_enabled = standin_arg_ul(d->row, "sweep", 0) != 0;
        if (sweep_enabled) {
            sweep_hold_ms = (unsigned)standin_arg_ul(d->row, "hold", 2000);
            sweep_warmup_ms = (unsigned)standin_arg_ul(d->row, "warmup", 5000);
            if (sweep_hold_ms < 200) {
                sweep_hold_ms = 200;
            }
        }
    }
    /* Static stock boot frame: normal MODE_NORMAL / idle, no USB-connected
     * flag and no synthetic sweep toggles. */
    if (standin_arg_ul(d->row, "stock", 0)) {
        memset(out, 0, n);
        out[1] = 0x40;                 /* idle fader */
        finish_frame(out, n);
        return;
    }
    /* Static MODE_UTILITY test: mode state 2 (byte2 bit2) plus the cyclic
     * 208-byte menu record triplet at frame+0x14. */
    if (standin_arg_ul(d->row, "utility", 0)) {
        memset(out, 0, n);
        out[1] = 0x40;                 /* idle fader */
        out[2] = 0x04;                 /* FUN_2e4e0 -> MODE_UTILITY (2) */
        unsigned kind = 1 + (d->reads / 80) % 3;
        fill_utility_record(out, n, kind,
                            standin_arg_ul(d->row, "utility_flags", 0) != 0);
        finish_frame(out, n);
        return;
    }
    if (sweep_enabled) {
        struct timespec now;
        if (sweep_t0.tv_sec == 0 && sweep_t0.tv_nsec == 0) {
            clock_gettime(CLOCK_MONOTONIC, &sweep_t0);
        }
        clock_gettime(CLOCK_MONOTONIC, &now);
        long elapsed = (now.tv_sec - sweep_t0.tv_sec) * 1000L
                     + (now.tv_nsec - sweep_t0.tv_nsec) / 1000000L;
        long ms = elapsed - (long)sweep_warmup_ms;
        int scen = 0;
        if (ms >= 0) {
            scen = (int)((ms / (long)sweep_hold_ms) % SWEEP_COUNT);
            if (scen != sweep_last) {
                sweep_last = scen;
                standin_log("standin spidev SCEN %d/%d name=%s poll=%u t=%ld.%03ld\n",
                            scen, SWEEP_COUNT, sweep_names[scen], d->reads,
                            (long)now.tv_sec, now.tv_nsec / 1000000);
            }
        }
        memset(out, 0, n);
        fill_sweep(scen, out, n);
        if (standin_arg_ul(d->row, "usbconnected", 0)) {
            out[11] |= 0x01;        /* FUN_2e530 idx0 flag=1 */
            put_le32(out, 12, 1);   /* USB state value */
        }
        finish_frame(out, n);
        return;
    }
    /* Idle state: play=0, faders/knobs centred, no pads pressed. */
    memset(out, 0, n);
    out[1] = 0x40; /* one fader at mid (parser layout) */
    if (standin_arg_ul(d->row, "usbconnected", 0)) {
        /* Probe mode: keep the response static so UI mode/pad edges do not
         * confound the network screen test. */
        out[11] |= 0x01;        /* FUN_2e530 idx0 flag=1 */
        /* Display-mode manager treats low 12 bits == 0xfff as the
         * rekordbox/video state (DISPMODE_REKORDBOX); with 1 lcdapp stays
         * in DISPMODE_MIDI and silently discards network video frames. */
        put_le32(out, 12, 0xfff);
    } else {
        /* Toggle play state 0 <-> 3 every 700 polls and a pad bit every 350
         * polls to exercise the edge-driven state handlers. */
        if ((d->reads / 700) & 1) {
            out[2] |= 0x08;   /* play state 3 */
        }
        if ((d->reads / 350) & 1) {
            out[9] = 0x80;   /* pad 3 bit */
        }
    }
    finish_frame(out, n);
}

static void spidev_open(StandinDev *d)
{
    memset(d->rx, 0, sizeof(d->rx));
}

static void do_transfer(StandinDev *d, void *arg)
{
    uint32_t *w = (uint32_t *)arg;
    uint32_t tx = w[0];
    uint32_t rx = w[2];
    uint32_t len = w[4];
    /* The player requests the full bridge frame (0xe8 = 232 bytes:
     * FUN_00035948 copies 0xe8 bytes of response). Serve it all — an
     * earlier 64-byte cap truncated the frame and left the parser's
     * panel state stale. */
    if (len > 512) {
        len = 512;
    }
    spidev_reads = d->reads;
    if (d->reads++ < 40) {
        standin_log("standin %s transfer tx=%p rx=%p len=%u\n",
                    d->row->path, (void *)(uintptr_t)tx, (void *)(uintptr_t)rx, len);
    }
    if (d->reads % 3500 == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        standin_log("standin %s poll #%u at %ld.%03ld s\n", d->row->path, d->reads,
                    (long)ts.tv_sec, ts.tv_nsec / 1000000);
    }
    if (tx && d->reads < 30) {
        char hex[3 * 64 + 1] = "";
        const uint8_t *p = (const uint8_t *)(uintptr_t)tx;
        for (unsigned i = 0; i < len && i < 64; i++) {
            sprintf(hex + 3 * i, "%02x ", p[i]);
        }
        standin_log("standin %s TX[%u]: %s\n", d->row->path, len, hex);
    }
    if (rx) {
        uint8_t frame[512];
        build_response(d, frame, len);
        memcpy((void *)(uintptr_t)rx, frame, len);
        if (d->reads < 10) {
            char hex[3 * 64 + 1] = "";
            for (unsigned i = 0; i < len && i < 64; i++) {
                sprintf(hex + 3 * i, "%02x ", frame[i]);
            }
            standin_log("standin %s RX[%u]: %s\n", d->row->path, len, hex);
        }
    }
}

static int spidev_ioctl(StandinDev *d, unsigned long req, void *arg)
{
    switch (req) {
    case SPI_IOC_RD_MODE:
        *(uint8_t *)arg = 0;
        return 0;
    case SPI_IOC_WR_MODE:
        return 0;
    case SPI_IOC_RD_LSB_FIRST:
        *(uint8_t *)arg = 0;
        return 0;
    case SPI_IOC_WR_LSB_FIRST:
        return 0;
    case SPI_IOC_RD_BITS_PER_WORD:
        *(uint8_t *)arg = 8;
        return 0;
    case SPI_IOC_WR_BITS_PER_WORD:
        return 0;
    case SPI_IOC_RD_MAX_SPEED_HZ:
        *(uint32_t *)arg = 10000000;
        return 0;
    case SPI_IOC_WR_MAX_SPEED_HZ:
        return 0;
    case SPI_IOC_RD_MODE32:
        *(uint32_t *)arg = 0;
        return 0;
    case SPI_IOC_WR_MODE32:
        return 0;
    case SPI_TRANSFER_IO:
        do_transfer(d, arg);
        return 0;
    default:
        return -1;
    }
}

const StandinKind standin_spidev = {
    .kind = "spidev",
    .open = spidev_open,
    .ioctl = spidev_ioctl,
};
