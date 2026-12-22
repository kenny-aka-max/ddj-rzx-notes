/* Usage: decks_test PID MODULE_BASE_HEX - renders the three screens from a running rekordbox. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static void rzx_log(const char *fmt, ...) { (void)fmt; }   /* rzx_render.h's headers log */
#include "rzx_decks.h"

/* without rekordbox: ui_fake ANLZ-path ART-path */
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    static const char *T[4] = {"Demo Track 1", "Badman (original version)", "Mystline", "Ain't No Sunshine"};
    static const char *A[4] = {"Loopmasters", "Soundmurderer", "Nujabes", "Bill Withers"};
    for (int i = 0; i < 4; i++) {
        RzxDeck *d = &g_decks[i];
        snprintf(d->path, sizeof(d->path), "%s", argv[1]);
        snprintf(d->art, sizeof(d->art), "%s", argv[2]);
        d->wave = rzx_load_wave(d->path, &d->wave_n);
        d->grid = rzx_load_grid(d->path, &d->grid_n);
        d->loaded = d->wave_n > 0;
        d->pos = 30 + 11 * i; d->bpm = 128 - 9 * i; d->tempo_range = 6; d->quantize = 1; d->master = i == 1; d->sync = i < 2;
        d->cue = -1;
        for (int k = 0; k < 8; k++) d->hot[k] = -1;
        d->hot[0] = 25000; d->hot[1] = 48000; d->hot[2] = 70000;
        snprintf(d->note[0], 48, "Hook");
        d->mem_n = 3; d->mem[0] = 500; d->mem[1] = 60000; d->mem[2] = 120000;
        snprintf(d->title, sizeof(d->title), "%s", T[i]); snprintf(d->artist, sizeof(d->artist), "%s", A[i]);
        snprintf(d->key, sizeof(d->key), "Am");
    }
    printf("wave %d grid %d\n", g_decks[0].wave_n, g_decks[0].grid_n);
    g_fx.found = 1; g_fx.channel = 998;
    static const int fx[3] = {1, 3, 5};
    for (int k = 0; k < 3; k++) { g_fx.slot[k].effect = fx[k]; g_fx.slot[k].on = k == 0; snprintf(g_fx.slot[k].beat, 16, "1/2"); }
    g_browse.rows = 40; g_browse.sel = 3; g_browse.n = 13;
    for (int k = 0; k < 13; k++) { snprintf(g_browse.row[k].title, 128, "%s", T[k % 4]); snprintf(g_browse.row[k].artist, 96, "%s", A[k % 4]); g_browse.row[k].bpm = 12800; }
    static uint8_t buf[262144];
#define SHOT(name, port) do { unsigned n = rzx_render_screen(port, buf, sizeof(buf)); FILE *f = fopen(name, "wb"); \
    fwrite(buf, 1, n, f); fclose(f); printf("%s %u\n", name, n); } while (0)
    int dk = (int)g_side_deck[1];
    g_browse_at = 0;
    for (int v = 0; v < 4; v++) { char nm[16]; snprintf(nm, sizeof(nm), "mid%d.jpg", v); g_view = v; g_browse_at = 0; SHOT(nm, 45123); }
    g_sview[1] = 0; g_pads[dk] = 0; SHOT("pad.jpg", 45125);
    g_fxlist[1] = 2; SHOT("list.jpg", 45125); g_fxlist[1] = 0;
    g_sview[1] = 1; g_info2[1] = 0; SHOT("info1.jpg", 45125);
    g_info2[1] = 1; SHOT("info2.jpg", 45125);
    g_sview[1] = 3; g_xy_on[1] = 1; g_xy_x[1] = 560; g_xy_y[1] = 320; SHOT("combo.jpg", 45125);
    g_browse_at = GetTickCount() | 1;
    g_view = 0; SHOT("browse.jpg", 45123);
    return 0;
}
