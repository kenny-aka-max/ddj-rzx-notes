/* rekordbox's DDJ-RZX mapping leaves out needle search, which rzx_search.h
 * needs. Rather than editing the file in Program Files, rekordbox is handed a
 * copy with the two lines added whenever it opens the mapping to read it. */
#pragma once

static wchar_t g_map_copy[MAX_PATH];     /* rzx_mapping.csv beside rekordbox.exe */
static const char RZX_MAP_LINES[] =
    "\r\nNeedleSearch,NeedleSearch,KnobSliderHiRes,BC5B,0,1,2,3,,,,,,Fast,Needle Search slide\r\n"
    "#,NeedleSearch+Touch,Button,9C5B,0,1,2,3,,,,,,,Needle Search touch\r\n";

typedef HANDLE (WINAPI *RzxCreateFileFn)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static RzxCreateFileFn g_real_create_file;

/* Is this the mapping in rekordbox's own folder? (Not the user's in AppData.) */
static int rzx_is_mapping(const wchar_t *path) {
    static const wchar_t tail[] = L"MidiMappings\\DDJ-RZX.midi.csv";
    wchar_t want[MAX_PATH + 64], full[MAX_PATH + 64];
    size_t n = path ? wcslen(path) : 0, t = wcslen(tail);
    if (n < t) return 0;
    if (!GetFullPathNameW(path, MAX_PATH + 64, full, NULL)) return 0;
    DWORD len = GetModuleFileNameW(NULL, want, MAX_PATH);
    while (len && want[len - 1] != L'\\') len--;
    wcscpy(want + len, tail);
    return !_wcsicmp(full, want);
}

/* Writes the copy. Returns 0 if the original should be used as it is. */
static int rzx_make_mapping(const wchar_t *path) {
    static char text[1 << 20];
    DWORD n = 0, wrote = 0;
    HANDLE in = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (in == INVALID_HANDLE_VALUE) return 0;
    BOOL ok = ReadFile(in, text, sizeof(text) - 1, &n, NULL);
    CloseHandle(in);
    if (!ok || n == 0 || n >= sizeof(text) - 1) return 0;
    text[n] = 0;
    if (strstr(text, "NeedleSearch")) return 0;              /* already there */
    char copy[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, rzx_file(copy, "rzx_mapping.csv"), -1, g_map_copy, MAX_PATH)) return 0;
    HANDLE out = CreateFileW(g_map_copy, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (out == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(out, text, n, &wrote, NULL) && wrote == n;
    ok = ok && WriteFile(out, RZX_MAP_LINES, sizeof(RZX_MAP_LINES) - 1, &wrote, NULL);
    CloseHandle(out);
    return ok;
}

static HANDLE WINAPI rzx_hook_create_file(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                          DWORD how, DWORD flags, HANDLE templ) {
    if (how == OPEN_EXISTING && !(access & (GENERIC_WRITE | DELETE)) && rzx_is_mapping(path) && rzx_make_mapping(path)) {
        rzx_log("needle search: rekordbox is reading the mapping with the two lines added");
        path = g_map_copy;
    }
    return g_real_create_file(path, access, share, sa, how, flags, templ);
}
