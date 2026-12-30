/* Track list for the browse screen, read from rekordbox's own list control.
 * list (vtable): +0x30 rows, +0x40 highlighted row, +0x98 model
 * model: +0x100 row -> record index
 * records: a {pointer, allocated, used} array of records, found by its contents
 * record (vtable): +0x20 title, +0xD0 artist, +0x108 album, +0x180 genre, +0x210 key,
 *                  +0x360 comment, +0x378 rating 0..5, +0x3A8 BPM x100, +0x3E8 artwork jpg,
 *                  +0x3F0 ANLZ path */
#pragma once

#define RZX_LIST_VTABLE   g_prof.vt_list
#define RZX_MODEL_VTABLE  g_prof.vt_model
#define RZX_RECORD_VTABLE g_prof.vt_record
#define RZX_BROWSE_ROWS 11
#define RZX_BROWSE_MS 4000              /* shown this long after the last movement */

/* What a track record says beyond title and artist. */
typedef struct { char album[128], genre[64], comment[128], key[16]; int rating; } RzxDetails;

static struct {
    int rows, sel, first, n;
    struct { char title[128], artist[96], key[16]; int bpm, played, rating; char art[520]; } row[RZX_BROWSE_ROWS];
    RzxDetails picked;
    char path[512];                     /* what led to this list */
} g_browse;
static uintptr_t g_browse_list;         /* the one on screen */
static uintptr_t g_browse_lists[64];    /* every page has its own; found by the scan thread */
static uintptr_t g_browse_records;      /* the longest array of track records, likewise */
static volatile LONG g_browse_scanning;
static HANDLE g_browse_proc;
static uintptr_t g_browse_base;

/* The folder trees. view (vtable): +0x40 width on screen, +0x148 root item
 * item: +0x28 view, +0x38 {child pointers, int allocated, int used}, +0x60 bit 0
 * highlighted, +0xE8 name. A closed folder has no children. These are 7.3.0;
 * 7.2.20 has every item field 8 bytes earlier (g_tree_shift). */
#define RZX_TREES 4
#define RZX_TREE_MAX 2000
#define RZX_TREE_MS 10000             /* folders stay up longer than the track list */
static struct {
    int rows, sel, first, n;
    struct { char name[128]; int depth, open; } row[RZX_BROWSE_ROWS];
    char path[512];                     /* what the rows shown are inside */
} g_tree;
static uintptr_t g_tree_views[RZX_TREES];   /* found by the scan thread */
static int g_tree_mode;                     /* the folders moved last, not the track list */
static DWORD g_tree_moved;

static int g_tree_shift;                    /* 0 or -8, as the views' items are laid out */
#define ITEM(off) ((off) + g_tree_shift)

static uintptr_t rzx_tree_root(HANDLE p, uintptr_t base, uintptr_t view) {
    if (!view || rzx_q(p, view) != base + g_prof.vt_tree) return 0;
    uintptr_t root = rzx_q(p, view + 0x148);
    if (!root) return 0;
    if (rzx_q(p, root + 0x28) == view) g_tree_shift = 0;
    else if (rzx_q(p, root + 0x20) == view) g_tree_shift = -8;
    else return 0;
    return root;
}

/* The items below `item` in the order they are drawn. */
static void rzx_tree_walk(HANDLE p, uintptr_t view, uintptr_t item, int depth,
                          uintptr_t *at, uint8_t *deep, int *n, int *sel) {
    uintptr_t data = rzx_q(p, item + ITEM(0x38));
    int count[2] = {0, 0};
    rzx_rd(p, item + ITEM(0x40), count, 8);
    if (!data || depth > 16 || count[1] < 0 || count[1] > count[0] || count[1] > RZX_TREE_MAX) return;
    for (int i = 0; i < count[1] && *n < RZX_TREE_MAX; i++) {
        uintptr_t kid = rzx_q(p, data + 8 * (uintptr_t)i);
        uint8_t flags = 0;
        if (!kid || rzx_q(p, kid + ITEM(0x28)) != view || !rzx_rd(p, kid + ITEM(0x60), &flags, 1)) continue;
        if (flags & 1) *sel = *n;
        at[*n] = kid;
        deep[*n] = (uint8_t)depth;
        (*n)++;
        rzx_tree_walk(p, view, kid, depth + 1, at, deep, n, sel);
    }
}

/* Components: +0x30 parent, +0x38 x, y, width, height, +0xE8 flags (bit 1 =
 * visible). rekordbox keeps hidden pages with their lists, sizes and all. */
static int rzx_on_screen(HANDLE p, uintptr_t c) {
    for (int depth = 0; c && depth < 32; depth++) {
        uint32_t flags = 0;
        if (!rzx_rd(p, c + 0xE8, &flags, 4) || !(flags & 2)) return 0;
        c = rzx_q(p, c + 0x30);
    }
    return 1;
}

/* The Collection tab's category columns (All, Date Added, Genre, ... and the
 * ones a push opens beside them) are not part of the tree. model (vtable, 288
 * bytes into the object): object +0x30 parent view, whose parent's +0x140 is the
 * sidebar tab (0 = Collection); +0x148 list box; +0x168 {names after "All", int
 * allocated, int used}. list box: +0x100 model, +0x120 rows, +0x130 highlighted. */
#define RZX_FILTER RZX_TREES            /* their number among the views */
#define RZX_FILTERS 64                  /* every page keeps its own, mostly unused */
#define RZX_COLS 8
static uintptr_t g_filters[RZX_FILTERS];    /* models, found by the scan thread */

typedef struct { uintptr_t model; int rows, sel, x; } RzxColumn;

/* the columns on screen, left to right */
static int rzx_columns(HANDLE p, uintptr_t base, RzxColumn *col) {
    int n = 0;
    for (int i = 0; i < RZX_FILTERS && g_filters[i] && n < RZX_COLS; i++) {
        uintptr_t model = g_filters[i], obj = model - 288;
        int rows = 0, sel = -1, tab = -1, width = 0, x = 0;
        if (rzx_q(p, model) != base + g_prof.vt_filter) continue;
        uintptr_t list = rzx_q(p, obj + 0x148), viewer = rzx_q(p, rzx_q(p, obj + 0x30) + 0x30);
        if (!list || rzx_q(p, list + 0x100) != model) continue;
        if (!rzx_rd(p, obj + 0x40, &width, 4) || width <= 0 || !rzx_on_screen(p, obj)) continue;
        if (!viewer || !rzx_rd(p, viewer + 0x140, &tab, 4) || tab != 0) continue;
        if (!rzx_rd(p, list + 0x120, &rows, 4) || rows < 1 || rows > 1000000) continue;
        if (!rzx_rd(p, list + 0x130, &sel, 4) || sel >= rows) continue;
        rzx_rd(p, obj + 0x38, &x, 4);
        int at = n++;
        for (; at > 0 && col[at - 1].x > x; at--) col[at] = col[at - 1];
        col[at].model = model;
        col[at].rows = rows;
        col[at].sel = sel < 0 ? 0 : sel;
        col[at].x = x;
    }
    return n;
}

static void rzx_column_name(HANDLE p, uintptr_t model, int row, char *out, int size) {
    uintptr_t names = rzx_q(p, model - 288 + 0x168);
    rzx_str(p, rzx_q(p, names + 8 * (uintptr_t)(row - 1)), out, size);
}

#define RZX_CRUMB " \xe2\x80\xba "

static void rzx_crumb(char *path, size_t size, const char *name) {
    size_t n = strlen(path);
    if (name[0] && n + 1 < size) snprintf(path + n, size - n, "%s%s", n ? RZX_CRUMB : "", name);
}

/* "Collection > Genre > House": the highlighted entry of the first `c` columns */
static void rzx_column_path(HANDLE p, const RzxColumn *col, int c, char *out, size_t size) {
    char name[128];
    out[0] = 0;
    rzx_crumb(out, size, "Collection");
    for (int i = 0; i < c; i++) {
        name[0] = 0;
        if (col[i].sel) rzx_column_name(p, col[i].model, col[i].sel, name, sizeof(name));
        else strcpy(name, "All");
        rzx_crumb(out, size, name);
    }
}

/* The folders around item `sel` of a walked tree, and itself if `self`. */
static void rzx_tree_path(HANDLE p, const uintptr_t *at, const uint8_t *deep, int sel, int self,
                          char *out, size_t size) {
    int up[16], n = 0;
    for (int i = sel, d = self ? 256 : deep[sel]; i >= 0 && n < 16; i--)
        if (deep[i] < d) { up[n++] = i; d = deep[i]; }
    out[0] = 0;
    while (n--) {
        char name[128] = "";
        rzx_str(p, rzx_q(p, at[up[n]] + ITEM(0xE8)), name, sizeof(name));
        rzx_crumb(out, size, name);
    }
}

static void rzx_show_column(HANDLE p, const RzxColumn *col, int c) {
    int rows = col[c].rows, sel = col[c].sel;
    int first = sel - RZX_BROWSE_ROWS / 2;
    if (first > rows - RZX_BROWSE_ROWS) first = rows - RZX_BROWSE_ROWS;
    if (first < 0) first = 0;
    int k = 0;
    for (; k < RZX_BROWSE_ROWS && first + k < rows; k++) {
        char *name = g_tree.row[k].name;
        if (first + k) rzx_column_name(p, col[c].model, first + k, name, sizeof(g_tree.row[k].name));
        else if (!c) strcpy(name, "All");
        else {          /* "All(Genre)"; date columns say "year added" at +0x160 */
            char of[64] = "", own[64] = "";
            rzx_str(p, rzx_q(p, col[c].model - 288 + 0x160), own, sizeof(own));
            char *added = strstr(own, " added");
            if (added && added != own) {
                *added = 0;
                strcpy(of, own);
                if (of[0] >= 'a' && of[0] <= 'z') of[0] -= 32;
            } else if (col[0].sel > 0) rzx_column_name(p, col[0].model, col[0].sel, of, sizeof(of));
            snprintf(name, sizeof(g_tree.row[k].name), of[0] ? "All(%s)" : "All", of);
        }
        g_tree.row[k].depth = g_tree.row[k].open = 0;
    }
    g_tree.rows = rows;
    g_tree.sel = sel;
    g_tree.first = first;
    g_tree.n = k;
}

static void rzx_read_tree(HANDLE p, uintptr_t base) {
    static uintptr_t at[RZX_TREE_MAX], was_item[RZX_TREES + 1];    /* + the category list */
    static int was_sel[RZX_COLS], was_cols, focus, pushed_cols;
    static uint8_t deep[RZX_TREE_MAX];
    static int was_n[RZX_TREES], shown = -1;
    static DWORD read_at, due;
    static LONG back, push;
    static uintptr_t pushed;
    DWORD now = GetTickCount();
    if (now - read_at < 100) return;
    read_at = now;
    RzxColumn col[RZX_COLS];
    int cols = rzx_columns(p, base, col);
    if (g_back_at != back) {                        /* BACK: show the folders, moved or not */
        back = g_back_at;
        /* the category columns, if any; BACK again goes a column left, then
         * to the tree */
        if (cols && !(g_tree_mode && shown == RZX_FILTER)) { shown = RZX_FILTER; focus = cols - 1; }
        else if (shown == RZX_FILTER) {
            if (focus > 0) focus--;
            else shown = -1;
        }
        g_tree_mode = 1;
        g_tree_moved = now;
    }
    /* A push opens or closes a folder and stays here; on anything with nothing
     * inside (a playlist) it goes on to the track list. */
    if (g_push_at != push) {
        push = g_push_at;
        int k = g_tree.sel - g_tree.first;
        if (g_tree_mode && shown >= 0 && k >= 0 && k < g_tree.n && !g_tree.row[k].open) {
            pushed = was_item[shown];
            pushed_cols = was_cols;
            due = (now + 500) | 1;
        }
    }
    if (due && (LONG)(now - due) >= 0) {
        int kids = 0;
        due = 0;
        if (!pushed) {                              /* pushed in a column */
            if (shown == RZX_FILTER && cols > pushed_cols) kids = 1;
            else if (shown == RZX_FILTER && focus < cols - 1) { focus++; kids = 1; g_tree_moved = now; g_browse_at = now | 1; }
        } else rzx_rd(p, pushed + ITEM(0x44), &kids, 4);
        if (!kids) {
            g_tree_mode = 0;
            g_tree_moved = 0;
            g_browse_at = now | 1;
        }
    }
    int moved_col = -1;
    if (was_cols && cols > was_cols) moved_col = was_cols;          /* a push opened it */
    else for (int i = 0; i < cols && i < was_cols; i++)
        if (col[i].sel != was_sel[i]) { moved_col = i; break; }
    if (moved_col >= 0) {
        focus = moved_col;
        shown = RZX_FILTER;
        g_tree_mode = 1;
        g_tree_moved = now;
        g_browse_at = now | 1;
    }
    was_cols = cols;
    for (int i = 0; i < cols; i++) was_sel[i] = col[i].sel;
    if (shown == RZX_FILTER) {
        if (!cols) shown = -1;
        else {
            if (focus >= cols) focus = cols - 1;
            if (g_tree_mode) {
                rzx_show_column(p, col, focus);
                rzx_column_path(p, col, focus, g_tree.path, sizeof(g_tree.path));
            }
        }
    }
    int listed = cols > 0;          /* the list's path is known */
    if (listed) rzx_column_path(p, col, cols, g_browse.path, sizeof(g_browse.path));
    for (int v = 0; v < RZX_TREES; v++) {
        uintptr_t view = g_tree_views[v], root = rzx_tree_root(p, base, view);
        int width = 0, n = 0, sel = -1;
        if (!root || !rzx_rd(p, view + 0x40, &width, 4) || width <= 0) continue;    /* not on screen */
        rzx_tree_walk(p, view, root, 0, at, deep, &n, &sel);
        if (sel < 0) continue;
        int moved = was_n[v] && (at[sel] != was_item[v] || n != was_n[v]);
        was_item[v] = at[sel];
        was_n[v] = n;
        if (moved) {
            shown = v;
            g_tree_mode = 1;
            g_tree_moved = now;
            g_browse_at = now | 1;
        }
        if (shown < 0 && g_tree_mode) shown = v;
        if (!cols && (shown == v || !listed)) {
            listed = 1;
            rzx_tree_path(p, at, deep, sel, 1, g_browse.path, sizeof(g_browse.path));
        }
        if (shown != v || !g_tree_mode) continue;
        int first = sel - RZX_BROWSE_ROWS / 2;
        if (first > n - RZX_BROWSE_ROWS) first = n - RZX_BROWSE_ROWS;
        if (first < 0) first = 0;
        int k = 0;
        for (; k < RZX_BROWSE_ROWS && first + k < n; k++) {
            uintptr_t item = at[first + k];
            int kids = 0;
            rzx_rd(p, item + ITEM(0x44), &kids, 4);
            rzx_str(p, rzx_q(p, item + ITEM(0xE8)), g_tree.row[k].name, sizeof(g_tree.row[k].name));
            g_tree.row[k].depth = deep[first + k];
            g_tree.row[k].open = kids > 0;
        }
        rzx_tree_path(p, at, deep, sel, 0, g_tree.path, sizeof(g_tree.path));
        g_tree.rows = n;
        g_tree.sel = sel;
        g_tree.first = first;
        g_tree.n = k;
    }
    if (!listed) g_browse.path[0] = 0;
}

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

/* Played tracks: ones that have run for a minute on a deck since rekordbox
 * started, kept as hashes of their analysis file paths. */
#define RZX_PLAYED_MS 60000
static uint64_t g_played[4096];
static int g_nplayed;

static uint64_t rzx_path_hash(const char *s) {
    uint64_t h = 1469598103934665603ull;
    while (*s) h = (h ^ (uint8_t)*s++) * 1099511628211ull;
    return h;
}

static int rzx_was_played(const char *path) {
    uint64_t h = rzx_path_hash(path);
    for (int i = 0; i < g_nplayed; i++)
        if (g_played[i] == h) return 1;
    return 0;
}

/* each read of a deck: moved = seconds its position advanced since the last */
static void rzx_played_step(int deck, const char *path, double moved, int loaded) {
    static DWORD last[4], run[4];
    static uint64_t track[4];
    DWORD now = GetTickCount(), gap = now - last[deck];
    uint64_t h = rzx_path_hash(path);
    last[deck] = now;
    if (h != track[deck]) { track[deck] = h; run[deck] = 0; return; }
    if (!loaded || !path[0] || moved <= 0 || moved > 2 || gap > 1000) return;
    run[deck] += gap;
    if (run[deck] >= RZX_PLAYED_MS && g_nplayed < 4096 && !rzx_was_played(path)) g_played[g_nplayed++] = h;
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

/* finds the track lists, the collection's records, the tree views and columns */
static DWORD WINAPI rzx_browse_thread(LPVOID unused) {
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000, records = 0, lists[64] = {0};
    int nlists = 0;
    uint32_t longest = 0;
    int trees = 0;
    uintptr_t tree[RZX_TREES] = {0}, filter[RZX_FILTERS] = {0};
    int filters = 0;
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
                    if (g_prof.vt_tree > RZX_NONE && vt == g_browse_base + g_prof.vt_tree && trees < RZX_TREES &&
                        rzx_tree_root(g_browse_proc, g_browse_base, c + o)) tree[trees++] = c + o;
                    if (g_prof.vt_filter > RZX_NONE && vt == g_browse_base + g_prof.vt_filter && c + o > 288 && filters < RZX_FILTERS &&
                        rzx_q(g_browse_proc, rzx_q(g_browse_proc, c + o - 288 + 0x148) + 0x100) == c + o) filter[filters++] = c + o;
                    if (vt != g_browse_base + RZX_LIST_VTABLE) continue;
                    if (nlists < 64 && rzx_q(g_browse_proc, rzx_q(g_browse_proc, c + o + 0x98)) ==
                                       g_browse_base + RZX_MODEL_VTABLE) lists[nlists++] = c + o;
                }
            }
        if (end <= at) break;
        at = end;
    }
    free(buf);
    for (int i = 0; i < RZX_TREES; i++) g_tree_views[i] = tree[i];
    for (int i = 0; i < RZX_FILTERS; i++) g_filters[i] = filter[i];
    g_browse_records = records;
    for (int i = 0; i < 64; i++) g_browse_lists[i] = lists[i];
    Sleep(10000);                       /* not found: do not search again at once */
    g_browse_scanning = 0;
    return 0;
}

/* The track list being looked at: the widest visible one. */
static uintptr_t rzx_visible_list(HANDLE p, uintptr_t base) {
    uintptr_t best = 0;
    int widest = 0;
    for (int i = 0; i < 64 && g_browse_lists[i]; i++) {
        uintptr_t list = g_browse_lists[i], obj = list - 240;
        int size[2] = {0, 0};
        if (rzx_q(p, rzx_q(p, list + 0x98)) != base + RZX_MODEL_VTABLE) continue;
        if (!rzx_rd(p, obj + 0x40, size, 8) || size[1] <= 0 || size[0] <= widest) continue;
        if (!rzx_on_screen(p, obj)) continue;
        widest = size[0];
        best = list;
    }
    return best;
}

static void rzx_read_browse(HANDLE p, uintptr_t base) {
    static int last_sel = -1, last_rows = -1;
    rzx_read_tree(p, base);
    uintptr_t list = rzx_visible_list(p, base);
    if (list) g_browse_list = list;
    int rows = rzx_list_rows(p, base, list), sel = -1;
    /* a playlist or filtered list indexes its own records, not the collection's */
    uintptr_t hdr = list ? rzx_q(p, rzx_q(p, list + 0x98) + 0x128) : 0, records = rzx_q(p, hdr);
    uint32_t counts[2] = {0, 0};
    rzx_rd(p, hdr + 8, counts, 8);
    uint32_t used = rzx_records(p, base, records, counts[0], counts[1]);
    if (!used && rows) {            /* no records of its own found: the collection's */
        records = rzx_q(p, g_browse_records);
        rzx_rd(p, g_browse_records + 8, counts, 8);
        used = rzx_records(p, base, records, counts[0], counts[1]);
    }
    if (!list || !g_browse_records) {
        g_browse.rows = g_browse.n = 0;
        if (InterlockedCompareExchange(&g_browse_scanning, 1, 0) == 0) {
            g_browse_proc = p;
            g_browse_base = base;
            HANDLE t = CreateThread(NULL, 0, rzx_browse_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
            else g_browse_scanning = 0;
        }
        return;
    }
    if (!rows || !used) { g_browse.rows = g_browse.n = 0; return; }
    if (!rzx_rd(p, list + 0x40, &sel, 4)) return;
    /* opening a folder also reloads the list: that is not a move in the list */
    if (last_rows >= 0 && (sel != last_sel || rows != last_rows) && GetTickCount() - g_tree_moved > 1500) {
        g_tree_mode = 0;
        g_browse_at = GetTickCount() | 1;
    }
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
        g_browse.row[i].title[0] = g_browse.row[i].artist[0] = g_browse.row[i].key[0] = g_browse.row[i].art[0] = 0;
        g_browse.row[i].bpm = g_browse.row[i].played = g_browse.row[i].rating = 0;
        if (rec && rzx_q(p, rec) == base + RZX_RECORD_VTABLE) {
            rzx_str(p, rzx_q(p, rec + 0x20), g_browse.row[i].title, sizeof(g_browse.row[i].title));
            rzx_str(p, rzx_q(p, rec + 0xD0), g_browse.row[i].artist, sizeof(g_browse.row[i].artist));
            rzx_str(p, rzx_q(p, rec + 0x210), g_browse.row[i].key, sizeof(g_browse.row[i].key));
            rzx_rd(p, rec + 0x3A8, &g_browse.row[i].bpm, 4);
            rzx_rd(p, rec + 0x378, &g_browse.row[i].rating, 1);
            if (g_browse.row[i].rating < 0 || g_browse.row[i].rating > 5) g_browse.row[i].rating = 0;
            rzx_str(p, rzx_q(p, rec + 0x3E8), g_browse.row[i].art, sizeof(g_browse.row[i].art));
            char file[520];
            rzx_str(p, rzx_q(p, rec + 0x3F0), file, sizeof(file));
            g_browse.row[i].played = file[0] && rzx_was_played(file);
            if (first + i == sel) rzx_details(p, rec, &g_browse.picked);
        }
        g_browse.n++;
    }
}

static int rzx_browse_showing(void) {
    return g_browse_at && (LONG)(GetTickCount() - (DWORD)g_browse_at) <= (LONG)(g_tree_mode ? RZX_TREE_MS : RZX_BROWSE_MS) &&
           (g_tree_mode ? g_tree.n : g_browse.n);
}
