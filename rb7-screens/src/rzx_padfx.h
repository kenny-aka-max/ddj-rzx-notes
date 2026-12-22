/* PAD FX assignments, from rekordbox's own PadFxSettings.xml: 16 pads (the
 * second eight with SHIFT) per deck for PAD FX1 (modeIndex 0) and PAD FX2 (1).
 * The file numbers the effects; names are those rekordbox showed for them. */
#pragma once

static struct RzxPad { char name[20], value[12]; } g_padfx[4][2][16];

static const char *rzx_padfx_name(int type) {
    /* rekordbox numbers the effects in the order of its own pick list:
     * BEAT FX from 0, SOUND COLOR FX from 19, SLIP LOOP 28, RELEASE FX from 29,
     * SCENE FX from 32. */
    static const char *const beat[] = { "DELAY", "ECHO", "SPIRAL", "REVERB", "TRANS", "FILTER LFO", "FLANGER",
        "PHASER", "ROBOT", "SLIP ROLL", "ROLL", "REV ROLL", "MT DELAY", "UP ECHO", "DOWN ECHO", "REV DELAY", "PAN" };
    static const char *const colour[] = { "CRUSH", "SPACE", "DUB ECHO", "PITCH", "HPF", "LPF", "SWEEP", "NOISE",
        "GATE COMP" };
    static const char *const release[] = { "V.BRAKE", "ECHO", "BACKSPIN" };
    static const char *const scene[] = { "BPF ECHO", "NOISE", "SPIRAL UP", "REVERB UP", "HPF ECHO", "LPF ECHO",
        "CRUSH ECHO", "SPIRAL DOWN", "REVERB DOWN" };
    if (type >= 0 && type < 17) return beat[type];
    if (type >= 19 && type < 28) return colour[type - 19];
    if (type == 28) return "SLIP LOOP";
    if (type >= 29 && type < 32) return release[type - 29];
    if (type >= 32 && type < 41) return scene[type - 32];
    return NULL;
}

static int rzx_attr(const char *from, const char *end, const char *name, int fallback) {
    const char *a = strstr(from, name);
    return a && a < end ? atoi(a + strlen(name)) : fallback;
}

/* Reads the file again when it has changed. */
static void rzx_read_padfx(void) {
    static DWORD checked;
    static FILETIME seen;
    if (checked && GetTickCount() - checked < 2000) return;
    checked = GetTickCount() | 1;
    char path[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("APPDATA", path, sizeof(path) - 64);
    if (!n || n >= sizeof(path) - 64) return;
    strcat(path, "\\Pioneer\\rekordbox6\\PadFxSettings.xml");
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info) || !CompareFileTime(&info.ftLastWriteTime, &seen) ||
        info.nFileSizeLow > (1u << 20)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char *text = calloc(info.nFileSizeLow + 1, 1);
    if (text && fread(text, 1, info.nFileSizeLow, f) == info.nFileSizeLow) {
        seen = info.ftLastWriteTime;
        for (const char *at = text; (at = strstr(at, "<PADFXINFO")) != NULL; at++) {
            const char *end = strstr(at, "/>");
            if (!end) break;
            int deck = rzx_attr(at, end, "deckNo=\"", 0) - 1, mode = rzx_attr(at, end, "modeIndex=\"", -1);
            int pad = rzx_attr(at, end, "padIndex=\"", -1), type = rzx_attr(at, end, "fxType=\"", -1);
            if (deck < 0 || deck > 3 || mode < 0 || mode > 1 || pad < 0 || pad > 15) continue;
            struct RzxPad *p = &g_padfx[deck][mode][pad];
            if (rzx_padfx_name(type)) snprintf(p->name, sizeof(p->name), "%s", rzx_padfx_name(type));
            else snprintf(p->name, sizeof(p->name), "FX %d", type);
            int num = rzx_attr(at, end, "numerator=\"", -1), den = rzx_attr(at, end, "denominator=\"", -1);
            int room = rzx_attr(at, end, "roomSize=\"", -1), colour = rzx_attr(at, end, " color=\"", -1);
            if (num > 0 && den == 1) snprintf(p->value, sizeof(p->value), "%d", num);
            else if (num > 0 && den > 0) snprintf(p->value, sizeof(p->value), "%d/%d", num, den);
            else if (room >= 0) snprintf(p->value, sizeof(p->value), "%d", room);
            else if (colour >= 0) snprintf(p->value, sizeof(p->value), "%d", colour);
            else if (type >= 32) snprintf(p->value, sizeof(p->value), "%d", rzx_attr(at, end, "leveldepth=\"", 0));
            else p->value[0] = 0;
        }
    }
    free(text);
    fclose(f);
}

/* Sampler slots, from SamplerSettings1.xml: <Track idx name ...>. idx 0..7 are
 * the left group (decks 1 and 3), 8..15 the right (decks 2 and 4); further
 * banks are taken to follow in sixteens (not seen yet). */
static char g_sampler[64][96];
static int g_sampler_bank;

/* Copies an XML attribute value, decoding its entities to UTF-8. */
static void rzx_xml_text(const char *s, char *out, int size) {
    static const struct { const char *e; char c; } E[] = {
        { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    int n = 0;
    while (*s == ' ') s++;
    while (*s && *s != '"' && n < size - 4) {
        unsigned c = (unsigned char)*s;
        if (c == '&' && s[1] == '#') {
            char *end;
            c = strtoul(s + (s[2] == 'x' ? 3 : 2), &end, s[2] == 'x' ? 16 : 10);
            s = *end == ';' ? end + 1 : end;
            if (c < 0x80) out[n++] = (char)c;
            else if (c < 0x800) { out[n++] = (char)(0xC0 | c >> 6); out[n++] = (char)(0x80 | (c & 63)); }
            else if (c < 0x10000) { out[n++] = (char)(0xE0 | c >> 12); out[n++] = (char)(0x80 | (c >> 6 & 63));
                                    out[n++] = (char)(0x80 | (c & 63)); }
            continue;
        }
        int k = 0;
        for (; k < 5; k++) if (!strncmp(s, E[k].e, strlen(E[k].e))) break;
        if (k < 5) { out[n++] = E[k].c; s += strlen(E[k].e); }
        else out[n++] = *s++;
    }
    out[n] = 0;
}

static void rzx_read_sampler(void) {
    static DWORD checked;
    static FILETIME seen;
    if (checked && GetTickCount() - checked < 1000) return;
    checked = GetTickCount() | 1;
    char path[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("APPDATA", path, sizeof(path) - 64);
    if (!n || n >= sizeof(path) - 64) return;
    strcat(path, "\\Pioneer\\rekordbox6\\SamplerSettings1.xml");
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info) || !CompareFileTime(&info.ftLastWriteTime, &seen) ||
        info.nFileSizeLow > (1u << 20)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char *text = calloc(info.nFileSizeLow + 1, 1);
    if (text && fread(text, 1, info.nFileSizeLow, f) == info.nFileSizeLow && strstr(text, "</PROPERTIES>")) {
        seen = info.ftLastWriteTime;
        memset(g_sampler, 0, sizeof(g_sampler));
        /* the first one is the live value; the copy inside SamplerSet lags */
        const char *bank = strstr(text, "name=\"visibleBankL\" val=\"");
        g_sampler_bank = bank ? atoi(bank + 25) & 3 : 0;
        for (const char *at = text; (at = strstr(at, "<Track ")) != NULL; at++) {
            const char *idx = strstr(at, "idx=\""), *name = strstr(at, " name=\"");
            if (!idx || !name) break;
            int slot = atoi(idx + 5);
            if (slot >= 0 && slot < 64) rzx_xml_text(name + 7, g_sampler[slot], sizeof(g_sampler[slot]));
        }
    }
    free(text);
    fclose(f);
}
