/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ipu: the i.MX6 Image Processing Unit (/dev/mxc_ipu), which the DDJ-RZX
 * player opens and configures for its GUI's display paths.
 *
 * Observed lcdapp usage (findings 143/144):
 *   0xc0044903  IPU_ALLOC: fills a 28-byte ipu_fmt struct and mmaps it
 *   0x40884902  IPU_QUEUE_TASK: 136-byte task struct with three format
 *               pointers at task+0x88/0x8c/0x90 (fmt1=input RGBP/RGB565,
 *               fmt2=BGRA, fmt3=output RGBP/RGB565 copied to /dev/fbN).
 *               The display-mode manager only calls this in
 *               DISPMODE_REKORDBOX (renderer+0x208 set).
 *
 * The real IPU composites input video onto the output buffer.  The stand-in
 * emulates the common full-screen 800x480 RGBP path:
 *   - VirtualDJ DrawVideo JPEGs are decoded by lcdapp into fmt1 RGB565,
 *     which is copied fmt1 -> fmt3;
 *   - rekordbox 6 DrawImageAt frames land in fmt2 BGRA (32 bpp, alpha 0xff),
 *     so when fmt1 is empty and fmt2 carries data we convert fmt2 BGRA ->
 *     fmt2 output RGB565 into fmt3.
 * Any other ioctl is a no-op success.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../standin.h"

#define IPU_IOCTL_GET_FMT 0x80046a00
#define IPU_IOCTL_SET_FMT 0x40046a00
#define IPU_IOCTL_GET_CFG 0x80026a01
#define IPU_IOCTL_SET_CFG 0x40026a01
#define IPU_IOCTL_ALLOC   0xc0044903
#define IPU_IOCTL_QUEUE   0x40884902
#define IPU_FOURCC_RGBP   0x50424752u   /* 'RGBP' = RGB565 */
#define IPU_FOURCC_BGRA   0x41524742u   /* 'BGRA' = 32 bpp */

struct ipu_fmt_view {
    uint32_t active;
    uint32_t width;
    uint32_t height;
    uint32_t fourcc;
    uint32_t size;
    uint32_t size2;
    uint32_t buf;
};

static int queue_calls;

static void log_fmt(const char *tag, const void *p)
{
    const struct ipu_fmt_view *f = p;
    if (!p) {
        standin_log("standin ipu task %s=NULL\n", tag);
        return;
    }
    standin_log("standin ipu task %s=%p active=%u %ux%u fourcc=%08x size=%u buf=%08x first=%02x %02x %02x %02x\n",
                tag, p, f->active, f->width, f->height, f->fourcc,
                f->size, f->buf,
                f->buf ? ((const uint8_t *)(uintptr_t)f->buf)[0] : 0,
                f->buf ? ((const uint8_t *)(uintptr_t)f->buf)[1] : 0,
                f->buf ? ((const uint8_t *)(uintptr_t)f->buf)[2] : 0,
                f->buf ? ((const uint8_t *)(uintptr_t)f->buf)[3] : 0);
}

static int buf_nonzero(const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (p[i]) {
            return 1;
        }
    }
    return 0;
}

static void bgra_to_rgb565(uint16_t *dst, const uint8_t *src, size_t pixels)
{
    size_t i;
    for (i = 0; i < pixels; i++) {
        uint8_t b = src[4 * i + 0];
        uint8_t g = src[4 * i + 1];
        uint8_t r = src[4 * i + 2];
        dst[i] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

static int ipu_queue_task(void *arg)
{
    uint8_t *task = arg;
    void *p1, *p2, *p3;
    int mode = 0;   /* 1 = fmt1 RGB565 -> fmt3, 2 = fmt2 BGRA -> fmt3 */

    if (!task) {
        return 0;
    }
    memcpy(&p1, task + 0x88, sizeof(p1));
    memcpy(&p2, task + 0x8c, sizeof(p2));
    memcpy(&p3, task + 0x90, sizeof(p3));
    queue_calls++;

    const struct ipu_fmt_view *f1 = p1;
    const struct ipu_fmt_view *f2 = p2;
    const struct ipu_fmt_view *f3 = p3;
    int f1_ok = f1 && f1->buf && f1->width == 800 && f1->height == 480 &&
                f1->fourcc == IPU_FOURCC_RGBP && f1->size >= 768000;
    int f2_ok = f2 && f2->buf && f2->width == 800 && f2->height == 480 &&
                f2->fourcc == IPU_FOURCC_BGRA && f2->size >= 1536000;
    int f3_ok = f3 && f3->buf && f3->width == 800 && f3->height == 480 &&
                f3->fourcc == IPU_FOURCC_RGBP && f3->size >= 768000;

    if (f3_ok) {
        if (f1_ok && buf_nonzero((const uint8_t *)(uintptr_t)f1->buf, 768000)) {
            mode = 1;
        } else if (f2_ok && buf_nonzero((const uint8_t *)(uintptr_t)f2->buf, 1536000)) {
            mode = 2;
        }
    }

    if (queue_calls <= 6 || (queue_calls % 120) == 0) {
        standin_log("standin ipu QUEUE_TASK #%d arg=%p p1=%p p2=%p p3=%p\n",
                    queue_calls, arg, p1, p2, p3);
        log_fmt("fmt1", p1);
        log_fmt("fmt2", p2);
        log_fmt("fmt3", p3);
        if (mode == 1) {
            standin_log("standin ipu task copy RGB565 (%08x -> %08x, %u bytes)\n",
                        f1->buf, f3->buf, f1->size);
        } else if (mode == 2) {
            standin_log("standin ipu task convert BGRA->RGB565 (%08x -> %08x, 800x480)\n",
                        f2->buf, f3->buf);
        } else {
            standin_log("standin ipu task %s\n", f3_ok ? "clear to black" : "SKIP");
        }
    }

    if (!f3_ok) {
        return 0;
    }
    if (mode == 1) {
        memcpy((uint8_t *)(uintptr_t)f3->buf,
               (const uint8_t *)(uintptr_t)f1->buf, 768000);
    } else if (mode == 2) {
        bgra_to_rgb565((uint16_t *)(uintptr_t)f3->buf,
                       (const uint8_t *)(uintptr_t)f2->buf, 800u * 480u);
    } else {
        memset((uint8_t *)(uintptr_t)f3->buf, 0, 768000);
    }
    return 0;
}

static int ipu_ioctl(StandinDev *d, unsigned long req, void *arg)
{
    if (req == IPU_IOCTL_ALLOC && d->reads < 40) {
        standin_log("standin %s ioctl ALLOC %#lx\n", d->row->path, req);
    } else if (d->reads++ < 4) {
        standin_log("standin %s ioctl %#lx\n", d->row->path, req);
    }
    switch (req) {
    case IPU_IOCTL_GET_FMT:
        *(uint32_t *)arg = 4;
        return 0;
    case IPU_IOCTL_SET_FMT:
        return 0;
    case IPU_IOCTL_GET_CFG:
        *(uint16_t *)arg = 1;
        return 0;
    case IPU_IOCTL_SET_CFG:
        return 0;
    case IPU_IOCTL_ALLOC:
        return 0;
    case IPU_IOCTL_QUEUE:
        return ipu_queue_task(arg);
    default:
        return 0;
    }
}

static void *ipu_mmap(StandinDev *d, void *addr, size_t len, int prot)
{
    void *buf = calloc(1, len ? len : 1);
    if (d->reads++ < 6) {
        standin_log("standin %s mmap len=%zu -> %p\n", d->row->path, len, buf);
    }
    return buf;
}

const StandinKind standin_ipu = {
    .kind = "ipu",
    .ioctl = ipu_ioctl,
    .mmap = ipu_mmap,
};
