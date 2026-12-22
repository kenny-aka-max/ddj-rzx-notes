/* Live frame rendering + JPEG encoding for the DDJ-RZX screens, replacing
 * the static test-pattern JPEGs in frames.h. First proof of a live,
 * per-frame-generated image: a solid background (one base color per
 * screen, same as before) with a moving white bar that sweeps across the
 * screen over a few seconds, visibly different every frame - confirms the
 * whole render->encode->send pipeline works before tackling real deck
 * content (waveforms, track info) from rekordbox's own in-process state.
 */
#ifndef RZX_RENDER_H
#define RZX_RENDER_H

#include <windows.h>
#include <stdint.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_ASSERT(x)
#include "stb_image_write.h"
#include "rzx_prodjlink.h"

#define RZX_FRAME_W 800
#define RZX_FRAME_H 480

typedef struct { uint8_t *buf; unsigned len; unsigned cap; } RzxJpegBuf;

static void rzx_jpeg_write_cb(void *context, void *data, int size) {
    RzxJpegBuf *jb = (RzxJpegBuf *)context;
    if (jb->len + (unsigned)size > jb->cap) return; /* drop if it would overflow */
    memcpy(jb->buf + jb->len, data, (unsigned)size);
    jb->len += (unsigned)size;
}

static void rzx_fill_rgb(uint8_t *rgb, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < w * h; i++) {
        rgb[i * 3 + 0] = r; rgb[i * 3 + 1] = g; rgb[i * 3 + 2] = b;
    }
}

static void rzx_draw_vbar(uint8_t *rgb, int w, int h, int x, int bar_w) {
    for (int yy = 0; yy < h; yy++) {
        for (int xx = x; xx < x + bar_w && xx < w; xx++) {
            if (xx < 0) continue;
            int idx = (yy * w + xx) * 3;
            rgb[idx + 0] = 255; rgb[idx + 1] = 255; rgb[idx + 2] = 255;
        }
    }
}

static uint8_t rzx_blend_to_white(uint8_t c, double t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    double v = c + (255.0 - c) * t;
    if (v > 255.0) v = 255.0;
    return (uint8_t)v;
}

/* Renders one live frame for a port's base color at the given animation
 * tick (e.g. milliseconds since start), JPEG-encodes it into out_buf
 * (caller-provided, out_cap bytes), and returns the encoded length, or 0
 * on failure. */
static unsigned rzx_render_live_frame(uint8_t base_r, uint8_t base_g, uint8_t base_b,
                                       DWORD tick_ms, uint8_t *out_buf, unsigned out_cap) {
    static uint8_t rgb[RZX_FRAME_W * RZX_FRAME_H * 3];

    LONG have_data = InterlockedCompareExchange(&g_rzx_beat.have_data, 0, 0);
    if (!have_data) {
        /* No Pro DJ Link beat data seen yet (e.g. rekordbox hasn't started
         * playing anything) - fall back to the original moving-bar test
         * pattern so the pipeline still visibly proves itself is live. */
        rzx_fill_rgb(rgb, RZX_FRAME_W, RZX_FRAME_H, base_r, base_g, base_b);
        unsigned period_ms = 4000;
        int x = (int)(((unsigned long long)(tick_ms % period_ms) * RZX_FRAME_W) / period_ms);
        rzx_draw_vbar(rgb, RZX_FRAME_W, RZX_FRAME_H, x, 20);
    } else {
        /* Beat-synced rendering, driven by rekordbox's own real Pro DJ Link
         * UDP broadcasts (finding 177) - no track content yet (no ID is
         * ever broadcast), but genuinely synced tempo/phase, not a canned
         * animation. */
        LONG interval = InterlockedCompareExchange(&g_rzx_beat.beat_interval_ms, 0, 0);
        LONG last_beat = InterlockedCompareExchange(&g_rzx_beat.last_beat_tick, 0, 0);
        LONG bb = InterlockedCompareExchange(&g_rzx_beat.beat_in_bar, 0, 0);
        if (interval <= 0) interval = 500;

        DWORD since_beat = tick_ms - (DWORD)last_beat;
        double progress = (double)since_beat / (double)interval;
        if (progress < 0) progress = 0;
        if (progress > 1) progress = 1;

        /* Flash brighter right on the beat, decaying over ~150ms; downbeat
         * (beat 1) flashes brighter than the other three. */
        double flash_window = 150.0;
        double flash = (since_beat < flash_window) ? (1.0 - (double)since_beat / flash_window) : 0.0;
        double flash_strength = (bb == 1) ? 0.85 : 0.5;
        double t = flash * flash_strength;

        uint8_t r = rzx_blend_to_white(base_r, t);
        uint8_t g = rzx_blend_to_white(base_g, t);
        uint8_t b = rzx_blend_to_white(base_b, t);
        rzx_fill_rgb(rgb, RZX_FRAME_W, RZX_FRAME_H, r, g, b);

        /* Progress bar sweeps across the screen once per beat interval,
         * so its speed tracks the real live BPM. */
        int x = (int)(progress * RZX_FRAME_W);
        rzx_draw_vbar(rgb, RZX_FRAME_W, RZX_FRAME_H, x, 16);
    }

    RzxJpegBuf jb = { out_buf, 0, out_cap };
    int ok = stbi_write_jpg_to_func(rzx_jpeg_write_cb, &jb, RZX_FRAME_W, RZX_FRAME_H, 3, rgb, 80);
    return ok ? jb.len : 0;
}

#endif
