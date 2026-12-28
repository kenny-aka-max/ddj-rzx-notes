/* Everything that depends on the rekordbox version, in one place.
 *
 * Static data addresses come from the built-in table below. Class vtables are
 * looked up by the class names rekordbox.exe keeps (MSVC RTTI), so they follow
 * an update by themselves. "name=hex" lines in rzx.ini (names as in
 * RZX_FIELDS) override either; what is in use is written to the log.
 * Field offsets inside objects are still in the code that reads them. */
#pragma once
#include <stddef.h>
#include "rzx_files.h"

#define RZX_NONE 1                      /* vtable not found: matches no object */

typedef struct {
    uintptr_t bpm, anlz, title, uiplayer;   /* static bases, relative to rekordbox.exe */
    uintptr_t bpm_obj, title_path0, title_path1, title_tail0, title_tail1;
    uintptr_t artist;                       /* beside the title; 0 = not known */
    uintptr_t vt_cue, vt_fx_panel, vt_fx_button, vt_row, vt_list, vt_model, vt_record, vt_release, vt_fx_single, vt_cfx, vt_tree, vt_filter;
} RzxProfile;

static const struct { const char *version; RzxProfile p; } RZX_BUILTIN[] = {
    /* found and checked on a live 7.2.20 */
    { "7.2.20", { 0x05EDD060, 0x060276C8, 0x06110460, 0x060B4040, 0x2C0, 0x20, 0xB8, 0xE0, 0x10, 0x18,
                  0x3B39D70, 0x3A48F18, 0x3A52230, 0x388C8C0, 0x39EB300, 0x3972EB8, 0x3908D88 } },
    /* mapped with rzx_find on 7.3.0 */
    { "7.3.0",  { 0x06035020, 0x061870F8, 0x06270EA0, 0x06214440, 0x2C0, 0x20, 0xB8, 0xE0, 0x10, 0x18,
                  0x3C5B580, 0x3B694F0, 0x3B72950, 0x399EF20, 0x3B0AFE0, 0x3A91B20, 0x3A1B770 } },
};
#define RZX_BUILTINS ((int)(sizeof(RZX_BUILTIN) / sizeof(RZX_BUILTIN[0])))

#define RZX_F(f) { #f, offsetof(RzxProfile, f) }
static const struct { const char *name; size_t at; } RZX_FIELDS[] = {
    RZX_F(bpm), RZX_F(anlz), RZX_F(title), RZX_F(uiplayer), RZX_F(bpm_obj), RZX_F(title_path0),
    RZX_F(title_path1), RZX_F(title_tail0), RZX_F(title_tail1), RZX_F(artist), RZX_F(vt_cue),
    RZX_F(vt_fx_panel), RZX_F(vt_fx_button), RZX_F(vt_row), RZX_F(vt_list), RZX_F(vt_model), RZX_F(vt_record), RZX_F(vt_release), RZX_F(vt_fx_single), RZX_F(vt_cfx), RZX_F(vt_tree), RZX_F(vt_filter),
};
#define RZX_NFIELDS ((int)(sizeof(RZX_FIELDS) / sizeof(RZX_FIELDS[0])))

/* A class has one vtable per base class; "at" says which. */
static const struct { size_t field; const char *name; uint32_t at; } RZX_CLASSES[] = {
    { offsetof(RzxProfile, vt_cue),       ".?AVWidgetWaveView@djplay@@",        0 },
    { offsetof(RzxProfile, vt_fx_panel),  ".?AVRbxMultiFxUnitPanel@effectGui@@", 872 },
    { offsetof(RzxProfile, vt_fx_single), ".?AVRbxSingleFxUnitPanel@effectGui@@", 872 },
    { offsetof(RzxProfile, vt_cfx), ".?AVCFXPanel@effectGui@@", 0 },
    { offsetof(RzxProfile, vt_tree),      ".?AVCustomTreeView@browse@@",       0 },
    { offsetof(RzxProfile, vt_filter),    ".?AVBrowseCategoryFilterTable@browse@@",   288 },
    { offsetof(RzxProfile, vt_fx_button), ".?AVFxOnButton@effectGui@@",         0 },
    { offsetof(RzxProfile, vt_row),       ".?AUCue@analyzer@@",                 0 },
    { offsetof(RzxProfile, vt_list),      ".?AVCustomTableListBox@browse@@",    240 },
    { offsetof(RzxProfile, vt_model),     ".?AVBrowseListViewer@browse@@",      296 },
    { offsetof(RzxProfile, vt_record),    ".?AVRowDataTrack@db@@",              0 },
    { offsetof(RzxProfile, vt_release),   ".?AVRbxReleaseFxPanel@effectGui@@",  0 },
};
#define RZX_NCLASSES ((int)(sizeof(RZX_CLASSES) / sizeof(RZX_CLASSES[0])))

static RzxProfile g_prof;

static uintptr_t *rzx_field(RzxProfile *p, size_t at) { return (uintptr_t *)((char *)p + at); }

/* Applies the override file; returns how many lines it took. */
static int rzx_profile_file(RzxProfile *out) {
    char path[MAX_PATH];
    FILE *f = fopen(rzx_file(path, "rzx.ini"), "r");
    if (!f) return 0;
    char line[128], name[32];
    unsigned long long v;
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, " %31[a-z0-9_]=%llx", name, &v) != 2) continue;
        for (int i = 0; i < RZX_NFIELDS; i++)
            if (!strcmp(name, RZX_FIELDS[i].name)) { *rzx_field(out, RZX_FIELDS[i].at) = (uintptr_t)v; n++; }
    }
    fclose(f);
    return n;
}

/* Fills the vtables from the class names in the loaded exe; returns how many were found. */
static int rzx_find_classes(HANDLE p, uintptr_t base, RzxProfile *out) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    if (!rzx_rd(p, base, &dos, sizeof(dos)) || !rzx_rd(p, base + dos.e_lfanew, &nt, sizeof(nt))) return 0;
    size_t size = nt.OptionalHeader.SizeOfImage;
    if (size < 4096 || size > (1u << 30)) return 0;
    uint8_t *img = calloc(size, 1);
    if (!img) return 0;
    for (size_t at = 0; at < size; at += 1 << 16)          /* unreadable pages stay zero */
        if (!rzx_rd(p, base + at, img + at, size - at < (1 << 16) ? size - at : (1 << 16)))
            for (size_t pg = at; pg < at + (1 << 16) && pg < size; pg += 4096)
                rzx_rd(p, base + pg, img + pg, size - pg < 4096 ? size - pg : 4096);
    int found = 0;
    for (int c = 0; c < RZX_NCLASSES; c++) {
        size_t len = strlen(RZX_CLASSES[c].name) + 1;
        uint32_t type = 0, locator = 0;
        for (size_t at = 16; at + len <= size && !type; at += 8)        /* TypeDescriptor */
            if (!memcmp(img + at, RZX_CLASSES[c].name, len)) type = (uint32_t)(at - 16);
        for (size_t at = 0; type && at + 24 <= size && !locator; at += 4) {
            uint32_t w[6];
            memcpy(w, img + at, sizeof(w));
            if (w[0] == 1 && w[1] == RZX_CLASSES[c].at && w[3] == type && w[5] == at) locator = (uint32_t)at;
        }
        for (size_t at = 0; locator && at + 16 <= size; at += 8) {      /* vtable[-1] points at it */
            uint64_t v;
            memcpy(&v, img + at, 8);
            if (v == base + locator) {
                *rzx_field(out, RZX_CLASSES[c].field) = at + 8;
                found++;
                break;
            }
        }
    }
    free(img);
    return found;
}

/* Completes g_prof once the data addresses are known to fit: class names, then
 * the file, but only if its addresses are the ones that fit (else it was made
 * for another version). */
static void rzx_profile_finish(HANDLE p, uintptr_t base, const char *version, int use_file, void (*log)(const char *, ...)) {
    int classes = rzx_find_classes(p, base, &g_prof), lines = use_file ? rzx_profile_file(&g_prof) : 0;
    if (log) log("profile %s: %d of %d classes by name, %d lines from file", version, classes, RZX_NCLASSES, lines);
    for (int i = 0; log && i < RZX_NFIELDS; i++)
        log("  %s=%llx", RZX_FIELDS[i].name, (unsigned long long)*rzx_field(&g_prof, RZX_FIELDS[i].at));
}
