#include "launcher_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "cartridge.h"
#include "recomp_mod/sha256.h"
#include "recomp_persistence/atomic_file.h"

/* ---------------------------------------------------------------- helpers */

static void to_utf8(const wchar_t *w, char *out, size_t n) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL)) out[0] = 0;
}

static void to_wide(const char *s, wchar_t *out, size_t n) {
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)n)) out[0] = 0;
}

static int exists(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

static uint8_t *read_all(const wchar_t *path, size_t *len, size_t limit) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    *len = 0;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    uint8_t *data = NULL;
    if (GetFileSizeEx(h, &size) && size.QuadPart <= (LONGLONG)limit) {
        DWORD got = 0;
        data = malloc(size.QuadPart ? (size_t)size.QuadPart : 1);
        if (data && ReadFile(h, data, (DWORD)size.QuadPart, &got, NULL) && got == (DWORD)size.QuadPart) *len = got;
        else { free(data); data = NULL; }
    }
    CloseHandle(h);
    return data;
}

static int write_all(const wchar_t *path, const void *data, size_t len, DWORD disposition) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD put = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = WriteFile(h, data, (DWORD)len, &put, NULL) && put == len;
    return CloseHandle(h) && ok;
}

static int store_atomic(const wchar_t *path, const void *data, size_t len) {
    char utf8[MAX_PATH * 4];
    to_utf8(path, utf8, sizeof(utf8));
    return recomp_atomic_file_store(utf8, data, len) == 1;
}

static void delete_tree(const wchar_t *path) {
    wchar_t pattern[MAX_PATH], child[MAX_PATH];
    WIN32_FIND_DATAW fd;
    _snwprintf(pattern, MAX_PATH, L"%ls\\*", path);
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf(child, MAX_PATH, L"%ls\\%ls", path, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                delete_tree(child);
            else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(child);
            else { SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL); DeleteFileW(child); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(path);
}

static void hex(const uint8_t *b, size_t n, char *out) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[b[i] >> 4]; out[2 * i + 1] = d[b[i] & 15]; }
    out[2 * n] = 0;
}

static int file_sha256(const wchar_t *path, char out[65]) {
    size_t len;
    uint8_t *data = read_all(path, &len, (size_t)64 << 20), hash[32];
    if (!data) return 0;
    rmod_sha256_compute(data, len, hash);
    free(data);
    hex(hash, 32, out);
    return 1;
}

static FILE *open_log(const wchar_t *path) { return _wfopen(path, L"ab"); }

static void log_line(const wchar_t *path, const char *fmt, ...) {
    FILE *f = open_log(path);
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

/* Zig's clang and Zig itself read these from the environment. Another
 * toolchain on the player's PC (MSYS2, MinGW, Visual Studio, another Zig)
 * can set them and mix its headers or libraries into ours: CPATH with a
 * foreign psdk_inc breaks the C runtime build in winsock.h. The build uses
 * only the bundled compiler, so it drops them and logs which it dropped. */
static void isolate_compiler(const wchar_t *log_path) {
    static const char *const names[] = {
        "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH", "OBJCPLUS_INCLUDE_PATH",
        "LIBRARY_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX", "CCC_OVERRIDE_OPTIONS",
        "INCLUDE", "LIB", "LIBPATH", "EXTERNAL_INCLUDE", "CL", "_CL_",
        "ZIG_LIB_DIR", "ZIG_LIBC", "ZIG_VERBOSE_CC", "ZIG_VERBOSE_LINK", "ZIG_DEBUG_CMD",
        "NIX_CFLAGS_COMPILE", "NIX_LDFLAGS"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!getenv(names[i])) continue;
        log_line(log_path, "Ignoring %s from the environment.", names[i]);
        SetEnvironmentVariableA(names[i], NULL);
        _putenv_s(names[i], "");
    }
}

static void report(const Report *r, int percent, const wchar_t *text) {
    if (r && r->progress) r->progress(r->ctx, percent, text);
}

static int cancelled(const Report *r) { return r && r->cancel && *r->cancel; }

/* ------------------------------------------------------------------ setup */

static HANDLE job;
static int custom_data;

/* Leftovers of an interrupted build, including a temporary cartridge if the
 * launcher was stopped while the generator ran. */
static void remove_leftovers(const wchar_t *builds) {
    wchar_t path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    _snwprintf(path, MAX_PATH, L"%ls\\*", builds);
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcsncmp(fd.cFileName, L"staging-", 8) || !wcsncmp(fd.cFileName, L"old-", 4)) {
            _snwprintf(path, MAX_PATH, L"%ls\\%ls", builds, fd.cFileName);
            delete_tree(path);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* At start, when no other launcher holds the build lock. */
static void clean_at_start(const Launcher *l) {
    wchar_t builds[MAX_PATH], lock_path[MAX_PATH];
    _snwprintf(builds, MAX_PATH, L"%ls\\builds", l->data);
    _snwprintf(lock_path, MAX_PATH, L"%ls\\.lock", builds);
    HANDLE lock = CreateFileW(lock_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (lock == INVALID_HANDLE_VALUE) return;
    remove_leftovers(builds);
    CloseHandle(lock);
}

int sh_launcher_init(Launcher *l, const wchar_t *data_override, wchar_t *error, size_t error_len) {
    memset(l, 0, sizeof(*l));
    wchar_t sub[MAX_PATH];
    if (!GetModuleFileNameW(NULL, l->install, MAX_PATH)) return 0;
    wchar_t *slash = wcsrchr(l->install, L'\\');
    if (slash) *slash = 0;
    /* A release keeps everything but the launcher in files\, so unzipping
     * shows only the launcher and a README (package_native.py). */
    _snwprintf(sub, MAX_PATH, L"%ls\\files\\runtime", l->install);
    if (GetFileAttributesW(sub) != INVALID_FILE_ATTRIBUTES) wcsncat(l->install, L"\\files", MAX_PATH - wcslen(l->install) - 1);
    /* RecompLauncher passes {data} (RECOMPLAUNCHER_DATA), inside the game's
     * install there; it backs up and moves that folder with the game. */
    DWORD given = data_override ? 0 : GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", sub, MAX_PATH);
    if (given && given < MAX_PATH) data_override = sub;
    if (data_override) {
        if (!GetFullPathNameW(data_override, MAX_PATH, l->data, NULL)) return 0;
        custom_data = 1;
    } else {
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", sub, MAX_PATH);
        if (!n || n >= MAX_PATH) { _snwprintf(error, error_len, L"LOCALAPPDATA is not set, so there is nowhere to keep the game."); return 0; }
        _snwprintf(l->data, MAX_PATH, L"%ls\\SweetHomeRecomp", sub);
    }
    static const wchar_t *dirs[] = {L"", L"\\builds", L"\\logs", L"\\zig-cache", L"\\battery", L"\\states"};
    for (int i = 0; i < 6; i++) {
        _snwprintf(sub, MAX_PATH, L"%ls%ls", l->data, dirs[i]);
        if (!CreateDirectoryW(sub, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            _snwprintf(error, error_len, L"Cannot create %ls. Check permissions and free space.", sub);
            return 0;
        }
    }
    /* Children (Zig, the generator) die with the launcher, never orphaned. */
    job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {0};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
    _snwprintf(sub, MAX_PATH, L"%ls\\zig-cache\\global", l->data);
    SetEnvironmentVariableW(L"ZIG_GLOBAL_CACHE_DIR", sub);
    _snwprintf(sub, MAX_PATH, L"%ls\\zig-cache\\local", l->data);
    SetEnvironmentVariableW(L"ZIG_LOCAL_CACHE_DIR", sub);
    clean_at_start(l);
    return 1;
}

void sh_last_log(const Launcher *l, wchar_t *out, size_t out_len) {
    _snwprintf(out, out_len, L"%ls\\logs\\last-build.log", l->data);
}

/* --------------------------------------------------------------- settings */

void sh_settings_load(Launcher *l) {
    wchar_t path[MAX_PATH];
    size_t len;
    _snwprintf(path, MAX_PATH, L"%ls\\launcher.ini", l->data);
    char *text = (char *)read_all(path, &len, 65536);
    if (!text) return;
    char *copy = malloc(len + 1);
    memcpy(copy, text, len);
    copy[len] = 0;
    for (char *line = strtok(copy, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (!strncmp(line, "rom=", 4)) to_wide(line + 4, l->rom, MAX_PATH);
        else if (!strncmp(line, "ips=", 4)) to_wide(line + 4, l->ips, MAX_PATH);
    }
    free(copy);
    free(text);
}

int sh_settings_save(const Launcher *l) {
    char rom[MAX_PATH * 4], ips[MAX_PATH * 4], text[MAX_PATH * 8 + 32];
    wchar_t path[MAX_PATH];
    to_utf8(l->rom, rom, sizeof(rom));
    to_utf8(l->ips, ips, sizeof(ips));
    int n = snprintf(text, sizeof(text), "rom=%s\nips=%s\n", rom, ips);
    _snwprintf(path, MAX_PATH, L"%ls\\launcher.ini", l->data);
    return store_atomic(path, text, (size_t)n);
}

void sh_forget_files(Launcher *l) {
    wchar_t path[MAX_PATH];
    l->rom[0] = l->ips[0] = 0;
    _snwprintf(path, MAX_PATH, L"%ls\\launcher.ini", l->data);
    DeleteFileW(path);
}

/* ------------------------------------------------------------ the inputs */

/* The first supported ROM and IPS in the folder, by name. With both
 * translations there, that is SH100.IPS; the IPS field's Browse picks the
 * other. */
int sh_pick_folder(Launcher *l, const wchar_t *folder, wchar_t *error, size_t error_len) {
    static const wchar_t *patterns[] = {L"*.nes", L"*.ips"};
    wchar_t found[2][MAX_PATH] = {{0}}, pattern[MAX_PATH], path[MAX_PATH];
    for (int kind = 0; kind < 2; kind++) {
        WIN32_FIND_DATAW fd;
        _snwprintf(pattern, MAX_PATH, L"%ls\\%ls", folder, patterns[kind]);
        HANDLE h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            _snwprintf(path, MAX_PATH, L"%ls\\%ls", folder, fd.cFileName);
            size_t len;
            uint8_t *data = read_all(path, &len, 4u << 20);
            int ok = data && (kind == 0 ? sh_source_matches(data, len) : sh_patch_matches(data, len));
            free(data);
            if (ok) { wcscpy(found[kind], path); break; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!found[0][0]) {
        _snwprintf(error, error_len, L"No supported Sweet Home ROM is in that folder. Choose the folder with your Sweet Home (Japan) ROM: the original cartridge dump or its mapper 2 conversion, untranslated or already in English.");
        return 0;
    }
    size_t len;
    uint8_t *data = read_all(found[0], &len, 4u << 20);
    int translated = data && sh_rom_kind(data, len) == 2;
    free(data);
    if (translated) {   /* already in English: no patch needed */
        wcscpy(l->rom, found[0]);
        l->ips[0] = 0;
        return 1;
    }
    if (!found[1][0]) {
        _snwprintf(error, error_len, L"The English patch is not in that folder. Get Patch 1.00 by Gaijin Productions, extract SH100.IPS and place it beside your ROM (JMN and TheSiege's translation 2.0 works too).");
        wcscpy(l->rom, found[0]);
        return 0;
    }
    wcscpy(l->rom, found[0]);
    wcscpy(l->ips, found[1]);
    return 1;
}

/* Cache key: everything that decides what a build produces. */
static int compute_key(Launcher *l, wchar_t *message, size_t message_len) {
    static const wchar_t *parts[] = {
        L"runtime\\sh_runtime.a", L"runtime\\main.o", L"runtime\\SDL2.lib", L"runtime\\SDL2.dll",
        L"runtime\\cflags.txt", L"runtime\\game.rc", L"runtime\\sweet-home.ico", L"recompiler\\NESRecomp.exe", L"recompiler\\game.toml",
        L"recompiler\\opening-seeds.txt", L"toolchain\\zig.json"};
    size_t cap = 16384, used = 0;
    char *text = malloc(cap), digest[65], name[MAX_PATH * 4];
    wchar_t path[MAX_PATH];
    used += (size_t)snprintf(text + used, cap - used, "patched=%s\nnesrecomp=%s\n", l->patched, SH_NESRECOMP_REV);
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        _snwprintf(path, MAX_PATH, L"%ls\\%ls", l->install, parts[i]);
        if (!file_sha256(path, digest)) {
            _snwprintf(message, message_len, L"The launcher's files are incomplete: %ls is missing. Reinstall the launcher.", path);
            free(text);
            return 0;
        }
        to_utf8(parts[i], name, sizeof(name));
        used += (size_t)snprintf(text + used, cap - used, "%s=%s\n", name, digest);
    }
    WIN32_FIND_DATAW fd;
    _snwprintf(path, MAX_PATH, L"%ls\\runtime\\include\\*.h", l->install);
    HANDLE h = FindFirstFileW(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {   /* NTFS lists names in order, so the key is stable. */
            _snwprintf(path, MAX_PATH, L"%ls\\runtime\\include\\%ls", l->install, fd.cFileName);
            if (!file_sha256(path, digest)) continue;
            to_utf8(fd.cFileName, name, sizeof(name));
            used += (size_t)snprintf(text + used, cap - used, "include/%s=%s\n", name, digest);
        } while (FindNextFileW(h, &fd) && used < cap - 200);
        FindClose(h);
    }
    uint8_t hash[32];
    rmod_sha256_compute((const uint8_t *)text, used, hash);
    hex(hash, 32, l->key);
    free(text);
    _snwprintf(l->build, MAX_PATH, L"%ls\\builds\\%.16hs", l->data, l->key);
    return 1;
}

/* The IPS is read only for an untranslated ROM; a translated one needs none. */
static int prepare(Launcher *l, ShCartridge *cart, wchar_t *message, size_t message_len) {
    size_t rom_len, ips_len = 0;
    l->patched[0] = 0;
    l->prepatched = 0;
    if (!l->rom[0]) { _snwprintf(message, message_len, L"Choose your Sweet Home ROM and the English patch."); return 0; }
    uint8_t *rom = read_all(l->rom, &rom_len, 4u << 20), *ips = NULL;
    if (!rom) { _snwprintf(message, message_len, L"Cannot read %ls. Check that the file still exists.", l->rom); return 0; }
    if (sh_rom_kind(rom, rom_len) == 1) {
        if (!l->ips[0]) {
            free(rom);
            _snwprintf(message, message_len, L"Now choose the English patch: SH100.IPS from Patch 1.00 by Gaijin Productions (from Zophar's Domain), or JMN and TheSiege's translation 2.0.");
            return 0;
        }
        if (!(ips = read_all(l->ips, &ips_len, 1u << 20))) {
            free(rom);
            _snwprintf(message, message_len, L"Cannot read %ls. Check that the file still exists.", l->ips);
            return 0;
        }
    }
    int ok = sh_prepare(rom, rom_len, ips, ips_len, cart);
    free(rom); free(ips);
    if (!ok) {
        to_wide(cart->error, message, message_len);
        if (strstr(cart->error, "IPS")) wcsncat(message, L" Get the English patch from Zophar's Domain.", message_len - wcslen(message) - 1);
        return 0;
    }
    snprintf(l->patched, sizeof(l->patched), "%s", cart->version->patched_prg);
    l->prepatched = cart->prepatched;
    return 1;
}

int sh_verify(Launcher *l, wchar_t *message, size_t message_len) {
    static ShCartridge cart;
    if (!prepare(l, &cart, message, message_len)) return 0;
    if (!compute_key(l, message, message_len)) return 0;
    if (l->prepatched) _snwprintf(message, message_len, L"Your English ROM is verified: %hs.", cart.version->name);
    else _snwprintf(message, message_len, L"Your ROM and patch are verified: %hs.", cart.version->name);
    return 1;
}

int sh_recomplauncher(void) {
    wchar_t value[8];
    DWORD n = GetEnvironmentVariableW(L"RECOMPLAUNCHER", value, 8);
    return n == 1 && value[0] == L'1';
}

int sh_wrong_input(const Launcher *l) {
    size_t len;
    uint8_t *data = l->rom[0] ? read_all(l->rom, &len, 4u << 20) : NULL;
    int kind = data ? sh_rom_kind(data, len) : 0;
    free(data);
    if (!kind) return 1;
    if (kind == 2) return 0;   /* already translated: the patch does not matter */
    int ok;
    data = l->ips[0] ? read_all(l->ips, &len, 1u << 20) : NULL;
    ok = data && sh_patch_matches(data, len);
    free(data);
    return ok ? 0 : 2;
}

int sh_mark_ready(const Launcher *l) {
    wchar_t path[MAX_PATH];
    char text[80];
    int n = snprintf(text, sizeof(text), "%s\n", l->key);
    _snwprintf(path, MAX_PATH, L"%ls\\builds\\ready.txt", l->data);
    return store_atomic(path, text, (size_t)n);
}

int sh_build_ready(const Launcher *l) {
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%ls\\build.json", l->build);
    if (!exists(path)) return 0;
    _snwprintf(path, MAX_PATH, L"%ls\\sweet-home.exe", l->build);
    return exists(path);
}

int sh_clear_cache(const Launcher *l) {
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%ls\\builds", l->data);
    delete_tree(path);
    _snwprintf(path, MAX_PATH, L"%ls\\zig-cache", l->data);
    delete_tree(path);
    _snwprintf(path, MAX_PATH, L"%ls\\builds", l->data);
    CreateDirectoryW(path, NULL);
    _snwprintf(path, MAX_PATH, L"%ls\\zig-cache", l->data);
    CreateDirectoryW(path, NULL);
    return 1;
}

/* -------------------------------------------------------------- processes */

static HANDLE spawn(const wchar_t *cmdline, const wchar_t *cwd, const wchar_t *log_path) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE out = CreateFileW(log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, 0, NULL);
    HANDLE in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = si.hStdError = out;
    wchar_t *cmd = _wcsdup(cmdline);
    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, cwd, &si, &pi);
    free(cmd);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (!ok) return NULL;
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static int run(const wchar_t *cmdline, const wchar_t *cwd, const wchar_t *log_path, const Report *r) {
    HANDLE p = spawn(cmdline, cwd, log_path);
    DWORD code = 1;
    if (!p) return -1;
    while (WaitForSingleObject(p, 200) == WAIT_TIMEOUT)
        if (cancelled(r)) { TerminateProcess(p, 1); WaitForSingleObject(p, INFINITE); CloseHandle(p); return -2; }
    GetExitCodeProcess(p, &code);
    CloseHandle(p);
    return (int)code;
}

/* Paths the generator reads through the C runtime's narrow API: prefer the
 * short (8.3) form, which is ASCII even under a non-ASCII profile name. */
static void short_path(const wchar_t *path, wchar_t *out) {
    if (!GetShortPathNameW(path, out, MAX_PATH)) wcscpy(out, path);
}

/* ----------------------------------------------------------------- build */

typedef struct { wchar_t name[64]; } Source;

static int fail(const Launcher *l, const wchar_t *staging_log, wchar_t *message, size_t message_len, const wchar_t *what) {
    wchar_t last[MAX_PATH];
    sh_last_log(l, last, MAX_PATH);
    CopyFileW(staging_log, last, FALSE);
    _snwprintf(message, message_len, L"%ls See the build log: %ls", what, last);
    return SH_BUILD_FAILED;
}

int sh_build(Launcher *l, const Report *r, wchar_t *message, size_t message_len) {
    static ShCartridge cart;
    wchar_t staging[MAX_PATH], gen[MAX_PATH], obj[MAX_PATH], log_path[MAX_PATH], path[MAX_PATH], cmd[32768];
    wchar_t zig[MAX_PATH], lock_path[MAX_PATH], builds[MAX_PATH];
    if (!prepare(l, &cart, message, message_len)) return SH_REFUSED;
    if (!compute_key(l, message, message_len)) return SH_REFUSED;

    /* One build at a time per data folder. */
    _snwprintf(builds, MAX_PATH, L"%ls\\builds", l->data);
    _snwprintf(lock_path, MAX_PATH, L"%ls\\.lock", builds);
    HANDLE lock = CreateFileW(lock_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (lock == INVALID_HANDLE_VALUE) {
        _snwprintf(message, message_len, L"Another launcher is building the game. Wait for it to finish.");
        return SH_BUILD_FAILED;
    }
    remove_leftovers(builds);
    /* Not ready until this build is installed (RecompLauncher's prepare.done). */
    _snwprintf(path, MAX_PATH, L"%ls\\ready.txt", builds);
    DeleteFileW(path);
    WIN32_FIND_DATAW fd;
    HANDLE h;

    _snwprintf(staging, MAX_PATH, L"%ls\\staging-%lu-%lu", builds, GetCurrentProcessId(), GetTickCount());
    _snwprintf(gen, MAX_PATH, L"%ls\\gen", staging);
    _snwprintf(obj, MAX_PATH, L"%ls\\obj", staging);
    _snwprintf(log_path, MAX_PATH, L"%ls\\build.log", staging);
    _snwprintf(zig, MAX_PATH, L"%ls\\toolchain\\zig\\zig.exe", l->install);
    if (GetFileAttributesW(zig) == INVALID_FILE_ATTRIBUTES) {
        CloseHandle(lock);
        _snwprintf(message, message_len, L"The bundled compiler is missing (%ls). Unzip the release again, keeping its files folder beside the launcher.", zig);
        return SH_BUILD_FAILED;
    }
    CreateDirectoryW(staging, NULL);
    CreateDirectoryW(gen, NULL);
    CreateDirectoryW(obj, NULL);
    char key_text[80];
    snprintf(key_text, sizeof(key_text), "%.16s", l->key);
    log_line(log_path, "Sweet Home build %s", key_text);
    log_line(log_path, "%s", cart.log);
    isolate_compiler(log_path);
    int result = SH_BUILD_FAILED;

    /* 1. Generate C from the patched game. The cartridge file exists only
     *    for the generator, which reads a path, and is deleted right after. */
    report(r, 2, L"Translating the game to C");
    wchar_t input[MAX_PATH], input_short[MAX_PATH], toml_short[MAX_PATH], tool_short[MAX_PATH];
    _snwprintf(input, MAX_PATH, L"%ls\\input.nes", gen);
    if (!write_all(input, cart.image, sizeof(cart.image), CREATE_NEW)) { result = fail(l, log_path, message, message_len, L"Could not write the temporary cartridge."); goto done; }
    short_path(input, input_short);
    _snwprintf(path, MAX_PATH, L"%ls\\recompiler\\game.toml", l->install);
    short_path(path, toml_short);
    _snwprintf(path, MAX_PATH, L"%ls\\recompiler\\NESRecomp.exe", l->install);
    short_path(path, tool_short);
    _snwprintf(cmd, 32768, L"\"%ls\" \"%ls\" --game \"%ls\" --cycle-accurate", tool_short, input_short, toml_short);
    int code = run(cmd, gen, log_path, r);
    DeleteFileW(input);
    if (code == -2) { result = SH_CANCELLED; goto done; }
    if (code != 0) { result = fail(l, log_path, message, message_len, L"Translating the game to C failed."); goto done; }

    Source sources[64];
    int count = 0, main_found = 0;
    _snwprintf(path, MAX_PATH, L"%ls\\generated\\*", gen);
    h = FindFirstFileW(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const wchar_t *n = fd.cFileName;
            size_t len = wcslen(n);
            if (!wcscmp(n, L"sweet_home_cyc_views.txt")) continue;
            int ok = !wcscmp(n, L"sweet_home_cyc.c") ||
                     (len == 20 && !wcsncmp(n, L"sweet_home_cyc_b", 16) && iswxdigit(n[16]) && iswxdigit(n[17]) && !wcscmp(n + 18, L".c"));
            if (!ok || count == 64) { FindClose(h); result = fail(l, log_path, message, message_len, L"The generator produced unexpected files."); goto done; }
            main_found |= !wcscmp(n, L"sweet_home_cyc.c");
            wcscpy(sources[count++].name, n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!main_found) { result = fail(l, log_path, message, message_len, L"The generator produced no game code."); goto done; }
    log_line(log_path, "Generated %d C files.", count);

    /* 2. Zig builds its C runtime once per data folder (about a minute). */
    wchar_t marker[MAX_PATH];
    {
        char version[64] = "zig";
        size_t len;
        _snwprintf(path, MAX_PATH, L"%ls\\toolchain\\zig.json", l->install);
        char *json = (char *)read_all(path, &len, 65536);
        char *v = json ? strstr(json, "\"version\"") : NULL;
        if (v && (v = strchr(v + 9, '"'))) { int i = 0; v++; while (*v && *v != '"' && i < 63) version[i++] = *v++; version[i] = 0; }
        free(json);
        _snwprintf(marker, MAX_PATH, L"%ls\\zig-cache\\crt-%hs.ok", l->data, version);
    }
    int base = 10;
    if (!exists(marker)) {
        report(r, 6, L"Preparing the compiler (first time only, about a minute)");
        _snwprintf(path, MAX_PATH, L"%ls\\crt.c", staging);
        write_all(path, "int main(void){return 0;}\n", 26, CREATE_ALWAYS);
        _snwprintf(cmd, 32768, L"\"%ls\" cc -target x86_64-windows-gnu -O2 -o \"%ls\\crt.exe\" \"%ls\"", zig, staging, path);
        code = run(cmd, staging, log_path, r);
        if (code == -2) { result = SH_CANCELLED; goto done; }
        if (code != 0) { result = fail(l, log_path, message, message_len, L"The bundled compiler could not start."); goto done; }
        write_all(marker, "ok\n", 3, CREATE_ALWAYS);
        base = 35;
    }

    /* 3. Compile the generated C in parallel. */
    wchar_t flags[4096] = L"";
    {
        size_t len;
        _snwprintf(path, MAX_PATH, L"%ls\\runtime\\cflags.txt", l->install);
        char *text = (char *)read_all(path, &len, 16384), *copy = text ? malloc(len + 1) : NULL;
        if (!copy) { free(text); result = fail(l, log_path, message, message_len, L"The launcher's compiler settings are missing."); goto done; }
        memcpy(copy, text, len);
        copy[len] = 0;
        for (char *line = strtok(copy, "\r\n"); line; line = strtok(NULL, "\r\n")) {
            wchar_t w[512];
            to_wide(line, w, 512);
            wcsncat(flags, L" ", 4095 - wcslen(flags));
            wcsncat(flags, w, 4095 - wcslen(flags));
        }
        free(copy); free(text);
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int jobs = (int)si.dwNumberOfProcessors, next = 0, finished = 0, running = 0, failed = 0;
    if (jobs < 1) jobs = 1;
    if (jobs > 32) jobs = 32;
    HANDLE procs[32];
    int which[32];
    wchar_t text[160];
    while (finished < count) {
        while (running < jobs && next < count && !failed) {
            wchar_t clog[MAX_PATH];
            _snwprintf(clog, MAX_PATH, L"%ls\\%ls.log", obj, sources[next].name);
            _snwprintf(cmd, 32768, L"\"%ls\" cc%ls -I\"%ls\\runtime\\include\" -c \"%ls\\generated\\%ls\" -o \"%ls\\%ls.o\"",
                       zig, flags, l->install, gen, sources[next].name, obj, sources[next].name);
            HANDLE p = spawn(cmd, staging, clog);
            if (!p) { failed = 1; break; }
            procs[running] = p;
            which[running++] = next++;
        }
        if (!running) break;
        DWORD w = WaitForMultipleObjects((DWORD)running, procs, FALSE, 200);
        if (cancelled(r)) {
            /* Wait for the compilers to exit so their files can be removed. */
            TerminateJobObject(job, 1);
            WaitForMultipleObjects((DWORD)running, procs, TRUE, 10000);
            for (int i = 0; i < running; i++) CloseHandle(procs[i]);
            result = SH_CANCELLED;
            goto done;
        }
        if (w == WAIT_TIMEOUT) continue;
        int i = (int)(w - WAIT_OBJECT_0);
        DWORD exit_code = 1;
        GetExitCodeProcess(procs[i], &exit_code);
        CloseHandle(procs[i]);
        wchar_t clog[MAX_PATH];
        _snwprintf(clog, MAX_PATH, L"%ls\\%ls.log", obj, sources[which[i]].name);
        size_t len;
        char *out = (char *)read_all(clog, &len, 1u << 20);
        if (out && len) { FILE *f = open_log(log_path); if (f) { fwrite(out, 1, len, f); fclose(f); } }
        free(out);
        if (exit_code) failed = 1;
        procs[i] = procs[running - 1];
        which[i] = which[running - 1];
        running--;
        finished++;
        _snwprintf(text, 160, L"Compiling the game (%d of %d)", finished, count);
        report(r, base + (90 - base) * finished / count, text);
        if (failed && !running) break;
    }
    if (failed) { result = fail(l, log_path, message, message_len, L"Compiling the game failed."); goto done; }

    /* 4. Link against the shipped runtime. */
    report(r, 92, L"Linking");
    int n = _snwprintf(cmd, 32768, L"\"%ls\" cc -target x86_64-windows-gnu -O2 -o \"%ls\\sweet-home.exe\" \"%ls\\runtime\\main.o\"",
                       zig, staging, l->install);
    for (int i = 0; i < count; i++) n += _snwprintf(cmd + n, 32768 - (size_t)n, L" \"%ls\\%ls.o\"", obj, sources[i].name);
    _snwprintf(cmd + n, 32768 - (size_t)n, L" \"%ls\\runtime\\sh_runtime.a\" \"%ls\\runtime\\SDL2.lib\" \"%ls\\runtime\\game.rc\" -lshell32",
               l->install, l->install, l->install);
    code = run(cmd, staging, log_path, r);
    if (code == -2) { result = SH_CANCELLED; goto done; }
    if (code != 0) { result = fail(l, log_path, message, message_len, L"Linking the game failed."); goto done; }
    _snwprintf(path, MAX_PATH, L"%ls\\runtime\\SDL2.dll", l->install);
    _snwprintf(cmd, MAX_PATH, L"%ls\\SDL2.dll", staging);
    if (!CopyFileW(path, cmd, FALSE)) { result = fail(l, log_path, message, message_len, L"Could not copy SDL2.dll."); goto done; }

    /* 5. Boot the new build for a second without a window. It verifies the
     *    files again and refuses a patched PRG it was not compiled from. */
    report(r, 96, L"Checking the new build");
    {
        uint8_t zeros[60] = {0};
        wchar_t smoke_in[MAX_PATH], smoke_out[MAX_PATH];
        _snwprintf(smoke_in, MAX_PATH, L"%ls\\smoke.input", staging);
        _snwprintf(smoke_out, MAX_PATH, L"%ls\\smoke.hashes", staging);
        write_all(smoke_in, zeros, sizeof(zeros), CREATE_ALWAYS);
        int n0 = _snwprintf(cmd, 32768, L"\"%ls\\sweet-home.exe\" --rom \"%ls\"", staging, l->rom);
        if (!l->prepatched) n0 += _snwprintf(cmd + n0, 32768 - (size_t)n0, L" --ips \"%ls\"", l->ips);
        _snwprintf(cmd + n0, 32768 - (size_t)n0, L" --headless --input \"%ls\" --hash-out \"%ls\"", smoke_in, smoke_out);
        code = run(cmd, staging, log_path, r);
        size_t len;
        char *hashes = (char *)read_all(smoke_out, &len, 1u << 20);
        int lines = 0;
        for (size_t i = 0; hashes && i < len; i++) lines += hashes[i] == '\n';
        free(hashes);
        DeleteFileW(smoke_in);
        DeleteFileW(smoke_out);
        if (code == -2) { result = SH_CANCELLED; goto done; }
        if (code != 0 || lines != 60) { result = fail(l, log_path, message, message_len, L"The new build did not start correctly."); goto done; }
    }

    /* 6. Install: drop the intermediates, then rename the folder into place.
     *    Until that rename, no previous build is touched. */
    report(r, 98, L"Installing");
    delete_tree(gen);
    delete_tree(obj);
    _snwprintf(path, MAX_PATH, L"%ls\\crt.c", staging); DeleteFileW(path);
    _snwprintf(path, MAX_PATH, L"%ls\\crt.exe", staging); DeleteFileW(path);
    _snwprintf(path, MAX_PATH, L"%ls\\crt.pdb", staging); DeleteFileW(path);
    _snwprintf(path, MAX_PATH, L"%ls\\sweet-home.pdb", staging); DeleteFileW(path);
    {
        char json[512];
        SYSTEMTIME st;
        GetSystemTime(&st);
        int len = snprintf(json, sizeof(json), "{\n  \"key\": \"%s\",\n  \"patchedPrgSha256\": \"%s\",\n  \"nesrecomp\": \"%s\",\n"
                           "  \"built\": \"%04d-%02d-%02dT%02d:%02d:%02dZ\"\n}\n", l->key, l->patched, SH_NESRECOMP_REV,
                           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        _snwprintf(path, MAX_PATH, L"%ls\\build.json", staging);
        if (!write_all(path, json, (size_t)len, CREATE_ALWAYS)) { result = fail(l, log_path, message, message_len, L"Could not record the build."); goto done; }
    }
    wchar_t old[MAX_PATH] = L"";
    if (exists(l->build)) {
        _snwprintf(old, MAX_PATH, L"%ls\\old-%lu", builds, GetTickCount());
        if (!MoveFileExW(l->build, old, 0)) { result = fail(l, log_path, message, message_len, L"The previous build is in use. Close the game and try again."); goto done; }
    }
    if (!MoveFileExW(staging, l->build, 0)) {
        if (old[0]) MoveFileExW(old, l->build, 0);
        result = fail(l, log_path, message, message_len, L"Could not install the build.");
        goto done;
    }
    if (old[0]) delete_tree(old);
    /* Builds for other keys are stale now. */
    _snwprintf(path, MAX_PATH, L"%ls\\*", builds);
    h = FindFirstFileW(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        wchar_t keep[32];
        _snwprintf(keep, 32, L"%.16hs", l->key);
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || !wcscmp(fd.cFileName, keep)) continue;
            if (wcslen(fd.cFileName) == 16) { _snwprintf(path, MAX_PATH, L"%ls\\%ls", builds, fd.cFileName); delete_tree(path); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    sh_mark_ready(l);
    report(r, 100, L"Ready");
    _snwprintf(message, message_len, L"The game is built.");
    result = SH_OK;
done:
    if (result != SH_OK) {
        DeleteFileW(input);   /* in case the generator step was skipped mid-way */
        delete_tree(staging);
        if (result == SH_CANCELLED) _snwprintf(message, message_len, L"The build was cancelled. Nothing was installed.");
    }
    CloseHandle(lock);
    return result;
}

int sh_launch(const Launcher *l, const wchar_t *extra_args, wchar_t *message, size_t message_len) {
    wchar_t exe[MAX_PATH], cmd[4096];
    _snwprintf(exe, MAX_PATH, L"%ls\\sweet-home.exe", l->build);
    int n = _snwprintf(cmd, 4096, L"\"%ls\" --rom \"%ls\"", exe, l->rom);
    if (!l->prepatched) n += _snwprintf(cmd + n, 4096 - (size_t)n, L" --ips \"%ls\"", l->ips);
    if (custom_data) n += _snwprintf(cmd + n, 4096 - (size_t)n, L" --data-dir \"%ls\"", l->data);
    /* The game's "Quit to launcher" starts this program again. Under
     * RecompLauncher it just quits, back to RecompLauncher. */
    wchar_t self[MAX_PATH];
    DWORD self_len = GetModuleFileNameW(NULL, self, MAX_PATH);
    if (self_len && self_len < MAX_PATH && !sh_recomplauncher())
        n += _snwprintf(cmd + n, 4096 - (size_t)n, L" --launcher \"%ls\"", self);
    if (extra_args && *extra_args) _snwprintf(cmd + n, 4096 - (size_t)n, L" %ls", extra_args);
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    /* Not in the job: the game outlives the launcher. */
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, l->build, &si, &pi)) {
        _snwprintf(message, message_len, L"Could not start the game (%lu). Try Rebuild.", GetLastError());
        return SH_LAUNCH_FAILED;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    _snwprintf(message, message_len, L"Starting Sweet Home.");
    return SH_OK;
}

/* A cover the player added (cover.png/.jpg/.jpeg beside the ROM or in the
 * data folder) replaces the launcher's own picture. */
int sh_hero_image(const Launcher *l, wchar_t *out, size_t out_len) {
    static const wchar_t *names[] = {L"cover.png", L"cover.jpg", L"cover.jpeg"};
    wchar_t folder[MAX_PATH], path[MAX_PATH];
    const wchar_t *places[2] = {folder, l->data};
    wcsncpy(folder, l->rom, MAX_PATH - 1);
    folder[MAX_PATH - 1] = 0;
    wchar_t *slash = wcsrchr(folder, L'\\');
    if (slash) *slash = 0; else folder[0] = 0;
    for (int p = 0; p < 2; p++) {
        if (!places[p][0]) continue;
        for (int i = 0; i < 3; i++) {
            _snwprintf(path, MAX_PATH, L"%ls\\%ls", places[p], names[i]);
            if (exists(path)) { _snwprintf(out, out_len, L"%ls", path); return 1; }
        }
    }
    return 0;
}
