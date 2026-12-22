/* Track list for the browse screen, read from rekordbox's own list control.
 * list (vtable): +0x30 rows, +0x40 highlighted row, +0x98 model
 * model: +0x100 row -> record index
 * records: a {pointer, allocated, used} array of records, found by its contents
 * record (vtable): +0x20 title, +0xD0 artist, +0x108 album, +0x180 genre, +0x210 key,
 *                  +0x360 comment, +0x378 rating 0..5, +0x3A8 BPM x100, +0x3F0 ANLZ path */
#pragma once

#define RZX_LIST_VTABLE   g_prof.vt_list
#define RZX_MODEL_VTABLE  g_prof.vt_model
#define RZX_RECORD_VTABLE g_prof.vt_record
#define RZX_BROWSE_ROWS 13
#define RZX_BROWSE_MS 4000              /* shown this long after the last movement */

/* What a track record says beyond title and artist. */
typedef struct { char album[128], genre[64], comment[128], key[16]; int rating; } RzxDetails;

static struct {
    int rows, sel, first, n;
    struct { char title[128], artist[96]; int bpm; } row[RZX_BROWSE_ROWS];
    RzxDetails picked;
} g_browse;
static uintptr_t g_browse_list;         /* found by the scan thread */
static uintptr_t g_browse_records;      /* the longest array of track records, likewise */
static volatile LONG g_browse_scanning;
static HANDLE g_browse_proc;
static uintptr_t g_browse_base;

static int rzx_list_rows(HANDLE p, uintptr_t base, uintptr_t list) {
    int rows = 0;
    if (!list || rzx_q(p, rzx_q(p, list + 0x98)) != base + RZX_MODEL_VTABLE) return 0;
    if (!rzx_rd(p, list + 0x30, &rows, 4) || rows < 0 || rows > 1000000) return 0;
    return rows;
}

/* used entries if this is the header of an array of track records, else 0 */
static uint32_t rzx_records(HANDLE p, uintptr_t base, uintptr_t data, uint32_t alloc, uint32_t used) {
    if (used < 1 || used > 1000000 || alloc < used || alloc > used * 2 + 64) return 0;
    if (data < 0x10000 || data > 0x7FFFFFFFFFFFULL || data % 8) return 0;
    if (rzx_q(p, rzx_q(p, data)) != base + RZX_RECORD_VTABLE) return 0;
    if (rzx_q(p, rzx_q(p, data + 8 * (uintptr_t)(used - 1))) != base + RZX_RECORD_VTABLE) return 0;
    return used;
}

static void rzx_details(HANDLE p, uintptr_t rec, RzxDetails *d) {
    rzx_str(p, rzx_q(p, rec + 0x108), d->album, sizeof(d->album));
    rzx_str(p, rzx_q(p, rec + 0x180), d->genre, sizeof(d->genre));
    rzx_str(p, rzx_q(p, rec + 0x210), d->key, sizeof(d->key));
    rzx_str(p, rzx_q(p, rec + 0x360), d->comment, sizeof(d->comment));
    d->rating = 0;
    rzx_rd(p, rec + 0x378, &d->rating, 1);
    if (d->rating < 0 || d->rating > 5) d->rating = 0;
}

/* The record of the track whose analysis file is `path`, looked up in the
 * collection; 0 if the list has not been found or does not hold it. */
static uintptr_t rzx_record_of(HANDLE p, uintptr_t base, const char *path) {
    uintptr_t hdr = g_browse_records, records = rzx_q(p, hdr);
    uint32_t counts[2] = {0, 0};
    rzx_rd(p, hdr + 8, counts, 8);
    uint32_t used = rzx_records(p, base, records, counts[0], counts[1]);
    size_t n = strlen(path) + 1;
    char other[520];
    if (!used || n < 2 || n > sizeof(other)) return 0;
    for (uint32_t i = 0; i < used; i++) {
        uintptr_t rec = rzx_q(p, records + 8 * (uintptr_t)i);
        if (rzx_rd(p, rzx_q(p, rec + 0x3F0), other, n) && !memcmp(other, path, n)) return rec;
    }
    return 0;
}

/* rekordbox has several of these lists, all but the browser's empty: take the longest */
static DWORD WINAPI rzx_browse_thread(LPVOID unused) {
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000, best = 0, records = 0;
    int most = 0;
    uint32_t longest = 0;
    while (buf && VirtualQueryEx(g_browse_proc, (LPCVOID)at, &m, sizeof(m))) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += 1 << 20) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (!rzx_rd(g_browse_proc, c, buf, len)) continue;
                for (size_t o = 0; o + 8 <= len; o += 8) {
                    uint64_t vt;
                    memcpy(&vt, buf + o, 8);
                    if (o + 16 <= len) {
                        uint32_t n[2];
                        memcpy(n, buf + o + 8, 8);
                        if (n[1] > longest && rzx_records(g_browse_proc, g_browse_base, vt, n[0], n[1])) {
                            longest = n[1];
                            records = c + o;
                        }
                    }
                    if (vt != g_browse_base + RZX_LIST_VTABLE) continue;
                    int rows = rzx_list_rows(g_browse_proc, g_browse_base, c + o);
                    if (rows > most) { most = rows; best = c + o; }
                }
            }
        if (end <= at) break;
        at = end;
    }
    free(buf);
    g_browse_records = records;
    g_browse_list = best;
    Sleep(10000);                       /* not found: do not search again at once */
    g_browse_scanning = 0;
    return 0;
}

static void rzx_read_browse(HANDLE p, uintptr_t base) {
    static int last_sel = -1, last_rows = -1;
    uintptr_t list = g_browse_list;
    int rows = rzx_list_rows(p, base, list), sel = -1;
    uintptr_t hdr = g_browse_records, records = rzx_q(p, hdr);
    uint32_t counts[2] = {0, 0};
    rzx_rd(p, hdr + 8, counts, 8);
    uint32_t used = rzx_records(p, base, records, counts[0], counts[1]);
    if (!rows || !used) {
        g_browse.rows = 0;
        if (InterlockedCompareExchange(&g_browse_scanning, 1, 0) == 0) {
            g_browse_proc = p;
            g_browse_base = base;
            HANDLE t = CreateThread(NULL, 0, rzx_browse_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
            else g_browse_scanning = 0;
        }
        return;
    }
    if (!rzx_rd(p, list + 0x40, &sel, 4)) return;
    if (last_rows >= 0 && (sel != last_sel || rows != last_rows)) g_browse_at = GetTickCount() | 1;
    last_sel = sel;
    last_rows = rows;
    g_browse.rows = rows;
    g_browse.sel = sel;
    if (!g_browse_at || (LONG)(GetTickCount() - (DWORD)g_browse_at) > RZX_BROWSE_MS) return;

    uintptr_t model = rzx_q(p, list + 0x98);
    uintptr_t order = rzx_q(p, model + 0x100);
    int first = sel - RZX_BROWSE_ROWS / 2;
    if (first > rows - RZX_BROWSE_ROWS) first = rows - RZX_BROWSE_ROWS;
    if (first < 0) first = 0;
    g_browse.first = first;
    memset(&g_browse.picked, 0, sizeof(g_browse.picked));
    g_browse.n = 0;
    for (int i = 0; i < RZX_BROWSE_ROWS && first + i < rows; i++) {
        uint32_t index = 0;
        uintptr_t rec = 0;
        if (order && rzx_rd(p, order + 4 * (uintptr_t)(first + i), &index, 4) && index < used)
            rec = rzx_q(p, records + 8 * (uintptr_t)index);
        g_browse.row[i].title[0] = g_browse.row[i].artist[0] = 0;
        g_browse.row[i].bpm = 0;
        if (rec && rzx_q(p, rec) == base + RZX_RECORD_VTABLE) {
            rzx_str(p, rzx_q(p, rec + 0x20), g_browse.row[i].title, sizeof(g_browse.row[i].title));
            rzx_str(p, rzx_q(p, rec + 0xD0), g_browse.row[i].artist, sizeof(g_browse.row[i].artist));
            rzx_rd(p, rec + 0x3A8, &g_browse.row[i].bpm, 4);
            if (first + i == sel) rzx_details(p, rec, &g_browse.picked);
        }
        g_browse.n++;
    }
}

static int rzx_browse_showing(void) {
    return g_browse_at && (LONG)(GetTickCount() - (DWORD)g_browse_at) <= RZX_BROWSE_MS && g_browse.n;
}
