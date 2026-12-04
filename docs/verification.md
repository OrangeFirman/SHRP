# Verification

Native suites, as of December 5, 2026. Each takes the ROM and IPS from the project folder. Use a fresh `--data-dir` each run. The four game suites pass on both supported versions with the same counts; given the original cartridge (MMC1), they read its own picture references (`frames-original.json`, `menu-captures-original.txt`, `layout-captures-original.txt`; [versions.md](versions.md)). `--miss-log <file>` on any of them writes the ROM addresses the interpreter ran, as seeds. The browser player and its tests (`tests/core.mjs`, `native-parity.mjs`, `native-session.mjs`, the Chromium test) were removed on December 1, 2026; see `native-build.md`, "Browser player removed".

| Suite | What it covers | Last result |
| --- | --- | --- |
| `build\zig\sweet-home-test.exe --rom … --ips … --data-dir … --golden tests/fixtures/frames.json` | Cartridge identity and patching (both versions, English ROMs without an IPS), the 6,830-frame opening route, 14 golden frames, audio, battery saves, save-state files. `--update-golden` records the loaded version's golden file | 75 of 75 |
| `build\zig\sweet-home-actions-test.exe --rom … --ips …` | Shortcuts against the menu route: equivalence in the foyer, main hall and beside Kazuo, including rescuing a stranded teammate; unavailable cases. `--inspect <file.state>` prints the characters as Team sees them, read-only | 401 |
| `build\zig\sweet-home-frontend-test.exe --rom … --ips … --data-dir … --fixture tests/fixtures/menu-captures.txt` | Menu by gamepad and keyboard, remapping, settings files and upgrades, prompts, slots, the wheel, the title-screen Start, sounds, fast-forward, timing, the explored-rooms map (`map.md`) | 572 |
| `build\zig\sweet-home-layout-test.exe --rom … --ips … --data-dir … --fixture tests/fixtures/layout-captures.txt` | Wide layout in eight scenes at 4:3 to 32:9, panels and anchors, side fill, the room-change skip, settings changes during play | 855 |
| `python tests/launcher.py` | Launcher: first build (with another toolchain's CPATH set), cache, an English ROM without an IPS (by file, folder and RecompLauncher), the original cartridge's own build and launch (when a dump is in `roms/`), refusals (wrong or damaged files, an untranslated ROM without the IPS, an unusable data folder, a missing compiler), interrupted build, the RecompLauncher mode, Clear cache, Forget files | 51 of 51 |
| `python tests/release.py` (after `tools/package_native.py --zip`) | The release zip: root layout, nothing game-derived inside, toolchain and licences present; the byte scan of the unpacked zip; the launcher tests run from the unpacked zip | 16 of 16 (104.0 MB, 19,548 files, recomplauncher.json at the root; scan clean; launcher 51 of 51 from the unpacked zip) |
| `python tests/shipped_scan.py` (and `--package dist/native/SweetHomeRecomp`) | No 16-byte run of game PRG in anything shipped | no matches |

CI (`.github/workflows/build.yml`) has no game files: it builds the shipped parts with `tools/build_zig.py --runtime-only`, packages the zip and runs `tests/release.py --quick`, which then checks only the archive.

Add `--update-fixture` to a capture suite after an intended visual change, and `--captures <folder>` to write the pictures for review. The pictures contain game pixels, so they are never committed; only their hashes are.

Trailer: `python tools/trailer/make_trailer.py render`, then `edit`, plays `tools/trailer/shots.txt` through the real front end (`sweet-home-trailer`, a developer tool that is never shipped) and cuts `build/trailer/SHRP-trailer.mp4` with the SHRP art, captions and the prologue music. It needs ffmpeg with libx264. The video contains game footage, so it stays local and is never committed.

Developer aids: with `SH_DEBUG_SHOT` set to a folder, the game saves what the renderer drew on F12. `SH_DEBUG_KEYS` plays a timed key script ([wide.md](wide.md)).

## Manual coverage

- Played by the owner for about five minutes on December 1, 2026, with a gamepad and keyboard. The gamepad worked, and states loaded from the menu. The findings were addressed in the same session (`frontend.md`).
- Not yet: a full playthrough, listening to the audio carefully, PlayStation and Switch controllers, a clean Windows machine, real 21:9 and 32:9 monitors, and a TV.
