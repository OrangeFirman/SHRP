#include "utf8_path.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <direct.h>
#include <io.h>

static wchar_t *wide(const char *utf8) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = malloc((size_t)n * sizeof(wchar_t));
    if (w && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, w, n)) { free(w); w = NULL; }
    return w;
}

FILE *sh_fopen(const char *path, const char *mode) {
    wchar_t *wp = wide(path), *wm = wide(mode);
    FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
    if (!wp || !wm) errno = EINVAL;
    free(wp); free(wm);
    return f;
}

int sh_mkdir(const char *path) {
    wchar_t *wp = wide(path);
    if (!wp) { errno = EINVAL; return -1; }
    int r = _wmkdir(wp);
    free(wp);
    return r;
}

int sh_remove(const char *path) {
    wchar_t *wp = wide(path);
    if (!wp) { errno = EINVAL; return -1; }
    int r = _wremove(wp);
    free(wp);
    return r;
}

int sh_getenv(const char *name, char *out, size_t out_len) {
    wchar_t wname[64], value[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64)) return 0;
    DWORD n = GetEnvironmentVariableW(wname, value, 1024);
    if (!n || n >= 1024) return 0;
    return WideCharToMultiByte(CP_UTF8, 0, value, -1, out, (int)out_len, NULL, NULL) > 0;
}

void sh_utf8_argv(int *argc, char ***argv) {
    int n;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w) return;
    char **out = calloc((size_t)n + 1, sizeof(char *));
    for (int i = 0; out && i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        out[i] = malloc((size_t)len);
        if (out[i]) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, out[i], len, NULL, NULL);
    }
    LocalFree(w);
    if (out) { *argc = n; *argv = out; }
}

int sh_spawn(const char *exe, const char *args) {
    size_t n = strlen(exe) + strlen(args) + 8;
    char *line = malloc(n);
    if (!line) return 0;
    snprintf(line, n, "\"%s\" %s", exe, args);
    wchar_t *we = wide(exe), *wl = wide(line);
    free(line);
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    int ok = we && wl && CreateProcessW(we, wl, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    free(we); free(wl);
    return ok;
}
#else
#include <sys/stat.h>
int sh_spawn(const char *exe, const char *args) { (void)exe; (void)args; return 0; }
FILE *sh_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int sh_mkdir(const char *path) { return mkdir(path, 0700); }
int sh_remove(const char *path) { return remove(path); }
int sh_getenv(const char *name, char *out, size_t out_len) {
    const char *v = getenv(name);
    if (!v || strlen(v) >= out_len) return 0;
    strcpy(out, v);
    return 1;
}
void sh_utf8_argv(int *argc, char ***argv) { (void)argc; (void)argv; }
#endif
