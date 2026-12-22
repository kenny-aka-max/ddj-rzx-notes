/* Our files all sit beside rekordbox.exe (and so beside version.dll):
 *   rzx.ini          settings, and addresses for an unknown rekordbox version
 *   rzx.log          the log, when rzx.ini has log=1
 *   rzx_mapping.csv  the MIDI mapping copy handed to rekordbox
 * rekordbox may not create files in Program Files, so install.ps1 makes these
 * three and lets ordinary users write to them. */
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_rzx_dir[MAX_PATH];      /* with the trailing backslash */

/* The folder of a process's exe: ours in the DLL, rekordbox's from a tool. */
static void rzx_dir_of(HANDLE process) {
    char path[MAX_PATH];
    DWORD n = MAX_PATH;
    if (!QueryFullProcessImageNameA(process, 0, path, &n)) return;
    char *slash = strrchr(path, '\\');
    if (!slash) return;
    slash[1] = 0;
    memcpy(g_rzx_dir, path, strlen(path) + 1);
}

static const char *rzx_file(char out[MAX_PATH], const char *name) {
    if (!g_rzx_dir[0]) rzx_dir_of(GetCurrentProcess());
    snprintf(out, MAX_PATH, "%s%s", g_rzx_dir, name);
    return out;
}

/* A "key=number" line of rzx.ini. */
static int rzx_setting(const char *key, int otherwise) {
    char path[MAX_PATH], line[128];
    FILE *f = fopen(rzx_file(path, "rzx.ini"), "r");
    if (!f) return otherwise;
    size_t n = strlen(key);
    while (fgets(line, sizeof(line), f))
        if (!strncmp(line, key, n) && line[n] == '=') otherwise = atoi(line + n + 1);
    fclose(f);
    return otherwise;
}
