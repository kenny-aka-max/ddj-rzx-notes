/* BEAT FX, unit 1, read from rekordbox 7.2.20's own effect panel (multi-FX
 * layout): three slots with a name, a beat length and an on button each, and
 * the channel buttons. The panel is a heap object found by its vtable. */
#define RZX_FX_PANEL_VT  g_prof.vt_fx_panel
#define RZX_FX_BUTTON_VT g_prof.vt_fx_button

typedef struct {
    int found, on, effect, channel;   /* effect 0..13 in XZ order, channel = XZ image index */
    char beat[16];                    /* "1", "1/2", "50%" */
    struct { int effect, on; char beat[16]; } slot[3];
    char release[24];                 /* the effect on unit 1's RELEASE FX lever */
} RzxFx;
static RzxFx g_fx;

static volatile uintptr_t g_fx_panel, g_release_panel;

/* there is a panel per unit; +0x1A8 is the unit number */
static int rzx_is_release(HANDLE p, uintptr_t base, uintptr_t o) {
    uint32_t unit = 0;
    return o && g_prof.vt_release > 1 && rzx_q(p, o) == base + g_prof.vt_release && rzx_rd(p, o + 0x1A8, &unit, 4) && unit == 1;
}
static volatile LONG g_fx_scanning;
static HANDLE g_fx_proc;
static uintptr_t g_fx_base;

static int rzx_fx_is_panel(HANDLE p, uintptr_t base, uintptr_t o) {
    return o && rzx_q(p, o) == base + RZX_FX_PANEL_VT &&
           rzx_q(p, rzx_q(p, o + 0x28)) == base + RZX_FX_BUTTON_VT;
}

/* FX1 is the lower of the two panel objects, so take the first one found. */
static DWORD WINAPI rzx_fx_thread(LPVOID unused) {
    (void)unused;
    MEMORY_BASIC_INFORMATION m;
    uint8_t *buf = malloc(1 << 20);
    uintptr_t at = 0x10000, best = 0, release = 0;
    DWORD began = GetTickCount();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    while (buf && VirtualQueryEx(g_fx_proc, (LPCVOID)at, &m, sizeof(m))) {
        uintptr_t start = (uintptr_t)m.BaseAddress, end = start + m.RegionSize;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE && m.Protect == PAGE_READWRITE && m.RegionSize <= (1u << 28))
            for (uintptr_t c = start; c < end; c += 1 << 20) {
                size_t len = end - c < (1 << 20) ? end - c : (1 << 20);
                rzx_scan_breathe();
                if (!rzx_rd(g_fx_proc, c, buf, len)) continue;
                for (size_t i = 0; i < len / 8; i++)
                    if (!release && g_prof.vt_release > 1 && ((const uint64_t *)buf)[i] == g_fx_base + g_prof.vt_release &&
                        rzx_is_release(g_fx_proc, g_fx_base, c + i * 8))
                        release = c + i * 8;
                    else if (((const uint64_t *)buf)[i] == g_fx_base + RZX_FX_PANEL_VT &&
                        (!best || c + i * 8 < best) && rzx_fx_is_panel(g_fx_proc, g_fx_base, c + i * 8))
                        best = c + i * 8;
            }
        if (end <= at) break;
        at = end;
    }
    free(buf);
    g_fx_panel = best;
    g_release_panel = release;
    rzx_scan_done("fx", began, best != 0, &g_fx_scanning);
    return 0;
}

static void rzx_read_fx(HANDLE p, uintptr_t base) {
    static const char *NAMES[14] = {"DELAY", "ECHO", "FLANGER", "SPIRAL", "PITCH", "REVERB", "ROLL",
                                    "TRANS", "PING PONG", "FILTER", "PHASER", "SLIP ROLL", "VINYL BRAKE", "HELIX"};
    uintptr_t panel = g_fx_panel;
    g_fx.found = 0;
    g_fx.release[0] = 0;
    uintptr_t release = g_release_panel;
    int lost = g_prof.vt_release > 1 && !rzx_is_release(p, base, release);
    if (!lost && release) rzx_str(p, rzx_q(p, rzx_q(p, release + 0x210) + 0x198), g_fx.release, sizeof(g_fx.release));
    if (lost && rzx_fx_is_panel(p, base, panel) && InterlockedCompareExchange(&g_fx_scanning, 1, 0) == 0) {
        g_fx_proc = p;                  /* the scan below looks for both panels */
        g_fx_base = base;
        HANDLE t = CreateThread(NULL, 0, rzx_fx_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
        else g_fx_scanning = 0;
    }
    if (!rzx_fx_is_panel(p, base, panel)) {
        if (InterlockedCompareExchange(&g_fx_scanning, 1, 0) == 0) {
            g_fx_proc = p;
            g_fx_base = base;
            HANDLE t = CreateThread(NULL, 0, rzx_fx_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
            else g_fx_scanning = 0;
        }
        return;
    }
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
    for (int i = 0; i < 14; i++)
        if (!_stricmp(name, NAMES[i])) effect = i;
    for (int k = 0; k < 3; k++) {
        uint8_t lit = 0;
        rzx_rd(p, rzx_q(p, panel + 0x28 + 8 * k) + 0x231, &lit, 1);
        g_fx.slot[k].on = lit == 1;
        rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x28 + 8 * k) + 0x198), name, sizeof(name));
        g_fx.slot[k].effect = -1;
        for (int i = 0; i < 14; i++)
            if (!_stricmp(name, NAMES[i])) g_fx.slot[k].effect = i;
        g_fx.slot[k].beat[0] = 0;
        rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x2C8 + 8 * k) + 0x208), g_fx.slot[k].beat, sizeof(g_fx.slot[k].beat));
    }
    g_fx.effect = effect;
    g_fx.on = on;
    g_fx.beat[0] = 0;
    rzx_str(p, rzx_q(p, rzx_q(p, panel + 0x2C8 + 8 * slot) + 0x208), g_fx.beat, sizeof(g_fx.beat));
    /* channels 1-4, sampler, master -> the XZ's channel images */
    static const int IMAGE[6] = {996, 998, 1000, 1002, 1024, 1014};
    uintptr_t unit = rzx_q(p, panel + 0x290);
    g_fx.channel = 0;
    for (int i = 5; i >= 0; i--) {
        uint8_t lit = 0;
        if (rzx_rd(p, rzx_q(p, unit + 0x190 + 8 * i) + 0x231, &lit, 1) && lit == 1) g_fx.channel = IMAGE[i];
    }
    g_fx.found = 1;
}
