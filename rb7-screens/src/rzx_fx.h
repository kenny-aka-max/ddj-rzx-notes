/* BEAT FX, units 1 (left deck side) and 2 (right), read from rekordbox 7.2.20's own effect panel (multi-FX
 * layout): three slots with a name, a beat length and an on button each, and
 * the channel buttons. The panel is a heap object found by its vtable. */
#define RZX_FX_PANEL_VT  g_prof.vt_fx_panel
#define RZX_FX_BUTTON_VT g_prof.vt_fx_button

/* The Beat FX names are rekordbox's own, read from the table it builds its
 * dropdown from: { char *name; int id; } in the dropdown's order. */
#define RZX_MAX_FX 64
static char g_fx_text[RZX_MAX_FX][20];
static const char *RZX_FX_NAMES[RZX_MAX_FX];
static int g_nfx, g_nlisted;            /* all names; those in the Multi list */
static int g_up = -1, g_down = -1, g_pitch_echo = -1;

/* rekordbox's own "set slot to entry n of that table" (panel, slot, n): what
 * choosing from the dropdown ends up in. MIDI only reaches slot 1's, so it is
 * called directly. Found by its first bytes and by the store of the slot's
 * effect id, so no address is built in; 0 = not found, and the picker steps. */
typedef void (*RzxSetEffect)(void *panel, int slot, int n);
static RzxSetEffect g_set_effect;

static void rzx_find_set_effect(const uint8_t *img, size_t size, uintptr_t base) {
    static const uint8_t START[] = {0x40, 0x53, 0x55, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x63, 0xFA, 0x48, 0x8B, 0xD9};
    static const uint8_t STORE[] = {0x89, 0xB4, 0xBB, 0x58, 0x05, 0x00, 0x00};
    int found = 0;
    for (size_t at = 0; at + 256 <= size; at += 16) {          /* functions are 16-aligned */
        if (memcmp(img + at, START, sizeof(START))) continue;
        for (size_t i = sizeof(START); i < 160; i++)
            if (!memcmp(img + at + i, STORE, sizeof(STORE))) {
                g_set_effect = (RzxSetEffect)(base + at);
                found++;
                break;
            }
    }
    if (found != 1) g_set_effect = NULL;
    rzx_log("set-effect routine: %s", g_set_effect ? "found" : "not found, the picker will step");
}

static void rzx_fx_names(HANDLE p, uintptr_t base) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    static int tried;
    if (tried++ || !rzx_rd(p, base, &dos, sizeof(dos)) || !rzx_rd(p, base + dos.e_lfanew, &nt, sizeof(nt))) return;
    size_t size = nt.OptionalHeader.SizeOfImage;
    if (size < 4096 || size > (1u << 30)) return;
    uint8_t *img = calloc(size, 1);
    if (!img) return;
    for (size_t at = 0; at < size; at += 4096)
        rzx_rd(p, base + at, img + at, size - at < 4096 ? size - at : 4096);
    /* The entries' name pointers lead to the heap, so look for three in a row
     * whose strings are the first three effects. The ids keep that cheap. */
    static const char *FIRST[3] = {"DELAY", "ECHO", "SPIRAL"};
    size_t table = 0;
    for (size_t at = 0; at + 48 <= size && !table; at += 8) {
        uint64_t v[3];
        uint32_t id[3];
        int k = 0;
        for (; k < 3; k++) {
            memcpy(&v[k], img + at + 16 * k, 8);
            memcpy(&id[k], img + at + 16 * k + 8, 4);
            if (v[k] < 0x10000 || v[k] >> 47 || id[k] >= 256) break;
        }
        if (k < 3 || id[0] == id[1] || id[0] == id[2] || id[1] == id[2]) continue;
        for (k = 0; k < 3; k++) {
            char got[8] = "";
            size_t len = strlen(FIRST[k]) + 1;
            if (!rzx_rd(p, (uintptr_t)v[k], got, len) || memcmp(got, FIRST[k], len)) break;
        }
        if (k == 3) table = at;
    }
    for (; table && g_nfx < RZX_MAX_FX - 1 && table + 16 * g_nfx + 8 <= size; g_nfx++) {
        uint64_t v;
        memcpy(&v, img + table + 16 * g_nfx, 8);
        if (v < 0x10000 || v >> 47) break;
        char name[20] = "";
        rzx_str(p, (uintptr_t)v, name, sizeof(name));
        int n = 0;
        while (n < 19 && name[n] >= 32 && name[n] < 127) n++;
        if (n < 2 || name[n]) break;
        memcpy(g_fx_text[g_nfx], name, n);
        RZX_FX_NAMES[g_nfx] = g_fx_text[g_nfx];
        if (!strcmp(g_fx_text[g_nfx], "UP ECHO")) g_up = g_nfx;
        if (!strcmp(g_fx_text[g_nfx], "DOWN ECHO")) g_down = g_nfx;
    }
    rzx_find_set_effect(img, size, base);
    free(img);
    g_nlisted = g_nfx;
    rzx_log("effect names read from rekordbox: %d, %s to %s", g_nfx, g_nfx ? g_fx_text[0] : "-", g_nfx ? g_fx_text[g_nfx - 1] : "-");
    /* the one name not in the table: Single mode's PITCH ECHO */
    if (g_up >= 0 && g_down >= 0) {
        g_pitch_echo = g_nfx;
        strcpy(g_fx_text[g_nfx], "PITCH ECHO");
        RZX_FX_NAMES[g_nfx] = g_fx_text[g_nfx];
        g_nfx++;
    }
}

/* the k-th line of the dropdown, -1 past its end. Single mode shows PITCH ECHO
 * where Multi has UP ECHO and DOWN ECHO. */
static int rzx_fx_listed(int single, int k) {
    if (single && g_pitch_echo >= 0) {
        if (k == g_up) return g_pitch_echo;
        if (k >= g_down) k++;
    }
    return k < g_nlisted ? k : -1;
}

typedef struct {
    int found, on, effect, channel;   /* effect = place in RZX_FX_NAMES, channel = XZ image index */
    char beat[16];                    /* "1", "1/2", "50%" */
    struct { int effect, on; char beat[16]; } slot[3];
    char release[24];                 /* the effect on unit 1's RELEASE FX lever */
    int single;                       /* the unit's own Combo FX mode: Single, not Multi */
} RzxFx;
static RzxFx g_fx[2];                  /* [0] = unit 1, left side; [1] = unit 2 */

static volatile uintptr_t g_fx_panel[2], g_release_panel[2];
/* In Single mode the unit has a panel of its own: the effect's name, on state
 * and beat length hang off the buttons at +0x108 and +0x140. */
static volatile uintptr_t g_single_panel[2];
static volatile uintptr_t g_cfx_panel;

/* The colour FX bar's two mode buttons ("..." and ".") are at +0x130 and +0x138
 * (DEFAULT and USER follow at +0x150 and +0x158).
 * rekordbox 7 no longer has MIDI controls for them, so the controller's SINGLE
 * and MULTI buttons click them: virtual slot 44 is juce's
 * Button::handleCommandMessage, checked by its first bytes before any call. */
#define RZX_CLICK_SLOT 44
static uintptr_t rzx_cfx_button(HANDLE p, uintptr_t panel, int which) {
    static const uint8_t HANDLER[6] = {0x81, 0xFA, 0x99, 0x4F, 0x3F, 0x2F};
    uint8_t got[6];
    uintptr_t button = rzx_q(p, panel + 0x130 + 8 * which);
    uintptr_t fn = button ? rzx_q(p, rzx_q(p, button) + 8 * RZX_CLICK_SLOT) : 0;
    return fn && rzx_rd(p, fn, got, 6) && !memcmp(got, HANDLER, 6) ? button : 0;
}

/* The button that carries an effect's name and switches it on: one per Multi
 * strip, and one in the Single bar (strip -1). It takes clicks as the mode
 * buttons do; juce keeps its on state in the byte at +0x231. */
static uintptr_t rzx_cfx_onoff(HANDLE p, int strip, int *on) {
    static const uint8_t HANDLER[6] = {0x81, 0xFA, 0x99, 0x4F, 0x3F, 0x2F};
    uintptr_t panel = g_cfx_panel, owner, button, fn;
    uint8_t got[6], state = 0;
    if (!panel || !p) return 0;
    if (strip < 0) {
        uintptr_t single = rzx_q(p, panel + 0x148);
        owner = single ? rzx_q(p, single + 0x118) : 0;
    } else {
        uintptr_t multi = rzx_q(p, panel + 0x140);
        owner = multi ? rzx_q(p, multi + 0x108 + 8 * strip) : 0;
    }
    button = owner ? rzx_q(p, owner + 0x118) : 0;
    if (strip < 0 && owner) {   /* the Single bar has two; only the one on show counts */
        uint8_t shown = 0;
        if (!button || !rzx_rd(p, button + 0xE8, &shown, 1) || !(shown & 2)) {
            button = rzx_q(p, owner + 0x148);
            if (!button || !rzx_rd(p, button + 0xE8, &shown, 1) || !(shown & 2)) return 0;
        }
    }
    fn = button ? rzx_q(p, rzx_q(p, button) + 8 * RZX_CLICK_SLOT) : 0;
    if (!fn || !rzx_rd(p, fn, got, 6) || memcmp(got, HANDLER, 6) || !rzx_rd(p, button + 0x231, &state, 1) || state > 1) return 0;
    *on = state;
    return button;
}

/* there is a panel per unit; +0x1A8 is the unit number */
static int rzx_is_release(HANDLE p, uintptr_t base, uintptr_t o, int u) {
    uint32_t unit = 0;
    return o && g_prof.vt_release > 1 && rzx_q(p, o) == base + g_prof.vt_release && rzx_rd(p, o + 0x1A8, &unit, 4) && unit == u + 1u;
}
static volatile LONG g_fx_scanning;
static HANDLE g_fx_proc;
static uintptr_t g_fx_base;

/* Both units have the same panels; the unit number, 1 or 2, is at -0x230. */
static int rzx_fx_unit(HANDLE p, uintptr_t o, int u) {
    uint32_t unit = 0;
    return rzx_rd(p, o - 0x230, &unit, 4) && unit == u + 1u;
}

static int rzx_fx_is_panel(HANDLE p, uintptr_t base, uintptr_t o, int u) {
    return o && rzx_q(p, o) == base + RZX_FX_PANEL_VT && rzx_fx_unit(p, o, u) &&
           rzx_q(p, rzx_q(p, o + 0x28)) == base + RZX_FX_BUTTON_VT;
}

static int rzx_fx_is_single(HANDLE p, uintptr_t base, uintptr_t o, int u) {
    return o && g_prof.vt_fx_single > 1 && rzx_q(p, o) == base + g_prof.vt_fx_single && rzx_fx_unit(p, o, u) &&
           rzx_q(p, rzx_q(p, o + 0x108)) == base + RZX_FX_BUTTON_VT;
}

/* Finds both units' panels. */
static DWORD WINAPI rzx_fx_thread(LPVOID unused) {
    (void)unused;
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000, best[2] = {0, 0}, release[2] = {0, 0}, single[2] = {0, 0}, cfx = 0;
    DWORD began = GetTickCount();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    while (buf && VirtualQueryEx(g_fx_proc, (LPCVOID)at, &m, sizeof(m))) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += 1 << 20) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (!rzx_rd(g_fx_proc, c, buf, len)) continue;
                for (size_t i = 0; i < len / 8; i++) {
                    uint64_t v = ((const uint64_t *)buf)[i];
                    uintptr_t o = c + i * 8;
                    for (int u = 0; u < 2; u++) {
                        if (!release[u] && g_prof.vt_release > 1 && v == g_fx_base + g_prof.vt_release &&
                            rzx_is_release(g_fx_proc, g_fx_base, o, u))
                            release[u] = o;
                        if (v == g_fx_base + RZX_FX_PANEL_VT && (!best[u] || o < best[u]) && rzx_fx_is_panel(g_fx_proc, g_fx_base, o, u))
                            best[u] = o;
                        if (g_prof.vt_fx_single > 1 && v == g_fx_base + g_prof.vt_fx_single && (!single[u] || o < single[u]) &&
                            rzx_fx_is_single(g_fx_proc, g_fx_base, o, u))
                            single[u] = o;
                    }
                    if (!cfx && g_prof.vt_cfx > 1 && v == g_fx_base + g_prof.vt_cfx &&
                        rzx_cfx_button(g_fx_proc, o, 0) && rzx_cfx_button(g_fx_proc, o, 1))
                        cfx = o;
                }
            }
        if (end <= at) break;
        at = end;
    }
    free(buf);
    for (int u = 0; u < 2; u++) {
        g_fx_panel[u] = best[u];
        g_release_panel[u] = release[u];
        g_single_panel[u] = single[u];
    }
    g_cfx_panel = cfx;
    rzx_log("color fx panel: %s", cfx ? "found" : "not found");
    rzx_scan_done("fx", began, best[0] && best[1], &g_fx_scanning);
    return 0;
}

/* A slot's effect name as it is right now, for the picker to step by. */
static HANDLE g_fx_reader;
static int rzx_fx_name(int side, int slot, char *out, int size) {
    uintptr_t panel = g_fx_panel[side], button;
    out[0] = 0;
    if (!panel || !g_fx_reader) return 0;
    if (g_fx[side].single) {
        uintptr_t single = g_single_panel[side];
        if (!single || slot) return 0;
        button = rzx_q(g_fx_reader, single + 0x108);
    } else button = rzx_q(g_fx_reader, panel + 0x28 + 8 * slot);
    rzx_str(g_fx_reader, rzx_q(g_fx_reader, button + 0x198), out, size);
    return out[0] != 0;
}

static UINT g_set_msg;
static WNDPROC g_rb_wndproc;
static uintptr_t g_rb_base;

/* Multi mode's six strips. The panel holds them in the order master, 4, 3, 2,
 * 1, sampler (matched against the bar on screen); RZX_CFX_AT gives the one
 * shown at each place of the controller's screen: sampler, 3, 1, 2, 4, master.
 * Each has a juce ComboBox at +0x130: its items at +0x158 (144 bytes each,
 * count at +0x164), and the shown text in the label at +0x1D8. */
static struct { int nitem, cur[6]; char item[16][16]; } g_cfxm;
static const int RZX_CFX_AT[6] = {5, 2, 4, 3, 1, 0};
static volatile LONG g_cfx_single;       /* the effect on the Single bar: its number + 1 */

static uintptr_t rzx_cfx_box(HANDLE p, int strip) {
    uintptr_t multi = g_cfx_panel ? rzx_q(p, g_cfx_panel + 0x140) : 0;
    uintptr_t comp = multi ? rzx_q(p, multi + 0x108 + 8 * strip) : 0;
    return comp ? rzx_q(p, comp + 0x130) : 0;
}

static void rzx_read_cfx(HANDLE p) {
    char now[32];
    for (int strip = 0; strip < 6; strip++) {
        uintptr_t box = rzx_cfx_box(p, strip), items = box ? rzx_q(p, box + 0x158) : 0;
        int n = 0, cur = -1;
        if (!items || !rzx_rd(p, box + 0x164, &n, 4) || n < 1 || n > 16) continue;
        rzx_str(p, rzx_q(p, rzx_q(p, box + 0x1D8) + 0x208), now, sizeof(now));
        for (int k = 0; k < n; k++) {
            rzx_str(p, rzx_q(p, items + 144 * k), g_cfxm.item[k], sizeof(g_cfxm.item[k]));
            if (now[0] && !strcmp(now, g_cfxm.item[k])) cur = k;
        }
        g_cfxm.cur[strip] = cur;
        g_cfxm.nitem = n;
    }
}

/* On rekordbox's interface thread: move a strip's dropdown with its own arrow
 * key handling (juce ComboBox::keyPressed, virtual slot 32, checked by bytes). */
static void rzx_cfx_apply(int strip, int want) {
    static const uint8_t ARROW[7] = {0x41, 0x81, 0xF8, 0x26, 0x00, 0x01, 0x00};
    struct { int code, mods, text; } key = {0, 0, 0};
    uint8_t head[24];
    uintptr_t box = rzx_cfx_box(g_fx_reader, strip), fn;
    int found = 0;
    if (strip < 0 || strip > 5 || !box) return;
    fn = rzx_q(g_fx_reader, rzx_q(g_fx_reader, box) + 8 * 32);
    if (!fn || !rzx_rd(g_fx_reader, fn, head, sizeof(head))) return;
    for (int i = 0; i + 7 <= (int)sizeof(head); i++) found |= !memcmp(head + i, ARROW, 7);
    rzx_read_cfx(g_fx_reader);
    int cur = g_cfxm.cur[strip];
    if (!found || cur < 0 || want < 0 || want >= g_cfxm.nitem) return;
    key.code = want > cur ? 0x10028 : 0x10026;              /* down, up */
    for (int k = abs(want - cur); k > 0; k--)
        ((char (*)(void *, void *))fn)((void *)box, &key);
}

static LRESULT CALLBACK rzx_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == g_set_msg && w == 16) {                    /* click a colour FX mode button */
        uintptr_t panel = g_cfx_panel, button;
        if (panel && rzx_q(g_fx_reader, panel) == g_rb_base + g_prof.vt_cfx &&
            (button = rzx_cfx_button(g_fx_reader, panel, (int)l & 1))) {
            typedef void (*Click)(void *, int);
            ((Click)rzx_q(g_fx_reader, rzx_q(g_fx_reader, button) + 8 * RZX_CLICK_SLOT))((void *)button, 0x2F3F4F99);
            rzx_log("color fx mode button %d clicked", (int)l);
        }
        return 0;
    }
    if (m == g_set_msg && w == 18) {          /* switch on what is off: 0 = Single's, 1 = the strips */
        if (!g_cfx_panel || rzx_q(g_fx_reader, g_cfx_panel) != g_rb_base + g_prof.vt_cfx) return 0;
        int first = l ? 0 : -1, last = l ? 5 : -1;
        for (int strip = first; strip <= last; strip++) {
            int on = 0;
            uintptr_t button = rzx_cfx_onoff(g_fx_reader, strip, &on);
            if (button && !on) {
                typedef void (*Click)(void *, int);
                ((Click)rzx_q(g_fx_reader, rzx_q(g_fx_reader, button) + 8 * RZX_CLICK_SLOT))((void *)button, 0x2F3F4F99);
            }
            rzx_log("color fx strip %d: %s", strip, !button ? "button not found" : on ? "was on" : "switched on");
        }
        return 0;
    }
    if (m == g_set_msg && w == 17) {                    /* strip << 8 | list entry */
        rzx_cfx_apply((int)(l >> 8), (int)(l & 255));
        return 0;
    }
    if (m == g_set_msg) {
        int u = (int)w / 3, slot = (int)w % 3;          /* w = unit * 3 + slot */
        uintptr_t panel = w < 6 ? g_fx_panel[u] : 0;
        int count = 0;
        /* only on a live panel whose list is the one we read */
        if (g_set_effect && rzx_fx_is_panel(g_fx_reader, g_rb_base, panel, u) &&
            rzx_rd(g_fx_reader, panel - 872 + 0x370, &count, 4) && count == g_nlisted &&
            (int)l >= 0 && (int)l < count) {
            g_set_effect((void *)(panel - 872), slot, (int)l);
            rzx_log("set unit %d slot %d to %s", u + 1, slot + 1, g_fx_text[l]);
        } else rzx_log("set effect skipped (list of %d, expected %d)", count, g_nlisted);
        return 0;
    }
    return CallWindowProcW(g_rb_wndproc, h, m, w, l);
}

static BOOL CALLBACK rzx_main_window(HWND h, LPARAM out) {
    DWORD pid = 0;
    wchar_t title[32] = L"";
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
    GetWindowTextW(h, title, 32);
    if (wcscmp(title, L"rekordbox")) return TRUE;
    *(HWND *)out = h;
    return FALSE;
}

/* hands a request to rekordbox's interface thread */
static int rzx_post(WPARAM what, LPARAM arg) {
    static HWND hooked;
    HWND h = NULL;
    EnumWindows(rzx_main_window, (LPARAM)&h);
    if (!h) return 0;
    if (h != hooked) {
        g_set_msg = RegisterWindowMessageA("rzx_set_effect");
        g_rb_wndproc = (WNDPROC)GetWindowLongPtrW(h, GWLP_WNDPROC);
        if (!g_set_msg || !g_rb_wndproc) return 0;
        SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)rzx_wndproc);
        hooked = h;
    }
    return PostMessageW(h, g_set_msg, what, arg) != 0;
}

/* asks for slot to be set to entry n; 0 if that cannot be done here */
static int rzx_fx_set(int side, int slot, int n) {
    if (!g_set_effect || !g_fx_panel[side] || n >= g_nlisted) return 0;
    return rzx_post((WPARAM)(side * 3 + slot), (LPARAM)n);
}

/* Multi mode: the multi panel (+0x140) is the visible one (juce's flag, bit 1
 * of +0xE8). Unknown counts as multi, so nothing gets pressed. */
static int rzx_cfx_multi(void) {
    uintptr_t panel = g_cfx_panel, multi;
    uint8_t flags;
    if (!panel || !g_fx_reader) return 1;
    multi = rzx_q(g_fx_reader, panel + 0x140);
    return !multi || !rzx_rd(g_fx_reader, multi + 0xE8, &flags, 1) || (flags & 2) != 0;
}

/* which: 0 = the button at +0x130, 1 = the one at +0x138 */
static void rzx_cfx_click(int which) {
    if (g_cfx_panel) rzx_post(16, which);
}

/* one unit's panels into g_fx[u] */
static void rzx_read_unit(HANDLE p, uintptr_t base, int u) {
    RzxFx *fx = &g_fx[u];
    uintptr_t panel = g_fx_panel[u], release = g_release_panel[u], single = g_single_panel[u];
    char rel[sizeof(fx->release)] = "";
    if (g_prof.vt_release <= 1 || rzx_is_release(p, base, release, u))
        if (release) rzx_str(p, rzx_q(p, rzx_q(p, release + 0x210) + 0x198), rel, sizeof(rel));
    memcpy(fx->release, rel, sizeof(rel));
    if (!rzx_fx_is_panel(p, base, panel, u)) { fx->found = 0; return; }
    /* the first slot that is switched on, else the first slot */
    int slot = 0;
    uint8_t on = 0;
    for (int i = 2; i >= 0; i--) {
        uint8_t lit = 0;
        if (rzx_rd(p, rzx_q(p, panel + 0x28 + 8 * i) + 0x231, &lit, 1) && lit == 1) { slot = i; on = 1; }
    }
    char name[32] = "";
    rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x28 + 8 * slot) + 0x198), name, sizeof(name));
    int effect = -1;
    for (int i = 0; i < g_nfx; i++)
        if (!_stricmp(name, RZX_FX_NAMES[i])) effect = i;
    for (int k = 0; k < 3; k++) {
        uint8_t lit = 0;
        rzx_rd(p, rzx_q(p, panel + 0x28 + 8 * k) + 0x231, &lit, 1);
        fx->slot[k].on = lit == 1;
        rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x28 + 8 * k) + 0x198), name, sizeof(name));
        fx->slot[k].effect = -1;
        for (int i = 0; i < g_nfx; i++)
            if (!_stricmp(name, RZX_FX_NAMES[i])) fx->slot[k].effect = i;
        fx->slot[k].beat[0] = 0;
        rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x2C8 + 8 * k) + 0x208), fx->slot[k].beat, sizeof(fx->slot[k].beat));
    }
    fx->effect = effect;
    fx->on = on;
    /* Single vs Multi, a field of this same object (found live: the byte at
     * panel-0x280 goes 2 (Multi) <-> 0 (Single) when the unit's own mode is
     * switched; this covers both its Beat FX and Sound Color FX sides). */
    uint8_t mode = 2;
    rzx_rd(p, panel - 0x280, &mode, 1);
    fx->single = mode == 0;
    fx->beat[0] = 0;
    rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x2C8 + 8 * slot) + 0x208), fx->beat, sizeof(fx->beat));
    if (fx->single && rzx_fx_is_single(p, base, single, u)) {
        uintptr_t button = rzx_q(p, single + 0x108);
        uint8_t lit = 0;
        rzx_rd(p, button + 0x231, &lit, 1);
        rzx_str(p, rzx_q(p, button + 0x198), name, sizeof(name));
        for (int k = 0; k < 3; k++) {
            fx->slot[k].effect = -1;
            fx->slot[k].on = 0;
            fx->slot[k].beat[0] = 0;
        }
        for (int i = 0; i < g_nfx; i++)
            if (!_stricmp(name, RZX_FX_NAMES[i])) fx->slot[0].effect = i;
        rzx_str(p, rzx_q(p, rzx_q(p, single + 0x140) + 0x208), fx->slot[0].beat, sizeof(fx->slot[0].beat));
        fx->slot[0].on = lit == 1;
        fx->effect = fx->slot[0].effect;
        fx->on = lit == 1;
        memcpy(fx->beat, fx->slot[0].beat, sizeof(fx->beat));
    }
    /* channels 1-4, sampler, master -> the XZ's channel images */
    static const int IMAGE[6] = {996, 998, 1000, 1002, 1024, 1014};
    uintptr_t unit = rzx_q(p, panel + 0x290);
    fx->channel = 0;
    for (int i = 5; i >= 0; i--) {
        uint8_t lit = 0;
        if (rzx_rd(p, rzx_q(p, unit + 0x190 + 8 * i) + 0x231, &lit, 1) && lit == 1) fx->channel = IMAGE[i];
    }
    fx->found = 1;
}


static void rzx_read_fx(HANDLE p, uintptr_t base) {
    g_fx_reader = p;
    if (g_cfxmenu == 2) rzx_read_cfx(p);
    g_rb_base = base;
    rzx_fx_names(p, base);
    int lost = 0;
    for (int u = 0; u < 2; u++) {
        lost |= !rzx_fx_is_panel(p, base, g_fx_panel[u], u) ||
                (g_prof.vt_release > 1 && !rzx_is_release(p, base, g_release_panel[u], u)) ||
                (g_prof.vt_fx_single > 1 && !rzx_fx_is_single(p, base, g_single_panel[u], u));
        rzx_read_unit(p, base, u);
    }
    if (lost && InterlockedCompareExchange(&g_fx_scanning, 1, 0) == 0) {
        g_fx_proc = p;                  /* the scan looks for every panel */
        g_fx_base = base;
        HANDLE t = CreateThread(NULL, 0, rzx_fx_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
        else g_fx_scanning = 0;
    }
}
