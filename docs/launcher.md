# Native launcher (Phases 3 and 8)

Results from December 1, 2026, on the owner's Windows 11 machine (12 logical CPUs).

## What a player gets

`dist/native/SweetHomeRecomp/`, assembled by `tools/package_native.py` after `tools/build_zig.py` (`--runtime-only` is enough, and needs no ROM). `package_native.py --zip` also writes `dist/native/SweetHomeRecomp-<VERSION>-win64.zip` with the same layout at the archive root, so unzipping shows the launcher at once (owner requirement):

| Path | Contents |
| --- | --- |
| `SweetHomeLauncher.exe` | The launcher (Win32 window, plus `--cli` for tests) |
| `README.txt` | The bring-your-own-files flow in a few lines |
| `recomplauncher.json` | RecompLauncher's setup file, copied from the repository root (`docs/recomplauncher.md`) |
| `files\runtime\` | `sh_runtime.a`, `main.o`, `SDL2.lib`, `SDL2.dll`, the six NESRecomp headers generated code includes (found by asking the compiler about `#include "cyc_recomp.h"`, so no generated C is needed), `cflags.txt`, `game.rc` and `sweet-home.ico` (the game's icon) |
| `files\recompiler\` | `NESRecomp.exe` (Zig-built, static), `game.toml`, `opening-seeds.txt` |
| `files\toolchain\` | `zig.json` and `zig\` (a junction to `upstream/zig` for local testing; `--copy-toolchain` and `--zip` copy it) |
| `files\licenses\` | NESRecomp license and permissions, SDL2, Zig, MinGW-w64, emu2413 |
| `files\VERSION` | The release version (`VERSION` in the repository) |

The launcher uses `files\` when it finds `files\runtime` beside itself, and its own folder otherwise. A missing `zig.exe` is refused before any work with "The bundled compiler is missing (…). Unzip the release again, keeping its files folder beside the launcher."

None of it contains game code: `tests/shipped_scan.py --package` finds no 16-byte run of game PRG in any file outside the toolchain, and `tests/release.py` repeats that on the unpacked zip.

The Zig-built generator produces C byte-identical to the MSVC-built one, so players need no Visual C++ runtime.

## What the launcher does

1. **Choose files.** Choose the game folder (it finds the supported ROM and patch by hash, not by name), or each file with Browse. A ROM already in English needs no patch: the patch field then reads "Not needed: your ROM is already in English". "Get the English patch" opens Zophar's Domain. The paths are remembered in `launcher.ini`.
2. **Verify.** It hashes the ROM's PRG under any header and identifies the version: the original cartridge or the mapper 2 conversion, untranslated or already translated ([versions.md](versions.md)). For an untranslated ROM it hashes the IPS, applies the patch in memory and checks the patched PRG. A wrong file, or an untranslated ROM without the IPS, is refused before any build work starts.
3. **Cache key.** SHA-256 over the patched PRG hash (so each version has its own build, and an English ROM shares the build of the ROM it was made from), the NESRecomp revision, and every file in `runtime\`, `recompiler\` and `toolchain\zig.json`. The build goes in `builds\<first 16 hex>`. A matching complete build starts immediately.
4. **Build** in `builds\staging-<pid>-<tick>`:
   1. Write the patched cartridge to `gen\input.nes` (create-new). Run the generator on it with short 8.3 paths, which are ASCII even under a non-ASCII profile. Delete the cartridge immediately, whether the generator succeeded or not.
   2. Accept only the expected generated file names.
   3. Drop the environment variables that clang or Zig would read (`CPATH`, `C_INCLUDE_PATH`, `LIBRARY_PATH`, `INCLUDE`, `ZIG_LIB_DIR` and others), and log each one dropped, so another toolchain on the player's PC cannot mix its headers in. A player's 0.3.0 build failed in `winsock.h` (`unknown type name 'SOCKET'`); `CPATH` pointing at foreign `psdk_inc` headers reproduces those exact errors (December 5, 2026).
   4. On the first build in a data folder, have Zig build its C runtime. A marker records it per Zig version.
   5. Compile the generated C with one process per CPU, up to 32.
   6. Link against the shipped runtime and `game.rc`, which embeds the icon.
   7. Run the new executable headless for 60 frames. The game verifies the files again and refuses a patched PRG it wasn't compiled from.
   8. Write `build.json`, then rename the staging folder to `builds\<key>`. Remove the previous build for this key and any stale keys only after that.
5. **Launch** `sweet-home.exe --rom --ips --launcher <this launcher>` (no `--ips` for a ROM already in English) and close. The game uses the same data folder for its saves, and its menu's "Quit to launcher" starts the launcher again.

Every child process runs in a Windows job object that ends with the launcher, so a closed or killed launcher leaves no compiler running. A lock file allows one build per data folder. Staging folders and `old-*` folders from an interrupted run are removed whenever the launcher starts, including a temporary cartridge if the launcher died while the generator ran.

Under RecompLauncher (`RECOMPLAUNCHER=1`) the data folder is RecompLauncher's `{data}`, from `--data-dir` or `RECOMPLAUNCHER_DATA`; progress, refusals and an existing build are printed in its format, the game starts without `--launcher`, and `builds\ready.txt` names the installed build. See `docs/recomplauncher.md`.

**Rebuild** forces a build. **Clear cache** removes `builds\` and `zig-cache\`. **Forget files** removes `launcher.ini`. None of them touch `battery\` or `states\`.

## Timings

| Case | Time |
| --- | --- |
| First build in a new data folder, including Zig's C runtime | 75 s |
| Rebuild with the compiler already prepared | 19 s |
| Launch with a matching build | 0.05 s |

Zig's cache in the data folder is about 94 MB after the first build.

## Verification

`python tests/launcher.py`: 55 of 55 checks (December 7, 2026: first build 127 s, cached launch 61 ms, the original cartridge's build 25 s, TheSiege's translation 24 s, rebuild 23 s; the four new checks build TheSiege's translation from an IPS, reuse that build for a ROM that already carries it, and return to Patch 1.00). It runs against the package in a fresh data folder named `launcher-tëst データ` and covers:

- A first build from the project folder, including Zig's C runtime, with `CPATH`, `C_INCLUDE_PATH` and `LIBRARY_PATH` pointing at headers that would break it; the build log names each variable it ignored.
- A cached launch under 5 s, using the remembered files.
- Refusals before any work: wrong ROM, wrong IPS (with the patch hint), and a folder without the files. The build is left alone.
- An English ROM, made in `build/qa` from the project's files: accepted with no IPS by file, by folder and under RecompLauncher, and it reuses the installed build. An untranslated ROM with no IPS is refused. Options also work as `--rom=…` and `--ips=…`.
- With a dump of the original cartridge in `roms/` (never committed): it gets its own build, which starts; going back to the first version rebuilds its key.
- A change to `recompiler/game.toml` changes the key, rebuilds without preparing the compiler again, and removes the stale build. Restoring the file rebuilds the original key.
- Killing the launcher mid-compile:
  - no `zig.exe` remains
  - the installed build survives
  - the staging folder and a planted `input.nes` are removed at the next start
- A damaged patch is refused; a data folder that cannot be created is refused; a missing `files\toolchain\zig` is refused with the reinstall message, and the installed build is kept.
- Launch starts `sweet-home.exe`.
- As RecompLauncher runs it (`RECOMPLAUNCHER=1`, `RECOMPLAUNCHER_DATA`, no `--data-dir`): `progress 1 Already built` and `builds\ready.txt` for a current build, `wrong-input game` and `wrong-input patch` for wrong files, `progress` lines during a rebuild, and a game started with that data folder and without `--launcher` (`docs/recomplauncher.md`).
- Clear cache and Forget files empty `builds\`, `zig-cache\` and `launcher.ini`, and keep `battery\` and `states\`.
- The ROM and IPS are unchanged.

The launcher-built `sweet-home.exe` passed `tests/native-parity.mjs`, with all 6,830 frames matching, and `tests/native-session.mjs`, with all 3,628 frames matching.

Window, automated through window messages with on-screen captures in `build/qa/`:

- **First run:** no files, Play and Rebuild disabled, an instruction.
- **Ready:** files verified, "Ready to play."
- **Play without a build:** the progress bar and step text update ("Compiling the game (11 of 18)"). Play becomes Cancel, and the other buttons are disabled. The game started and the launcher closed.
- **Cancel mid-build:** "The build was cancelled. Nothing was installed." No compiler remains, and the builds folder is empty.

### Window design (Phase 8)

A dark window, 880 × 480 at 100 % scaling: the owner's SHRP cover art on the left (`docs/art.md`), cropped from the top so the title stays in view and faded into the panel, and on the right the title, both files with a tick once verified, the status line, a progress bar while building, a red Play button and quiet Rebuild, Clear cache, Forget files and Open log actions. The title bar is dark (`DWMWA_USE_IMMERSIVE_DARK_MODE`, and the caption colour on Windows 11). A player's `cover.png` or `cover.jpg` beside the ROM or in the data folder replaces the picture.

Everything is painted by the launcher. The buttons are owner-drawn `BUTTON` controls, so Tab, Space and Enter work as in a dialog: Enter presses the focused button, or Play. Focus shows as an amber outline when the keyboard is used. The picture is a JPEG resource decoded with WIC. Icons, the cover and the manifest (visual styles, system-DPI scaling) are compiled from `launcher/launcher.rc` by Zig.

## Not verified

- A clean Windows machine without Visual Studio, and SmartScreen or antivirus reactions to an unsigned launcher that starts a compiler.
- A ROM or patch path with non-ASCII characters. Only the data folder was tested that way.
- Per-monitor DPI changes. The manifest declares system DPI awareness.
- Screen readers and keyboard-only use of the window. Tab order and the default button are set, but neither has been tested.
- Extraction time and antivirus behaviour on a player's machine, and whether to ship Zig's prebuilt C runtime. The archive itself is checked by `tests/release.py`.
