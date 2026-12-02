# Native build (Phases 0 and 1)

Results from December 1, 2026, on the owner's Windows 11 machine (12 logical CPUs) with Visual Studio 2022 Build Tools. Phase 1 results are in "Phase 1: core parity, saves and tests" at the end.

## What exists

- `core/native/` builds `sweet-home.exe` from the pinned NESRecomp revision (`92b034d4628f10bd157810bd98602e23b289e19e`) and the existing generated C in `core/generated/`.
- `core/native/cartridge.c` ports `player/cartridge.mjs`: it accepts any dump whose PRG matches, normalizes the header in memory, verifies and applies the IPS, and verifies the patched PRG. It writes nothing.
- `core/native/machine.c` is the native counterpart of `core/hooks/browser.c`. It includes `core/hooks/field_input.inc` unchanged apart from an Emscripten include guard.
- `core/hooks/native_bus.c` carries the `$42FE`/`$42FF` copier mirroring hook. See "Mirroring hook" below.
- `core/native/main.c` is the SDL2 host: window, events, audio-paced frames, plus a headless mode for tests. Since Phase 4, input, the in-game menu, settings, saves and prompts live in `frontend/` (see `frontend.md`).
- `tools/build_native.py` configures, builds and times each part.

Run it:

```powershell
python tools/build_native.py
build\native\Release\sweet-home.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS
```

Arrows or WASD move, E confirms, Q or Tab backs out, Space is Start, Right Shift is Select, and F11 toggles fullscreen. A controller's south and east buttons, D-pad, left stick, Start and Back work.

## Build split

| Part | Contents | Built where | Time |
| --- | --- | --- | --- |
| `sh_runtime.lib` | NESRecomp machine, our hooks, cartridge checks | Prebuilt, shipped | 4.8 s |
| SDL2.dll | Vendored by NESRecomp (`runner/external/SDL2`) | Prebuilt, shipped | n/a |
| Code generation | NESRecomp on the patched image | User's machine | 0.6 s |
| `sh_game.lib` | 20.0 MB of generated C | User's machine | 26.6 s |
| `sweet-home.exe` | Host plus link | User's machine | 1.9 s |

Sizes: `sh_game.lib` 9.6 MB, `sh_runtime.lib` 2.9 MB, executable 6.8 MB. A local build takes about 30 s with MSVC at `/O2`. That figure depends on the compiler we bundle, so it must be measured again once one is chosen.

Generation wrote its temporary normalized cartridge under `build/input-*` and removed it. Regenerating produced byte-identical C.

## Verification

- `tests/native-parity.mjs` runs the 6,830-frame scripted opening route on the native executable and on the WebAssembly core with identical input. Every frame matches in memory hash, picture (SHA-256 of RGBA) and audio (sample count and FNV-1a). The 14 golden frames in `tests/fixtures/frames.json` also match. Generated code ran 99.9993% of CPU cycles. The native headless run took about 10 s, including a SHA-256 of every frame.
- The same test confirms the header transformation in the log, that the mirroring hook fired (6,832 register writes), and that a wrong ROM or wrong IPS is refused with the browser's messages.
- `tests/shipped-scan.mjs` indexes every 16-byte window of the source and patched PRG, skipping fills and counting tables. It found no match in `sh_runtime.lib` or SDL2.dll. The generated library, scanned as a control, matched 223,066 windows.
- The windowed build opened a window titled "Sweet Home" and kept running for 6 s, using 0.69 s of CPU. Nobody has watched it or played it yet, and audio has not been listened to.

Unverified: a headerless or trainer-prefixed dump through the C cartridge code (the JS tests cover the same logic), the WebAssembly build after the `field_input.inc` include guard (not rebuilt), physical controllers, and any route beyond the opening.

## Mirroring hook

The browser build replaces `hw_write` with the linker's `--wrap`. MSVC's linker has no equivalent. The native CMake instead compiles upstream `hw_machine.c` with `hw_write` renamed to `sh_hw_write_original`, and `core/hooks/native_bus.c` defines `hw_write`. Generated code and every other unit call the hook. Calls inside `hw_machine.c` reach the original, as with `--wrap`. Upstream source is unchanged, and the approach works with any compiler.

## Bundled compiler: Zig 0.17.1

MSVC and the Windows SDK cannot be redistributed, so players need a different compiler. Zig 0.17.1 is pinned in `toolchain/zig.json`. Its archive matched the SHA-256 in `ziglang.org/download/index.json`. It is extracted to `upstream/zig/`, which is ignored. llvm-mingw was not tried.

`tools/build_zig.py` builds without CMake, Visual Studio, or anything beyond `zig.exe`. It targets `x86_64-windows-gnu` at `-O2`, with the same defines as the MSVC and browser builds. It links against the vendored SDL2 import library. The launcher will run these same steps.

Clean build with a private, empty Zig cache, 12 parallel jobs:

| Step | Time |
| --- | --- |
| Zig's MinGW-w64 C runtime, built into the cache on first use | 64.8 s |
| Runtime, shipped part (`sh_runtime.a`, 1.7 MB) | 4.5 s |
| Generated game C, 18 files (21.5 MB of objects) | 21.2 s |
| Link (`sweet-home.exe`, 6.4 MB) | 0.3 s |

A player's first build would take about 22 s plus the one-time C runtime. The C runtime contains no game code and leaves 72 MB in the cache. A release can ship it prebuilt in the cache, or build it while the player picks their files. Later builds reuse it, with links taking 0.2 s.

Other measurements:

- The Zig archive is 100 MB and extracts to 361 MB. PowerShell's `Expand-Archive` took 298 s, so the launcher needs a faster extractor, for example Windows' built-in `tar.exe`, or a prepackaged install.
- An early run blamed the linker for about 60 s. That was the C runtime being built in an empty cache. Zig's default linker is fine.

Verification of the Zig build:

- `SH_NATIVE=build/zig/sweet-home.exe` with `tests/native-parity.mjs`: all 6,830 frames match the WebAssembly core in memory, picture and audio, and so do the 14 golden frames. Compiled share 99.9993%. 6,832 mirroring writes. Wrong ROM and wrong IPS refused. Headless run 11.0 s.
- `SH_NATIVE_BUILD=build/zig` with `tests/shipped-scan.mjs`: no game bytes in `sh_runtime.a` or SDL2.dll. The generated objects (control) matched 223,066 windows.
- The window opened as "Sweet Home" and ran for 6 s at 0.69 s of CPU. It hasn't been watched or played.

Not yet done: a clean machine with no Visual Studio (this machine has it, though the Zig build does not use it), a prewarmed C runtime cache, and a check of which DLLs the executable imports.

## Phase 1: core parity, saves and tests

### Added

- `core/native/persist.c` keeps everything under one data folder: `%LOCALAPPDATA%\SweetHomeRecomp`, or `--data-dir`. Every write goes through NESRecomp's atomic file writer, so an interrupted write leaves the previous file.
  - **Battery save:** `battery/<first 16 hex digits of the patched PRG hash>.sav`, the game's 8 KiB cartridge RAM. The window host loads it at boot and checks it about twice a second, writing only when the game changed it. It writes once more on exit. A battery file of the wrong size stops the program instead of being overwritten.
  - **Save-state files:** `states/<name>.state`. The header holds a magic value, format version 1, core id `nesrecomp-<revision>/sh-machine-2` (was `-1` before Phase 5's direct shortcuts), the patched PRG hash, the payload length and the payload's SHA-256. Any mismatch is refused with a message naming the cause: not a save state, format version, different core build, different patched game, incomplete, or damaged. Nothing is migrated silently.
- `core/native/machine.c` saves and restores in the browser core's machine format, the NESRecomp state plus the shortcut state and `SHI1`.
- The window host saves the quick slot with F2 and loads it with F4. Since Phase 4 the results show as in-game notices, and the menu's Save state and Load state pages hold eight more slots (`frontend.md`).
- Headless options for tests: `--events` (per-frame shortcut, Confirm-press, fast-text and restore events), `--checkpoint N`, and `--raw-state`.
- `core/native/core_test.c` builds `sweet-home-test.exe` with both toolchains.

### Browser saves

Browser **save states cannot load natively**. NESRecomp's state is a raw dump of its in-memory structures, which are laid out differently in 32-bit WebAssembly and 64-bit native code, so loading one is refused as "save state of another build". Browser **battery saves** are plain 8 KiB cartridge RAM and can be imported. A browser-save import should therefore offer battery saves only.

### Verification

| Test | MSVC build | Zig build |
| --- | --- | --- |
| `sweet-home-test.exe` (below) | 55 of 55 | 55 of 55 |
| State saved by the other compiler's build loads at the identical machine hash | Reads Zig's: pass | Reads MSVC's: pass |
| `tests/native-parity.mjs`, 6,830-frame opening route | All frames match | All frames match |
| `tests/native-session.mjs`, 3,628-frame session | All frames match | All frames match |
| `tests/shipped-scan.mjs` | No game bytes | No game bytes |

`sweet-home-test.exe` covers:

- **Source identity:** headerless and trainer-prefixed dumps are accepted and patch identically. An altered PRG, a truncated IPS and an altered patched PRG are refused. The IPS repeated-byte record works.
- **Opening route:** foyer coordinates after the walk north and west, and command rows 0 and 1. Audio peaks at 9,880 over 6,341,430 samples, the same peak the browser records. Compiled share is 99.9993%.
- **State round trip:** a truncated state is refused and leaves the machine unchanged. Restoring frame 6720 reproduces the memory hash of all 110 later frames.
- **State files:** they round-trip. A changed magic, version, core id or PRG hash is refused, and so is a corrupted payload, a short file, a cut-off payload or an empty slot.
- **Battery:** Save is chosen in the game's menu. The battery is written and read back, and a fresh boot from it loads the foyer save at (72, 104). A 100-byte battery file is refused, and the ROM and IPS are unchanged afterwards.

`tests/native-session.mjs` records the browser core while it:

1. Switches through all five characters.
2. Makes Team invitations up to a three-person group.
3. Uses Items and Look.
4. Speeds up text with the setting and with a Confirm press.
5. Has Asuka clear the foyer glass and walk 14 steps through the main hall with vertical mirroring.

The native build replays the same inputs and shortcut events from its own checkpoint at the foyer, restoring it 5 times mid-run. Memory, picture and audio match on every frame. An earlier failure came from taking the checkpoint before draining that frame's audio, while the browser drains first. Buffered samples are part of the machine state, so the harness now saves after the drain.

Window check: the Zig build ran with a scratch data folder and closed through its window. It wrote `battery/014339aa63430b45.sav` (8,192 bytes). An F2 key sent from PowerShell did not reach the window: no quick-slot file and no message. The keys need a manual check.

### Not verified

- Listening to audio, and play with a physical controller.
- The F2/F4 keys in the window.
- Battery writes over a long session, and behaviour when the disk is full. Write failures show in the title bar, but no test forces one.
- A clean machine without Visual Studio.

### Run the tests

```powershell
python tools/build_native.py
python tools/build_zig.py
build\native\Release\sweet-home-test.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS --data-dir build\qa\data-msvc
build\zig\sweet-home-test.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS --data-dir build\qa\data-zig --foreign-state build\qa\data-msvc\states\test.state
$node = (Get-ChildItem upstream/emsdk/node/*/bin/node.exe | Select-Object -First 1).FullName
& $node --preserve-symlinks --preserve-symlinks-main tests/native-parity.mjs
& $node --preserve-symlinks --preserve-symlinks-main tests/native-session.mjs
& $node --preserve-symlinks --preserve-symlinks-main tests/shipped-scan.mjs
```

Set `SH_NATIVE=build/zig/sweet-home.exe` or `SH_NATIVE_BUILD=build/zig` to point the Node tests at the Zig build.

## Browser player removed (December 1, 2026)

At the owner's request, the browser player and everything that existed only for it were deleted once the native build covered its features:
- `player/`, `Play Sweet Home.cmd`, `tools/build.py`, `tools/serve.py` and `tools/wide-spike.mjs`
- the browser core (`core/CMakeLists.txt`, `core/hooks/browser.c`) and its output in `dist/`
- the Emscripten SDK (`upstream/emsdk`)
- the tests that needed it: `tests/core.mjs`, `native-parity.mjs`, `native-session.mjs`, `route-tools.mjs`, `browser.cjs` and `fixtures/opening.mjs`

Ported:
- `tools/generate.mjs` became `tools/generate.py`, with its byte-identical output checked.
- `tests/shipped-scan.mjs` became `tests/shipped_scan.py`, with the same 223,066 control windows and the same files.
- The 14 golden frames are now checked by `sweet-home-test --golden tests/fixtures/frames.json`; all 14 match.

Until the removal, the native and WebAssembly cores matched on every frame of the opening route (6,830 frames) and of a 3,797-frame session with shortcuts. That comparison can no longer run. The native suites in `verification.md` replace it.
