/* The launcher's work, shared by its window and its command-line mode.
 *
 * Install folder (what a release ships, see tools/package_native.py):
 *   SweetHomeLauncher.exe, README.txt
 *   files\     everything below (the launcher also accepts them beside itself)
 *   runtime\   sh_runtime.a, main.o, SDL2.lib, SDL2.dll, include\*.h, cflags.txt, game.rc, sweet-home.ico
 *   recompiler\ NESRecomp.exe, game.toml, opening-seeds.txt
 *   toolchain\zig\ the bundled Zig (toolchain\zig.json names its version)
 *
 * Data folder (%LOCALAPPDATA%\SweetHomeRecomp, shared with the game):
 *   launcher.ini        remembered ROM and IPS paths
 *   builds\<key>\       sweet-home.exe, SDL2.dll, build.json, build.log
 *   builds\staging-*\   a build in progress; removed at the next start if abandoned
 *   zig-cache\          Zig's cache, including its C runtime
 *   logs\last-build.log the log of the most recent failed build
 *   battery\, states\   the game's saves; the launcher never deletes them
 *
 * Started by RecompLauncher (RECOMPLAUNCHER=1), the data folder is the one it
 * passes (--data-dir {data}, or RECOMPLAUNCHER_DATA), inside the game's
 * RecompLauncher install. See docs/recomplauncher.md. */
#pragma once
#include <windows.h>
#include <stdint.h>

#define SH_PATCH_URL L"https://www.zophar.net/translations/nes/english/sweet-home.html"

typedef struct {
    wchar_t install[MAX_PATH];
    wchar_t data[MAX_PATH];
    wchar_t rom[MAX_PATH];
    wchar_t ips[MAX_PATH];
    char key[65];          /* cache key (hex) for the current inputs */
    char patched[65];      /* the verified version's patched PRG hash */
    int prepatched;        /* the ROM is already translated: no patch needed */
    wchar_t build[MAX_PATH]; /* builds\<key> */
} Launcher;

typedef struct {
    void (*progress)(void *ctx, int percent, const wchar_t *text);
    void *ctx;
    volatile LONG *cancel;
} Report;

enum { SH_OK = 0, SH_REFUSED = 1, SH_BUILD_FAILED = 3, SH_LAUNCH_FAILED = 4, SH_CANCELLED = 5 };

/* data_override may be NULL. Creates the data folder. */
int sh_launcher_init(Launcher *l, const wchar_t *data_override, wchar_t *error, size_t error_len);
void sh_settings_load(Launcher *l);
int sh_settings_save(const Launcher *l);
void sh_forget_files(Launcher *l);

/* Finds the supported ROM and IPS in a folder. Fills l->rom / l->ips. */
int sh_pick_folder(Launcher *l, const wchar_t *folder, wchar_t *error, size_t error_len);
/* Verifies the remembered files and computes l->key and l->build. */
int sh_verify(Launcher *l, wchar_t *message, size_t message_len);
/* 1 when builds\<key> holds a complete build. */
int sh_build_ready(const Launcher *l);
/* Builds into a staging folder and installs it atomically. On failure the
 * message names the log. */
int sh_build(Launcher *l, const Report *report, wchar_t *message, size_t message_len);
int sh_launch(const Launcher *l, const wchar_t *extra_args, wchar_t *message, size_t message_len);
/* 1 when RecompLauncher started this program (RECOMPLAUNCHER=1). */
int sh_recomplauncher(void);
/* Which remembered file is wrong: 1 the ROM, 2 the patch, 0 neither (or the
 * combination failed). For RecompLauncher's wrong-input lines. */
int sh_wrong_input(const Launcher *l);
/* builds\ready.txt holds the key of the installed build. RecompLauncher's
 * prepare.done names it; it is removed when a build starts. */
int sh_mark_ready(const Launcher *l);
/* Removes builds\ and zig-cache\. Saves are untouched. */
int sh_clear_cache(const Launcher *l);
/* Path of logs\last-build.log. */
void sh_last_log(const Launcher *l, wchar_t *out, size_t out_len);
/* A player-supplied cover for the launcher window (cover.png/.jpg beside the
 * ROM or in the data folder). Returns 0 when there is none. */
int sh_hero_image(const Launcher *l, wchar_t *out, size_t out_len);
