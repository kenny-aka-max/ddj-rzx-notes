/* rzx_find: finds the addresses version.dll needs in a running rekordbox of any
 * version and writes them to rzx.ini beside rekordbox.exe. Read-only towards rekordbox.
 *
 * Needs tracks loaded (two or more with different BPM is best). Asks for part of
 * each loaded track's title; or pass them: rzx_find --title1 abc --title2 def */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
static void rzx_log(const char *fmt, ...) { (void)fmt; }
#include "rzx_decks.h"

static HANDLE proc;
static uintptr_t mod_base;
static size_t mod_size;
static uintptr_t *slot_rva, *slot_val;   /* static slots that hold a heap pointer */
static size_t slots;

static DWORD find_rekordbox(void) {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 e = { sizeof(e) };
    DWORD pid = 0;
    for (BOOL ok = Process32First(s, &e); ok; ok = Process32Next(s, &e))
        if (!_stricmp(e.szExeFile, "rekordbox.exe")) pid = e.th32ProcessID;
    CloseHandle(s);
    return pid;
}

static int open_module(DWORD pid) {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    MODULEENTRY32 m = { sizeof(m) };
    if (s == INVALID_HANDLE_VALUE || !Module32First(s, &m)) return 0;
    mod_base = (uintptr_t)m.modBaseAddr;
    mod_size = m.modBaseSize;
    CloseHandle(s);
    proc = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    return proc != NULL;
}

/* every aligned pointer in the writable sections of the exe */
static int collect_slots(void) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    if (!rzx_rd(proc, mod_base, &dos, sizeof(dos)) || !rzx_rd(proc, mod_base + dos.e_lfanew, &nt, sizeof(nt))) return 0;
    uintptr_t at = mod_base + dos.e_lfanew + 24 + nt.FileHeader.SizeOfOptionalHeader;
    size_t cap = 0;
    for (int i = 0; i < nt.FileHeader.NumberOfSections; i++, at += sizeof(IMAGE_SECTION_HEADER)) {
        IMAGE_SECTION_HEADER h;
        if (!rzx_rd(proc, at, &h, sizeof(h)) || !(h.Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        for (size_t off = 0; off < h.Misc.VirtualSize; off += 4096) {
            uint64_t page[512];
            if (!rzx_rd(proc, mod_base + h.VirtualAddress + off, page, sizeof(page))) continue;
            for (int k = 0; k < 512; k++) {
                uint64_t v = page[k];
                if (v <= 0x10000 || v >= 0x7FFFFFFFFFFFULL || (v & 7) || (v >= mod_base && v < mod_base + mod_size)) continue;
                if (slots == cap) {
                    cap = cap ? cap * 2 : 65536;
                    slot_rva = realloc(slot_rva, cap * sizeof(*slot_rva));
                    slot_val = realloc(slot_val, cap * sizeof(*slot_val));
                }
                slot_rva[slots] = h.VirtualAddress + off + 8 * k;
                slot_val[slots++] = (uintptr_t)v;
            }
        }
    }
    return slots != 0;
}

typedef struct { int loaded; char path[520]; double grid_bpm; } Deck;
static Deck decks[4];

static int find_anlz(uintptr_t *found) {
    int best = 0;
    for (size_t s = 0; s < slots; s++) {
        char path[4][520] = {{0}};
        int n = 0;
        for (int d = 0; d < 4; d++) {
            rzx_str(proc, rzx_q(proc, rzx_q(proc, slot_val[s] + 8 + 8 * d) + 0x3F0), path[d], sizeof(path[d]));
            if (strstr(path[d], "ANLZ")) n++;
        }
        if (n > best) {
            best = n;
            *found = slot_rva[s];
            for (int d = 0; d < 4; d++) {
                decks[d].loaded = strstr(path[d], "ANLZ") != NULL;
                snprintf(decks[d].path, sizeof(decks[d].path), "%s", path[d]);
            }
        }
    }
    return best;
}

/* 2 = matches the beat grid exactly, 1 = within the tempo slider, 0 = no */
static int bpm_fits(uintptr_t obj, double grid) {
    float bpm = 0;
    long long samples = -1;
    if (!obj || !rzx_rd(proc, obj + 0x1A0, &bpm, 4) || !rzx_rd(proc, obj + 0x130, &samples, 8)) return 0;
    if (!(bpm > 30 && bpm < 400) || samples < 0 || samples > 44100LL * 3600) return 0;
    double r = bpm / grid - 1;
    if (r < 0) r = -r;
    return r < 0.0005 ? 2 : r <= 0.16 ? 1 : 0;
}

static int find_bpm(uintptr_t *found, uintptr_t *obj_off) {
    int best = 0;
    for (size_t s = 0; s < slots; s++) {
        uintptr_t entry[4][64];
        int have[4] = {0}, any = 0;
        for (int d = 0; d < 4; d++) {
            if (!decks[d].loaded || decks[d].grid_bpm <= 0) continue;
            uintptr_t e = rzx_q(proc, slot_val[s] + 8 * d);
            have[d] = e && rzx_rd(proc, e + 0x200, entry[d], sizeof(entry[d]));
            if (!have[d]) { any = 0; break; }
            any = 1;
        }
        if (!any) continue;
        for (int k = 0; k < 64; k++) {
            int score = 0, all = 1;
            for (int d = 0; d < 4 && all; d++) {
                if (!have[d]) continue;
                int f = bpm_fits(entry[d][k], decks[d].grid_bpm);
                all = f != 0;
                score += f;
            }
            if (all && score > best) { best = score; *found = slot_rva[s]; *obj_off = 0x200 + 8 * k; }
        }
    }
    return best;
}

/* does hay contain needle, ignoring case (any alphabet) */
static int contains(const char *hay, const char *needle) {
    wchar_t h[256], n[256];
    if (!MultiByteToWideChar(CP_UTF8, 0, hay, -1, h, 256) || !MultiByteToWideChar(CP_UTF8, 0, needle, -1, n, 256)) return 0;
    CharLowerW(h);
    CharLowerW(n);
    return n[0] && wcsstr(h, n) != NULL;
}

static int find_title(char want[4][256], RzxProfile *out) {
    static const uintptr_t P1[] = { 0xB8, 0x410 }, T0[] = { 0xE0, 0x168 }, T1[] = { 0x10, 0xF0 };
    for (size_t s = 0; s < slots; s++) {
        uintptr_t a = rzx_q(proc, slot_val[s] + 0x20);
        if (!a) continue;
        for (int i = 0; i < 2; i++) {
            uintptr_t b = rzx_q(proc, a + P1[i]);
            if (!b) continue;
            for (int j = 0; j < 2; j++)
                for (int k = 0; k < 2; k++) {
                    int asked = 0, right = 0;
                    for (int d = 0; d < 4; d++) {
                        if (!want[d][0]) continue;
                        asked++;
                        char title[256];
                        uintptr_t info = rzx_q(proc, b + (P1[i] == 0x410 ? 0x80 : 0) + 8 * d);
                        rzx_str(proc, rzx_q(proc, rzx_q(proc, info + T0[j]) + T1[k]), title, sizeof(title));
                        if (!contains(title, want[d])) break;
                        right++;
                    }
                    if (asked && right == asked) {
                        out->title = slot_rva[s];
                        out->title_path0 = 0x20;
                        out->title_path1 = P1[i];
                        out->title_tail0 = T0[j];
                        out->title_tail1 = T1[k];
                        out->artist = T1[k] == 0x10 ? 0x18 : 0;
                        return 1;
                    }
                }
        }
    }
    return 0;
}

/* four UiPlayers, each with a tempo range and five buttons of one widget class */
static int find_uiplayer(uintptr_t *found) {
    static const unsigned W[5] = { 0x838, 0x918, 0x938, 0x970, 0xA10 };
    for (size_t s = 0; s < slots; s++) {
        uintptr_t a = rzx_q(proc, slot_val[s] + 0x4C0);
        if (!a) continue;
        int good = 0;
        for (int d = 0; d < 4; d++, good++) {
            uintptr_t ui = rzx_q(proc, a + 0x50 + 8 * d), vt = 0;
            uint32_t range = 0;
            if (!ui || !rzx_rd(proc, ui + 0x50C, &range, 4) || (range != 6 && range != 10 && range != 16 && range != 100)) break;
            int k = 0;
            for (; k < 5; k++) {
                uintptr_t w = rzx_q(proc, ui + W[k]), v = rzx_q(proc, w);
                uint8_t state = 9;
                if (v < mod_base || v >= mod_base + mod_size || (vt && v != vt)) break;
                if (!rzx_rd(proc, w + 0x94, &state, 1) || state > 3) break;
                vt = v;
            }
            if (k < 5) break;
        }
        if (good == 4) { *found = slot_rva[s]; return 1; }
    }
    return 0;
}

static void ask(const char *prompt, char *out, int cap) {
    wchar_t w[256] = {0};
    DWORD n = 0;
    printf("%s", prompt);
    fflush(stdout);
    out[0] = 0;
    if (!ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), w, 255, &n, NULL)) return;
    while (n && (w[n - 1] == '\r' || w[n - 1] == '\n' || w[n - 1] == ' ')) n--;
    w[n] = 0;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL);
}

int main(void) {
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    DWORD pid = find_rekordbox();
    if (!pid) { puts("rekordbox is not running. Start it in Performance mode and load tracks."); return 1; }
    if (!open_module(pid) || !collect_slots()) { puts("Cannot read rekordbox (run as the same user)."); return 1; }

    RzxProfile p;
    memset(&p, 0, sizeof(p));
    puts("Load 4 different tracks, one on each deck (different titles and BPMs).");
    puts("Looking for loaded tracks...");
    int loaded = find_anlz(&p.anlz);
    if (!loaded) { puts("No loaded track found. Load a track on a deck and run again."); return 1; }
    printf("  found, on %d deck(s)\n", loaded);
    if (loaded < 4) puts("  NOTE: with fewer than 4 decks loaded the result is less certain.");
    for (int d = 0; d < 4; d++) {
        int n = 0;
        uint8_t *g = decks[d].loaded ? rzx_load_grid(decks[d].path, &n) : NULL;
        if (n > 0) decks[d].grid_bpm = (g[2] << 8 | g[3]) / 100.0;
        free(g);
    }

    puts("Looking for BPM and position...");
    int score = find_bpm(&p.bpm, &p.bpm_obj);
    printf(score ? "  found\n" : "  NOT found (are the tracks analysed?)\n");

    char want[4][256] = {{0}};
    int given = 0;
    for (int i = 1; i + 1 < argc; i++)
        if (!wcsncmp(argv[i], L"--title", 7) && argv[i][7] >= '1' && argv[i][7] <= '4') {
            WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, want[argv[i][7] - '1'], 256, NULL, NULL);
            given = 1;
        }
    for (int d = 0; d < 4 && !given; d++)
        if (decks[d].loaded) {
            char q[96];
            snprintf(q, sizeof(q), "Type the title (or part of it) of the track on deck %d: ", d + 1);
            ask(q, want[d], sizeof(want[d]));
        }
    puts("Looking for titles...");
    int titles = find_title(want, &p);
    printf(titles ? "  found\n" : "  NOT found (check the spelling)\n");

    puts("Looking for the deck controls...");
    int ui = find_uiplayer(&p.uiplayer);
    printf(ui ? "  found\n" : "  NOT found (switch rekordbox to 4 decks and run again)\n");

    RzxProfile classes;
    memset(&classes, 0, sizeof(classes));
    printf("  %d of %d rekordbox classes recognised\n", rzx_find_classes(proc, mod_base, &classes), RZX_NCLASSES);

    /* keep the settings already in rzx.ini, replace the addresses */
    rzx_dir_of(proc);
    char path[MAX_PATH], kept[64][128], name[32];
    int nkept = 0;
    unsigned long long v;
    FILE *f = fopen(rzx_file(path, "rzx.ini"), "r");
    while (f && nkept < 64 && fgets(kept[nkept], sizeof(kept[0]), f)) {
        int field = 0;
        if (sscanf(kept[nkept], " %31[a-z0-9_]=%llx", name, &v) == 2)
            for (int i = 0; i < RZX_NFIELDS; i++) field |= !strcmp(name, RZX_FIELDS[i].name);
        if (!field) nkept++;
    }
    if (f) fclose(f);
    f = fopen(path, "w");
    if (!f) { printf("Cannot write %s (install first)\n", path); return 1; }
    for (int i = 0; i < nkept; i++) fputs(kept[i], f);
    if (nkept && !strchr(kept[nkept - 1], '\n')) fputc('\n', f);
    /* every data field, so that nothing of the built-in 7.2.20 table is left over */
    const uintptr_t values[] = { p.bpm, p.anlz, p.title, p.uiplayer, p.bpm_obj, p.title_path0,
                                 p.title_path1, p.title_tail0, p.title_tail1, p.artist };
    for (int i = 0; i < 10; i++) fprintf(f, "%s=%llx\n", RZX_FIELDS[i].name, (unsigned long long)values[i]);
    fclose(f);
    printf("\nWritten to %s. Restart rekordbox to use it.\n", path);
    return score && titles && ui ? 0 : 2;
}
