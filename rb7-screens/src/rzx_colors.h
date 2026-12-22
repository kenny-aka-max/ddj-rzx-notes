/* Hot cue colours. The engine's cue table has times only; rekordbox's cue rows
 * (found by their vtable) carry the colour number. A row: +0x0C cue number
 * (A=1, B=2, C=3, D=5, ...), +0x10 time in ms, +0x4C colour, one byte. */
#pragma once

#define RZX_ROW_VTABLE g_prof.vt_row
#define RZX_ROWS 4096

/* rekordbox's colour numbers 1..62 (public descriptions of the analysis files) */
static const uint32_t RZX_PALETTE[63] = { 0,
    0x305AFF, 0x5073FF, 0x508CFF, 0x50A0FF, 0x50B4FF, 0x50B0F2, 0x50AEE8, 0x45ACDB, 0x00E0FF, 0x19DAF0,
    0x32D2E6, 0x21B4B9, 0x20AAA0, 0x1FA392, 0x19A08C, 0x14A584, 0x14AA7D, 0x10B176, 0x30D26E, 0x37DE5A,
    0x3CEB50, 0x28E214, 0x7DC13D, 0x8CC832, 0x9BD723, 0xA5E116, 0xA5DC0A, 0xAAD208, 0xB4C805, 0xB4BE04,
    0xBAB404, 0xC3AF04, 0xE1AA00, 0xFFA000, 0xFF9600, 0xFF8C00, 0xFF7500, 0xE0641B, 0xE0461E, 0xE0301E,
    0xE02823, 0xE62828, 0xFF376F, 0xFF2D6F, 0xFF127B, 0xF51E8C, 0xEB2DA0, 0xE637B4, 0xDE44CF, 0xDE448D,
    0xB432FF, 0xB93BFF, 0xC542FF, 0xAA5AFF, 0xAA72FF, 0x8272FF, 0x6473FF, 0x6470FF, 0x5A6EFF, 0x4664FF,
    0x3C5AFF, 0x3050FF };

static struct RzxRow { uintptr_t at; uint32_t ms; uint8_t cue, colour; uint32_t id; } g_rows[2][RZX_ROWS];
static volatile LONG g_rows_n[2], g_rows_live, g_rows_scanning;
static HANDLE g_rows_proc;

/* rekordbox keeps each track's cues, memory cues (number 0) and hot cues alike,
 * in one array of pointers to rows: that is what says whose a memory cue is. */
#define RZX_LISTS 512
static struct RzxCueList {
    uint8_t hot_n, mem_n;
    uint8_t cue[10];
    uint32_t ms[10], mem_ms[10];
    uint32_t mem_id[10];                  /* the same in every copy of a cue's row */
    uintptr_t at;                         /* where the array is */
    char path[200];                       /* its track's ANLZ file, when known */
} g_lists[2][RZX_LISTS];
static volatile LONG g_lists_n[2], g_rows_wanted;

static int rzx_row_order(const void *a, const void *b) {
    uintptr_t x = ((const struct RzxRow *)a)->at, y = ((const struct RzxRow *)b)->at;
    return x < y ? -1 : x > y;
}

static int rzx_list_order(const void *a, const void *b) {
    uintptr_t x = ((const struct RzxCueList *)a)->at, y = ((const struct RzxCueList *)b)->at;
    return x < y ? -1 : x > y;
}

/* For a loaded track rekordbox holds that array in an object which also has the
 * track's ANLZ path, 0x48 bytes before the pointer to the array. */
static void rzx_name_lists(int into, int found, uint8_t *buf) {
    MEMORY_BASIC_INFORMATION m;
    struct RzxCueList *l = g_lists[into];
    qsort(l, (size_t)found, sizeof(*l), rzx_list_order);
    for (uintptr_t at = 0x10000; found && VirtualQueryEx(g_rows_proc, (LPCVOID)at, &m, sizeof(m)); ) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += 1 << 20) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (!rzx_rd(g_rows_proc, c, buf, len)) continue;
                for (size_t o = 0; o + 8 <= len; o += 8) {
                    struct RzxCueList key, *hit;
                    memcpy(&key.at, buf + o, 8);
                    if (key.at < l[0].at || key.at > l[found - 1].at) continue;
                    hit = bsearch(&key, l, (size_t)found, sizeof(*l), rzx_list_order);
                    if (!hit || hit->path[0]) continue;
                    char path[sizeof(hit->path)];
                    rzx_str(g_rows_proc, rzx_q(g_rows_proc, c + o - 0x48), path, sizeof(path));
                    if (strstr(path, "ANLZ")) memcpy(hit->path, path, sizeof(path));
                }
            }
        if (end <= at) break;
        at = end;
    }
}

static void rzx_find_lists(int into, int n, uint8_t *buf) {
    MEMORY_BASIC_INFORMATION m;
    int found = 0;
    qsort(g_rows[into], (size_t)n, sizeof(struct RzxRow), rzx_row_order);
    for (uintptr_t at = 0x10000; n && found < RZX_LISTS && VirtualQueryEx(g_rows_proc, (LPCVOID)at, &m, sizeof(m)); ) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += 1 << 20) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (!rzx_rd(g_rows_proc, c, buf, len)) continue;
                struct RzxCueList l = {0};
                for (size_t o = 0; o + 8 <= len; o += 8) {
                    struct RzxRow key, *row = NULL;
                    memcpy(&key.at, buf + o, 8);
                    if (key.at >= g_rows[into][0].at && key.at <= g_rows[into][n - 1].at)
                        row = bsearch(&key, g_rows[into], (size_t)n, sizeof(struct RzxRow), rzx_row_order);
                    if (row) {
                        if (!l.at) l.at = c + o;
                        if (!row->cue && l.mem_n < 10) { l.mem_ms[l.mem_n] = row->ms; l.mem_id[l.mem_n++] = row->id; }
                        else if (row->cue && l.hot_n < 10) { l.cue[l.hot_n] = row->cue; l.ms[l.hot_n++] = row->ms; }
                        continue;
                    }
                    if (l.mem_n && found < RZX_LISTS) g_lists[into][found++] = l;
                    memset(&l, 0, sizeof(l));
                }
            }
        if (end <= at) break;
        at = end;
    }
    rzx_name_lists(into, found, buf);
    g_lists_n[into] = found;
}
static uintptr_t g_rows_vt;

static DWORD WINAPI rzx_rows_thread(LPVOID unused) {
    (void)unused;
    static DWORD wait = 3000;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    int into = !g_rows_live, n = 0;
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000;
    while (buf && n < RZX_ROWS && VirtualQueryEx(g_rows_proc, (LPCVOID)at, &m, sizeof(m))) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += (1 << 20) - 0x50) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (len < 0x50 || !rzx_rd(g_rows_proc, c, buf, len)) continue;
                for (size_t o = 0; o + 0x50 <= len && n < RZX_ROWS; o += 8) {
                    uint64_t vt;
                    uint32_t cue, ms;
                    memcpy(&vt, buf + o, 8);
                    if (vt != g_rows_vt) continue;
                    memcpy(&cue, buf + o + 0x0C, 4);
                    memcpy(&ms, buf + o + 0x10, 4);
                    uint8_t colour = buf[o + 0x4C];
                    uint64_t id;
                    memcpy(&id, buf + o + 8, 8);
                    if (id && cue <= 9 && ms < 36000000 && colour <= 62)
                        g_rows[into][n++] = (struct RzxRow){ c + o, ms, (uint8_t)cue, colour, (uint32_t)id };
                }
            }
        if (end <= at) break;
        at = end;
    }
    if (buf) rzx_find_lists(into, n, buf);
    free(buf);
    g_rows_n[into] = n;
    g_rows_live = into;
    Sleep(wait);                             /* a cue with no row: look again, ever less often */
    wait = wait < 60000 ? wait * 2 : 60000;
    g_rows_scanning = 0;
    return 0;
}

/* Fills the hot cues' colours and comments from the rows read so far; asks for a
 * new read if a cue has no row. The comment (+0x38) is read live each time. */
static void rzx_hot_colors(HANDLE p, uintptr_t base, RzxDeck *d) {
    int missing = 0, live = g_rows_live;
    for (int k = 0; k < 8; k++) {
        d->hot_color[k] = 0;
        if (d->hot[k] < 0) continue;
        int cue = k < 3 ? k + 1 : k + 2;     /* 4 is rekordbox's loop row */
        /* a cue can have several rows, some left over from before an edit:
         * the colour and the comment come from whichever has one */
        int found = 0;
        for (int r = 0; r < g_rows_n[live]; r++) {
            const struct RzxRow *row = &g_rows[live][r];
            int off = (int)row->ms - (int)d->hot[k];
            if (row->cue != cue || off < -1 || off > 1 || rzx_q(p, row->at) != base + RZX_ROW_VTABLE) continue;
            found = 1;
            if (row->colour) d->hot_color[k] = row->colour;
            char note[48];
            rzx_str(p, rzx_q(p, row->at + 0x38), note, sizeof(note));
            if (note[0]) memcpy(d->note[k], note, sizeof(note));
        }
        missing |= !found;
    }
    /* memory cues: from the list that names this deck's track, else from the one
     * whose hot cues are this deck's */
    d->mem_n = 0;
    int best = -1, most = 0, hots = 0;
    for (int k = 0; k < 8; k++) hots += d->hot[k] >= 0;
    for (int i = 0; i < g_lists_n[live]; i++) {
        const struct RzxCueList *l = &g_lists[live][i];
        int same = 0;
        for (int h = 0; h < l->hot_n; h++) {
            int k = l->cue[h] <= 3 ? l->cue[h] - 1 : l->cue[h] - 2;
            if (l->cue[h] == 4 || k < 0 || k > 7 || d->hot[k] < 0) continue;
            int off = (int)l->ms[h] - (int)d->hot[k];
            same += off >= -1 && off <= 1;
        }
        if (l->path[0] && !strcmp(l->path, d->path)) { best = i; break; }
        if (!l->path[0] && same > most) { most = same; best = i; }
    }
    if (best >= 0) {
        const struct RzxCueList *l = &g_lists[live][best];
        for (int c = 0; c < l->mem_n; c++) {
            /* a cue has several rows, only some with the comment */
            char *note = d->mem_note[d->mem_n];
            note[0] = 0;
            for (int r = 0; r < g_rows_n[live] && !note[0]; r++) {
                const struct RzxRow *row = &g_rows[live][r];
                if (row->cue || row->id != l->mem_id[c] || row->ms != l->mem_ms[c] || rzx_q(p, row->at) != base + RZX_ROW_VTABLE) continue;
                rzx_str(p, rzx_q(p, row->at + 0x38), note, sizeof(d->mem_note[0]));
            }
            d->mem[d->mem_n++] = (float)l->mem_ms[c];
        }
    }
    missing |= InterlockedExchange(&g_rows_wanted, 0);
    if (missing && InterlockedCompareExchange(&g_rows_scanning, 1, 0) == 0) {
        g_rows_proc = p;
        g_rows_vt = base + RZX_ROW_VTABLE;
        HANDLE t = CreateThread(NULL, 0, rzx_rows_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
        else g_rows_scanning = 0;
    }
}

/* The cue's colour, or fallback while it is unknown. */
static uint32_t rzx_hot_rgb(const RzxDeck *d, int k, uint32_t fallback) {
    return d->hot_color[k] ? RZX_PALETTE[d->hot_color[k]] : fallback;
}
