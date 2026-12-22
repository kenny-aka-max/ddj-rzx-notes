/* Usage: decks_test PID MODULE_BASE_HEX - renders the three screens from a running rekordbox. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static void rzx_log(const char *fmt, ...) { (void)fmt; }   /* rzx_render.h's headers log */
#include "rzx_decks.h"

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    HANDLE p = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, (DWORD)atoi(argv[1]));
    if (p) rzx_dir_of(p);
    if (!p || !rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16))) { puts("read failed"); return 1; }
    for (int w = 0; w < 200 && (!g_cue_array || !g_fx_panel); w++) Sleep(100);
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    for (int w = 0; w < 300 && !g_rows_n[g_rows_live]; w++) Sleep(100);
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    printf("rows %ld; deck 2 colours:", g_rows_n[g_rows_live]);
    for (int k = 0; k < 8; k++) printf(" %d", g_decks[1].hot_color[k]);
    printf("\n");
    printf("fx found=%d effect=%d on=%d ch=%d beat=%s\n", g_fx.found, g_fx.effect, g_fx.on, g_fx.channel, g_fx.beat);
    for (int i = 0; i < 4; i++)
        printf("cues %d: cue=%.0f A=%.0f B=%.0f\n", i + 1, g_decks[i].cue, g_decks[i].hot[0], g_decks[i].hot[1]);
    for (int i = 0; i < 4; i++)
        printf("%d loaded=%d bpm=%.2f pos=%.2f wave=%d %s\n", i + 1, g_decks[i].loaded,
               g_decks[i].bpm, g_decks[i].pos, g_decks[i].wave_n, g_decks[i].title);
    static uint8_t buf[262144];
#define SHOT(name, port) do { unsigned n = rzx_render_screen(port, buf, sizeof(buf)); FILE *f = fopen(name, "wb"); \
    fwrite(buf, 1, n, f); fclose(f); printf("%s %u\n", name, n); } while (0)
    for (int w = 0; w < 900 && !g_lists_n[g_rows_live]; w++) Sleep(100);
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    for (int w = 0; w < 600 && !g_release_panel; w++) { Sleep(100); if (w % 20 == 0) rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16)); }
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    printf("release %llx '%s'\n", (unsigned long long)g_release_panel, g_fx.release);
    printf("lists %ld\n", g_lists_n[g_rows_live]);
    for (int i = 0; i < g_lists_n[g_rows_live]; i++) if (g_lists[g_rows_live][i].path[0]) printf("named list: %d memory %d hot %s\n", g_lists[g_rows_live][i].mem_n, g_lists[g_rows_live][i].hot_n, g_lists[g_rows_live][i].path);
    for (int i = 0; i < 4; i++) printf("deck %d path %s\n", i + 1, g_decks[i].path);
    for (int i = 0; i < 4; i++) for (int m = 0; m < g_decks[i].mem_n; m++) printf("deck %d memory %.0f '%s'\n", i + 1, g_decks[i].mem[m], g_decks[i].mem_note[m]);
    for (int w = 0; w < 300 && !g_browse_records; w++) { Sleep(100); if (w % 20 == 0) rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16)); }
    Sleep(6000);
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    for (int i = 0; i < 4; i++) printf("details %d '%s' '%s' %d '%s'\n", i + 1, g_decks[i].genre, g_decks[i].album, g_decks[i].rating, g_decks[i].comment);
    int dk = (int)g_side_deck[1];
    g_browse_at = 0;
    for (int v = 0; v < 4; v++) { char nm[16]; snprintf(nm, sizeof(nm), "mid%d.jpg", v); g_view = v; g_browse_at = 0; SHOT(nm, 45123); }
    g_sview[1] = 0; g_pads[dk] = 1; SHOT("padfx.jpg", 45125); g_pads[dk] = 3; SHOT("sampler.jpg", 45125); g_pads[dk] = 0; SHOT("pad.jpg", 45125);
    g_sview[0] = 0; g_pads[0] = 1; SHOT("padfx1.jpg", 45124); g_pads[0] = 3; SHOT("sampler1.jpg", 45124);
    g_fxlist[1] = 2; SHOT("list.jpg", 45125); g_fxlist[1] = 0;
    g_sview[1] = 1; g_info2[1] = 0; SHOT("info1.jpg", 45125);
    g_info2[1] = 1; SHOT("info2.jpg", 45125);
    g_sview[1] = 3; g_xy_on[1] = 1; g_xy_x[1] = 560; g_xy_y[1] = 320; SHOT("combo.jpg", 45125);
    for (int w = 0; w < 300 && !g_browse_list; w++) { Sleep(100); if (w % 20 == 0) rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16)); }
    g_browse_at = GetTickCount() | 1;
    rzx_read_decks(p, (uintptr_t)strtoull(argv[2], NULL, 16));
    g_view = 0; SHOT("browse.jpg", 45123);
    return 0;
}
