# Sweet Home Recompilation and Soft Remaster: Revised Plan

Implementation brief based on the December 1, 2026 revision. It supersedes the November 30 revision.

## What changed

1. **Native local launcher replaces the browser player.** The user points a Windows launcher at their ROM and the English IPS. The launcher verifies both files, recompiles the patched game on the user's machine, caches the result, and launches it as a native executable.
2. **Distribution default is now build-locally.** The release ships the launcher, the recompiler, a bundled compiler, our hooks, and the runtime. It ships no translated game code. Generated C and the compiled game exist only in the user's local cache. A lawyer must still review this before any public release.
3. **Shortcuts call the game's own routines directly.** The current character switch, Items, Look and Invite hotkeys inject menu input: they fake Confirm presses and row choices so that the native menus open and close. They are replaced by direct calls into the routines those menus reach, made at safe points from hooks, with no menu drawn. Each one must match the menu path's resulting state.
4. **Settings move into an in-game menu.** A runtime-drawn menu over a frozen frame, styled like the game's own windows and fully usable with a gamepad, replaces the HTML settings panel. No setting may require a mouse.
5. **The desktop-wrapper phase is removed.** The launcher is the desktop product.
6. **Phase order changed.** Native build reproduction and parity with the existing core come first. The launcher, the native front end, direct actions and the in-game menu follow, and the wide layout is ported after them.

Everything from the November 30 revision not contradicted here still applies: PRG-hash identity, the symbol-map gate, no mouse in v1 gameplay, the procedural wide fill, the wide UI layout rules, and contextual prompts.

## Project intent

A native Windows build of Sweet Home produced by genuine local recompilation, with modern input, display, save, and accessibility features presented inside the game rather than around it.

The user runs the launcher and selects their Sweet Home ROM and the English translation IPS. The launcher verifies the inputs, applies the patch in memory, runs NESRecomp and a bundled C compiler locally, and launches the resulting game. The launcher never modifies, redistributes, or uploads either file.

Recompilation supports only the game versions whose patched PRG hashes are in the manifest: the original cartridge (MMC1) and its mapper 2 conversion (`docs/versions.md`). After patching they differ only in 63 bytes of bank-switch and reset code, so every hook targets the same fixed addresses in both. The launcher recompiles the user's copy of whichever version it is. It is not a general NES recompiler for arbitrary ROMs, and must not be described as one.

## Current state (December 1, 2026)

The native build is the product. The browser player that preceded it was removed on December 1, 2026, at the owner's request ("we're going full local"); see `docs/native-build.md`, "Browser player removed".

- `launcher/` and `tools/package_native.py`: the launcher and the release layout (Phase 3)
- `core/native/`: the machine glue, the SDL host and the test programs; `core/hooks/`: the game hooks, including the direct shortcut entry (Phase 5)
- `frontend/`: input, the in-game menu, settings, save slots, prompts, the wide layout, panels, the character wheel and menu sounds (Phases 4–6)
- `tools/build_zig.py` (the build players run), `tools/build_native.py` (MSVC, development), `tools/generate.py`, and developer tools (`disasm.py`, `build_trace.py`, `trace_inputs.py`)
- `symbols/`: the RAM and routine maps; `docs/`: results per phase; `docs/verification.md`: the test suites

Until the removal, the native core matched the WebAssembly core frame for frame on the opening route (6,830 frames) and on a 3,797-frame session. The 14 golden frames from that core are now checked natively (`sweet-home-test --golden`).

## Technical and legal boundary

- The game is recompiled on the user's machine from the user's files. Do not ship generated C, compiled game objects, the game executable, or a cache directory in any release.
- Prebuild everything we wrote, or that is not derived from the game, and ship it: the launcher, the runtime, the front end, and the hooks as objects or a static library. Locally, compile only the generated C and link it. This keeps the local build short.
- Hooks are our code. They reference game addresses and call generated functions by name, but they contain no game bytes. Seed files (`symbols/opening-seeds.txt`) contain addresses only. Keep it that way. Never embed bytes copied from the PRG or CHR in shipped code or data.
- The bundled compiler, NESRecomp, SDL, and any other shipped third-party component must have its license recorded in `docs/third-party.md`.
- NESRecomp is licensed under PolyForm Noncommercial 1.0.0, with additional permissions in its `PERMISSIONS.md`. A release must be free to download and play, with no paid access, paid early access, or sales. It must carry NESRecomp's license, notices, and permissions statement. See `docs/third-party.md`.
- This is not legal advice. Get it before any public release, even under the build-locally model.
- The English patch is someone else's work. Record its author, version, and redistribution terms in `docs/`. Do not ship it without permission.

## Known-good baseline

The browser build used NESRecomp revision `92b034d4628f10bd157810bd98602e23b289e19e`, MSVC 19.44 for the generator, and Emscripten `4.0.23`. Keep that NESRecomp revision for the native port and reverify before changing it.

NESRecomp already provides a native runner (`runner/src/main_runner.c`, `launcher.c`, SDL output, an optional Dear ImGui launcher via recomp-ui) and function-entry hooks (`runner/src/mod_function_hooks.c`). Start from these instead of writing parallel implementations.

The opening-sequence freeze was fixed by declaring 8 KB battery-backed PRG RAM in the in-memory iNES header (byte 8 set to 1). The fixed bank also writes `$42FE`/`$42FF` to change mirroring at runtime. The browser core wraps `hw_write` with the linker for this. The native build renames upstream's `hw_write` at compile time instead (`core/hooks/native_bus.c`). Both fixes are retested in the native build.

The bundled compiler is Zig 0.17.1 (`toolchain/zig.json`), built with `tools/build_zig.py`. The MSVC build (`tools/build_native.py`) is for development only.

## Source identity and patching

The current workspace files identify the local inputs only. They are not the canonical identity.

- `Sweet Home (J) [p1][hM02].nes`, SHA-256 `947883862122F0C307E10565103E3380BDC8C0ADB7E69BCAC51B7A138CA83A3D`
- `SH100.IPS`, SHA-256 `2E005414ACBD462DAF7B1D40F945E63B4BE9DC35797E9F823E2D8A2EBB20C63F`
- `roms/Sweet Home (Japan).nes`, the original cartridge (MMC1), SHA-256 `4AB0F043D4D0BDAD1FD99BFD346C74FD086161909BEAE78DB85635124D152E48`

Treat them as immutable source inputs. Do not overwrite, patch, rename, or upload them.

Canonical identity is the PRG bytes with the header stripped. The manifest (`roms/manifest.json`) records:

- For each supported version (`versions`): the PRG hash of the source and of the patched result, which is the input to recompilation
- IPS file hash
- The header the file claims (mapper, PRG RAM, mirroring) and the header used in memory, with the reason for every difference
- The mapper as confirmed from the code's actual bank-switch writes, not from the header

Launch sequence:

1. Read the selected files and normalize the header in memory. Log the transformation.
2. Hash the source PRG. Accept any dump whose PRG matches a version's source or patched hash in the manifest. A ROM that matches a patched hash already carries the translation and needs no IPS.
3. For an untranslated ROM, verify the IPS hash, then apply it in memory.
4. Hash the patched PRG and compare it to that version's patched hash.
5. On any mismatch, refuse to continue with an actionable message. Never recompile or run a variant whose patched hash differs, even if it appears to work.
6. Build or reuse the cached game (see the launcher section). The game executable embeds the patched PRG hash at build time and checks it again at boot.

The NESRecomp generator reads a file path. Write the normalized, patched cartridge to a temporary file inside the cache directory, never beside the user's files, and delete it when generation ends, including on failure.

## Repository layout

- `upstream/nesrecomp/`: pinned NESRecomp revision and required submodules
- `toolchain/`: pinned manifest for the bundled compiler (version, download hash, license). The binaries are fetched by `tools/`, not committed.
- `roms/manifest.json`: supported hashes and patch metadata
- `roms/patches/`: patch metadata only (author, version, terms, hash). The IPS itself stays untracked and local.
- `launcher/`: native launcher (file selection, verification, build orchestration, cache, progress, errors). `dist/native/SweetHomeRecomp` is the packaged layout (`tools/package_native.py`).
- `core/`: platform glue between the generated code and the runtime. `core/native/` is the native build. `core/generated/` is local build output and is never committed.
- `core/hooks/`: game-specific hooks, including direct action calls. Never edit generated code.
- `frontend/`: native presentation (input, rendering, audio, in-game menu, settings, save states, prompts)
- `frontend/layout/`: data-driven wide layout rules (scene table with anchors, margins, scale)
- `symbols/`: RAM map, routine map, scene table, and annotated addresses
- `tools/`: reproducible build, packaging, and test scripts
- `tests/fixtures/`: non-copyrighted test data and scripted inputs
- `dist/`: ignored build output
- `art/`: owner-supplied artwork sources (cover, banner); the inventory is `docs/art.md`
- `.github/workflows/`: CI that builds the shipped parts and the release zip with no game files
- `docs/`: manifest notes, controls, compatibility, wide spike results, routine notes, remaster decisions, third-party licenses

Do not commit ROMs, patched ROMs, generated sources, compiled game binaries, or extracted game assets.

## Product requirements

### Launcher

- On first run, the user selects their game folder, or the ROM and IPS individually, through a native Windows dialog. Remember the paths.
- Verify the inputs as described above before doing any work.
- Build once and cache. The cache key is the patched PRG hash, the NESRecomp revision, the hooks and runtime build identifier, and the toolchain version. Rebuild only when the key changes. Do not recompile on every launch.
- Store the cache, saves, and settings under `%LOCALAPPDATA%\SweetHomeRecomp\`, never in the user's game folder or the install folder. The one exception is a start by RecompLauncher, which uses its `{data}` folder (see Decisions).
- Install a finished build into the cache atomically. An interrupted or failed build must leave the previous good build, or no build, and never a partial one.
- Show build progress with the current step. Save the full build log. On failure, show an actionable message with the log path.
- On later launches, reverify the files, check the cache key, and start the game directly.
- Offer **Rebuild**, **Clear cache**, and **Forget files**. Forgetting files or clearing the cache never deletes saves.
- Put a **Get the English patch** link beside the IPS picker and in the missing or unsupported patch message.
- No developer tools are required on the user's machine. Git, Python, Visual Studio, CMake, and Emscripten are build-machine requirements only.
- The launcher may use the mouse. Everything after the game window opens must work with a gamepad or keyboard alone.

### Input and controls

Implement one action model, then map each device to it.

- Confirm: keyboard `E`, gamepad south button
- Back or cancel: keyboard `Q` and `Tab`, gamepad east button
- Start: keyboard `Space`, gamepad start button
- Map, which pauses the game: keyboard `T`, gamepad View/Share/Minus (`docs/map.md`)
- Open the in-game menu: keyboard `Escape`, gamepad Start/Options/Plus (owner layout, December 1, 2026; `docs/frontend.md`)
- Movement: arrow keys, WASD, D-pad, left stick
- Remapping for every exposed action, with conflict detection and reset to defaults, done inside the in-game menu
- Xbox, PlayStation, and Switch labels by detected controller family, with a manual override

Keep the original game's timing and action semantics. Mouse support is out of scope for v1 gameplay and the in-game menu.

### Direct actions

Shortcuts (character switch, Items, Look, Invite, and later menu shortcuts) produce their effect by calling the game's own routine for it, not by driving the game's menus.

- For each action, document in `symbols/` the routine that performs the effect, its inputs (registers and RAM), its preconditions, its side effects, and what the menu path does before and after it (window restore, redraw, music, camera).
- Call the routine through a hook at a documented safe point in the game loop, such as the field input poll between steps. Never call it from an arbitrary frame or mid-routine.
- If the action is unavailable (no eligible character, no adjacent target, text active, battle), do nothing to game state and show a short notice.
- **Equivalence test:** from the same save state, the direct action and the menu path must reach the same game state once the field settles: CPU RAM and cartridge RAM, and the visible playfield excluding the menu window. Document and justify any intentional difference.
- Keep the current read-substitution implementation until its direct replacement passes the equivalence test, then delete it.
- Do not rewrite game logic in C when calling the original routine is enough. If no single routine exists, record what was found and make it an explicit design decision before writing replacement logic.

### In-game menu

- The runtime draws it over a frozen frame. Emulation does not advance while it is open, and opening or closing it never changes game state, timing, or save-state contents.
- Match the game's presentation: its window borders, palette, and pixel grid. Read the font tiles at runtime from the user's patched ROM. Never ship extracted game art.
- Contents: Resume, Save state, Load state (named slots), Reset (back to the title, battery kept), Settings (display mode, scaling, VSync, UI scale, safe area, prompts, sprite flicker, tool icons, party panels, text speed, fast-forward, volume and mute, controller labels, remapping, font), Controls legend, and Quit to launcher.
- Fully navigable by D-pad, stick, and keyboard. Back closes a submenu. Show the current binding's glyph for each action.
- Remapping inside the menu must keep a way back. Back and Confirm in the menu stay usable even if rebound badly, and a reset-to-defaults entry is always reachable.
- Persist settings to a file in the local data directory. Report write failures visibly.
- Do not add entries to the game's own command menu. That would change game data and logic.

#### Menu design

The browser's settings dialog (four boxed sections in a grid, mouse-driven) is the model to replace, not to port. The in-game menu follows the conventions of a modern console pause menu:

- **Structure.** The pause screen is one vertical list: Resume, Save, Load, Settings, Controls, Quit. Settings is split into tabs (Display, Audio, Controls, Gameplay, Accessibility) across the top, switched with the shoulder buttons. On keyboard the tab keys are a documented pair that does not conflict with menu navigation. Depth is at most two levels below the pause list.
- **Rows.** One setting per full-width row: label on the left, value on the right. Left and Right change a value in place (toggle, a choice shown as ◀ value ▶, or a segmented slider). Confirm only opens a submenu or runs an action. Simple values never open a separate picker.
- **Focus.** Exactly one focused row, shown with a high-contrast bar and the game's cursor. Focus never lands on decoration, wraps at list ends, and returns to the last position when a page is reopened.
- **Help and preview.** A single line at the bottom describes the focused row. Display and audio changes preview live behind the menu.
- **Button hints.** A bar along the bottom edge shows only the actions available right now, as glyphs for the last-used device and selected label family, for example A Select, B Back, LB/RB Tab, Y Reset. It updates when the player switches device.
- **Confirmation.** Destructive actions (overwrite a slot, reset bindings, quit) show a two-choice confirmation with focus on Cancel.
- **Save and load.** Slots show a thumbnail, name, date, and the room and active character once those are in the symbol map. The quick slot is always first.
- **Remapping.** Selecting an action shows "Press a button" with a visible timeout. A conflict offers to swap the two bindings. Back and Confirm for the menu itself stay fixed.
- **Look.** One panel over the dimmed, frozen game, not boxes nested in boxes. Use the game's font (read from the user's ROM) or, with the Font setting, our readable font in its place, the game's palette for accents, and integer-scaled crisp pixels. Text is readable at TV distance: no line shorter than one-thirtieth of the window height. Transitions last at most 150 ms and never affect emulation.
- **Tests.** A scripted gamepad-only run reaches every row, changes every value, and returns to Resume. Captures of each page at 4:3, 16:9 and 21:9, with both UI scales and each controller label family, are visual regression references.

### Contextual button prompts

Show a prompt where the player is already looking. When dialogue waits for input, put the advance glyph at the end of the dialogue box. In a command menu, place the confirm glyph beside the focused command. While text is printing, during a cutscene with no input, or in a scene whose actions have yet to be mapped, leave the picture clear. Keep the full controls legend in the in-game menu.

Drive each prompt from the named state that enables the action. Remove it as soon as the action becomes unavailable. Resolve the glyph from the current binding, the last deliberately used input device, and the selected controller label family. Ignore stick drift. Match the menu's pixel grid and palette. Reserve space for the glyph so it clears text, portraits, and the selection cursor. A prompt follows its dialogue box or menu row when UI scale or the wide layout changes. Give players a prompts-off setting for the original 4:3 presentation.

### Display modes

- Original 4:3, pixel-preserving
- 16:9
- 21:9 and wider
- Integer scaling where the window permits
- Fullscreen and windowed

The original 4:3 mode is the reference for gameplay correctness and stays pixel-identical to it.

### Wide rendering contract

1. The spike is done for the opening route (`docs/wide-spike.md`). Extend it as new scenes are covered.
2. The original playfield stays unmodified in the center and remains the reference.
3. Side regions are black, except where a scene is widened (owner decisions: black on December 1, 2026, after trying an edge-sampled blur; the dither option removed on December 5, 2026, in favour of true widescreen). No stretching or cropping of the picture. The battle is widened: its corridor's walls move outward and the pillars' faces continue to the window's edges (`docs/wide.md`, "The battle corridor"). In the field, Wide rooms draw the rest of the room from the player's ROM and the camera follows the leader (`docs/wide.md`, "Wide rooms").
4. Authored side content is limited to a small set of scenes chosen after the spike. It must not alter game state, collision, route, or scripted events.
5. Camera, collision, and sprite rules are written before any art is made.

### Wide UI layout

**Requirement:** in 16:9 and wider modes, UI elements scale and are placed for the wide frame. They do not stay locked to a centered 4:3 box.

**Constraint:** the NES draws UI through the same background and sprite layers as the world, so layout happens in the native renderer. The spike classifies every element into one of three types:

- **Dedicated-region UI** (status strips and bars in screen area the world does not use): can be relocated and rescaled. The vacated area is covered by the wide fill layer.
- **Overlay UI** (dialogue boxes and popups that overwrite world tiles): the world beneath is lost, so these cannot simply be moved. They stay attached to the playfield and scale with it, unless re-rendered natively (see remaster phase).
- **Full-frame screens** (title, full-screen menus, and battle screens if they are drawn that way): treated as one composition, scaled and centered with the fill, or re-laid out where a native overlay exists.

Rules:

- Anchors come from the scene table in `frontend/layout/`, keyed by scene or state from the symbol map. Each entry gives an anchor point (corner, edge, center), margin, and scale.
- UI scale is its own setting: match world scale (default) or a larger multiple. Integer scaling is preserved where the window allows.
- The default safe area is 16:9. On ultra-wide, UI anchors clamp to a centered 16:9 region so the HUD is not stranded far from the action. A setting widens this to the full frame.
- Any scene or element not yet classified falls back to the original centered 4:3 composition. Never ship a half-moved state.
- Layout is presentation only. It never changes game state, timing, or save-state contents.

### Quality of life

- Multiple named save states and battery-backed game save persistence
- Volume control with mute, persisted across restarts
- Pause and resume without changing emulation timing
- Fast-forward and text speed options
- Clear feedback for file validation, patch application, build progress and failure, save-state version changes, and unsupported inputs
- Character switch and menu shortcuts as direct actions. Each ships only after the routine and state it needs are in the symbol map and it passes its equivalence test.

Save states carry a format version, a core compatibility identifier, and the patched PRG hash. Reject or migrate incompatible states deliberately. Never load a state silently across cores or source revisions. Store states and battery saves as files in the local data directory, written atomically. Handle full or unwritable storage with a visible message. A one-time import of browser-era saves can cover battery saves only. Browser save states fail NESRecomp's layout check on native builds (`docs/native-build.md`).

### English translation

- Link to [Sweet Home on Zophar's Domain](https://www.zophar.net/translations/nes/english/sweet-home.html) from the launcher's IPS picker, the missing or unsupported patch message, and the README. Tell the player to choose **Patch 1.00** by Gaijin Productions, extract `SH100.IPS`, and place it beside their original `.nes` file. The launcher applies it automatically.
- Verify the source and the patch, apply the IPS in memory, then verify the patched PRG hash.
- Fail with an actionable message when the source or patch is unsupported.
- Test title text, menus, dialogue, item names, and ending text against a translation checklist.
- Never write or bundle a patched ROM outside the temporary generation file described above.

## Phases

### Phase 0: Native build reproduction

- Pick and pin the bundled compiler (for example portable clang or `zig cc`). Record version, size, and license.
- Build the generator and the native runner from the pinned NESRecomp revision. Link the existing generated C and hooks into a native executable.
- Carry over the 8 KB PRG RAM header fix and the `$42FE`/`$42FF` mirroring hook. Retest both.
- Measure generation time, local compile time, and cache size on a typical machine. Record them in `docs/`.
- Split the build into the prebuilt part (shipped) and the local part (generated C only). Confirm the shipped part contains no game bytes.

### Phase 1: Native core parity

- Boot the patched game natively. Verify audio, input, battery RAM, deterministic frame stepping, and save/load.
- Port the headless tests. Run the scripted opening route on native and WebAssembly builds and require identical frame pictures, memory hashes, and PCM blocks at the existing checkpoints.
- Status (December 1, 2026): done except the manual checks: listening to audio, physical controllers, and the F2/F4 keys in the window. See `docs/native-build.md`.

### Phase 2: Routine map

- Extend the symbol map with the routines behind Party switch, Items, Look, and Team, including entry points, inputs, side effects, and safe call points.
- Gate: no direct action, hotkey, layout rule, or side-region content is built on an unnamed address or an undocumented routine.
- Status (December 1, 2026): the four field commands are mapped in `symbols/routines.md`, and a direct dispatcher entry was probed for each. Two owner decisions are open: whether Team turns the leader toward the target, and whether Team's two pages are skipped. Developer tools: `tools/disasm.py` and `tools/build_trace.py`.

### Phase 3: Launcher

- File selection, verification, cache key, local build with the bundled compiler, atomic install, progress, logs, errors, Rebuild, Clear cache, Forget files.
- Test on a clean Windows machine with no developer tools installed.
- Status (December 1, 2026): `launcher/` and `tools/package_native.py` produce the release layout. `tests/launcher.py` passes 26 of 26 checks. The first build takes 75 s and later launches 0.05 s. The clean-machine test is still open. See `docs/launcher.md`.

### Phase 4: Native front end and in-game menu

- Port input, gamepad, remapping, controller labels, pause, audio, and save states from `player/`.
- Build the in-game menu and move every setting into it.
- Port contextual prompts.
- Gate: after the game window opens, every feature is reachable with a gamepad alone.
- Status (December 1, 2026): `frontend/` holds the action model, `settings.ini`, the in-game menu (pause list, save and load slots, five settings tabs, remapping, controls list, quit), contextual prompts and notices. It draws with the game's font read from the player's ROM. `core/native/main.c` is only the SDL host now. `sweet-home-frontend-test` passes 470 checks on Zig and MSVC builds (488 after Phase 5). They include a gamepad-only run through every row and value, unchanged memory hashes and frame timing around the menu, and 274 capture hashes in `tests/fixtures/menu-captures.txt`. Not yet checked by hand: a real window with physical controllers, listening, and a TV. Slot names are fixed (no text entry). Wide modes, party panels and tool icons wait for Phase 6. See `docs/frontend.md`.

### Phase 5: Direct actions

- Replace the read-substitution shortcuts with direct routine calls, one action at a time, each with its equivalence test.
- Fast-forward and text speed.
- Then remove `field_input.inc`'s menu-driving code paths.
- Status (December 1, 2026): done. Party, Item, Look and Team enter the game's own commands at the field poll `$D069`, with no command window. The read substitutions are removed, and Team shows the game's two pages. `sweet-home-actions-test` passes 400 checks (311 at the end of Phase 5; the rest cover rescuing a stranded teammate, fixed December 2, 2026). Each shortcut matches its menu route in the foyer and the scrolled main hall (Team beside Kazuo), and is refused unchanged with a notice where unavailable. The only intentional difference is the object snapshot Party copies at the switch (`symbols/routines.md`). Fast-forward (hold or toggle, 2–8×, silent) and the text speed setting are in the menu. Save-state core id is now `sh-machine-2`, so Phase 4 states are refused. The browser core was rebuilt with the same hooks, and the session replay matches on all 3,797 frames.

### Phase 6: Wide display and UI layout

- Port the procedural fill, party panels, and layout layer: anchors, UI scale setting, 16:9 safe area, fallback to 4:3 for unclassified scenes.
- Visual regression captures per classified scene at 4:3, 16:9, 21:9, and 32:9.
- Remove the browser player once Phases 1 through 6 pass.
- Status (December 1, 2026): done. The browser player was removed at the owner's request.
  - Display mode Original 4:3 (default, pixel-identical) or Wide, which follows the window's shape, with a 16:9 or full-width safe area.
  - Black sides (the edge-sampled blur was dropped after the owner tried it; a dither option was removed December 5, 2026). In battles the corridor widens across the frame, and where it fits the owner's battle screen replaces the game's windows (December 5, 2026).
  - Life, Tool and Controls (shortcut hints) panels in the game's window style, at the UI scale.
  - The scene table in `frontend/layout/`: field, field windows and battle classified; everything else falls back to the centred composition, with the playfield the same size.
  - Tool icons beside names in the game's windows.
  - `sweet-home-layout-test` passes 769 checks across 8 scenes at 4:3, 16:9, 21:9 and 32:9, with 104 capture hashes in `tests/fixtures/layout-captures.txt`. A real window was checked with renderer captures.
  - See `docs/wide.md`.

### Phase 7: Remaster content

- Authored side content for the selected set-piece scenes only.
- Optional per-screen native UI overlays for text-driven menus (inventory, status), drawn by the front end from game state while the original menu logic keeps running underneath. Stretch goal, opt-in, and only where the text can be read reliably from state.
- An art inventory with owner, source, license, and test location for every new asset.

### Phase 8: Release hardening

- Confirm the build-locally distribution model with legal advice.
- Clean-machine setup path and a README that explains the bring-your-own-files flow and the local recompilation step.
- Test missing files, wrong hashes, corrupt patches, missing or damaged toolchain, interrupted builds, full disk, unsupported controllers, resize events, and interrupted saves.
- Release archive layout (owner requirement, December 1, 2026): unzipping shows the launcher at once. The archive root holds `SweetHomeLauncher.exe`, a short README, `recomplauncher.json` (RecompLauncher requires it beside the program; December 4, 2026) and one folder with everything else; the player never digs through folders.
- A design pass on the launcher window (owner request, December 1, 2026).
- Status (December 2, 2026): in progress.
  - Release layout and zip as required: `tools/package_native.py --zip` writes `SweetHomeRecomp-<VERSION>-win64.zip` with the launcher, README and `files\` at its root. `tools/build_zig.py --runtime-only` and `tools/fetch_zig.py` build it without a ROM; CI does that on every push.
  - Launcher redesign: a dark window with the owner's SHRP cover art (`docs/art.md`), owner-drawn controls and a dark title bar. A player's `cover.png`/`.jpg` replaces the picture. Our own pixel-art icon is in the launcher and in every game the launcher builds.
  - Tests: `tests/launcher.py` 51 of 51, including a damaged patch, compiler variables from another toolchain, English ROMs without an IPS, the original cartridge, an unusable data folder, a missing compiler and the RecompLauncher mode; `tests/release.py` checks the zip and runs the launcher tests from the unpacked copy.
  - The repository is public at `github.com/OrangeFirman/SHRP`, with NESRecomp as a submodule at the pinned revision.
  - Our own code is MIT (`LICENSE`).
  - Version 0.1.0 released December 3, 2026, after about an hour of owner playtesting, without legal review (owner decision). Version 0.2.0, the same day, adds the explored-rooms map after the owner tried it. Version 0.3.0, December 4, 2026, adds RecompLauncher support after the owner tested it through RecompLauncher. Version 0.3.1, December 5, 2026, after a player's report: the original cartridge (MMC1) and already-translated ROMs are accepted, and the build ignores other toolchains' compiler variables. Version 0.4.0, December 6, 2026, after the owner's playtests: the party of five, Wide rooms, the battle screen, the inventory, Lighting, CRT, the connected map, the title menu, presets, fonts, smooth motion, music under effects and cheats. Version 0.4.1, December 7, 2026: JMN and TheSiege's translation 2.0 (a player's request) and the fresco item prompt with a group of four or five. A tag `vX.Y.Z` that matches `VERSION` makes CI build the zip and publish it as a GitHub release, with `docs/release-notes/X.Y.Z.md` as its notes.
  - Owner decisions (December 3, 2026): no legal review, because the release ships no game files and no copyrighted art; the cover art is AI-generated, with no author to credit (`docs/art.md`).
  - December 5, 2026, after a player's report: the build drops compiler environment variables such as `CPATH` (a foreign `winsock.h` broke a player's build), and the original cartridge (MMC1) and already-translated ROMs are accepted (`docs/versions.md`).
  - Open: a clean machine, full disk, unsupported controllers, interrupted saves.

## Acceptance criteria

A task is complete only when its criteria are tested.

### Core

- The supported ROM recompiles and boots from a clean cache, and the opening cutscene completes without freezing.
- The game reaches the first controllable scene.
- Audio produces output and volume changes are audible.
- Battery RAM persists across restarts.
- Save states round-trip deterministically.
- Scripted movement and menu navigation pass automated checks.
- Native and WebAssembly builds match at every checkpoint of the opening route until the browser build is removed. (Met until the removal on December 1, 2026; the golden frames are checked natively since.)

### Identity and patching

- Any dump with a matching PRG is accepted, regardless of header or filename.
- A wrong source, wrong IPS, or mismatched patched PRG hash is refused with an actionable message, before any build work starts.
- The source files are unchanged after a run. The temporary generation file is gone after both successful and failed builds. The header transformation is visible in logs and tests.

### Launcher

- On a clean Windows machine with no developer tools, a user can install, select their files, build, and play by following the README.
- A second launch with unchanged inputs and cache key starts the game without recompiling.
- Changing any part of the cache key triggers a rebuild. An interrupted build leaves the previous good build usable.
- Build failures show an actionable message and the log path.
- Rebuild, Clear cache, and Forget files work and never delete saves.

### Direct actions

- Each shortcut passes its equivalence test against the menu path from at least the foyer, a scrolled room, and a state where the action is unavailable.
- No native menu opens or flashes when a direct action runs.
- An unavailable action leaves game state unchanged and shows a notice.

### In-game menu and controls

- Every setting, save, load, and remap can be done with a gamepad alone. A test drives the full menu with gamepad input only.
- Opening and closing the menu leaves memory hashes and frame timing unchanged.
- Keyboard mappings work exactly as documented. A standard gamepad shows the correct label family.
- Capture dialogue while printing and while waiting for input, then open a command menu and move the selection. Check that the prompt appears only for an available action and follows the selected row. Rebind Confirm and switch between keyboard and Xbox, PlayStation, and Switch labels. The visible glyph must match the button that works.
- A bad remap cannot lock the player out of the menu, and reset to defaults is always reachable.
- Settings, remapping, volume, and save states survive restart. Incompatible save states are rejected.
- Resize, fullscreen, and focus loss do not corrupt emulation state.

### Display and UI layout

- 4:3 remains pixel-identical to the reference.
- 16:9 and ultra-wide render without stretching or cropping. The sides are black, or the widened scene where one is widened (owner decisions).
- Every classified UI element appears at its scene-table anchor at 16:9, 21:9, and 32:9, at the chosen UI scale.
- On ultra-wide, anchored UI stays inside the 16:9 safe area by default and uses the full frame when the setting is on.
- Unclassified scenes render in the original centered 4:3 composition with no partial moves.
- Toggling any layout setting mid-game does not change game state, timing, or save-state contents.

### Remaster

- Added content is deterministic across restarts and save-state loads.
- No new content changes the original route, collision, or story logic without an explicit design decision.
- Every asset has an owner, source, license, and test location.

### Release

- No release archive contains the ROM, the IPS, a patched ROM, generated C, compiled game code, or extracted game assets. A packaging test checks for these.
- The README and known limitations explain that the game is recompiled locally from the user's files, that only the supported version is accepted, and what the bundled toolchain is.
- Shipped components are reproducible from the pinned source and toolchain.

## Testing approach

- Unit tests: IPS application, PRG hashing, header normalization, cache key computation, settings serialization, input mapping, save-state versioning, layout rule parsing.
- Core tests: boot, battery RAM, audio, deterministic stepping, scripted input, golden frames.
- Launcher tests: first run, cached launch, cache invalidation, interrupted build, missing toolchain, wrong inputs, cleanup of the temporary generation file.
- Direct action tests: equivalence against the menu path from saved states.
- Front-end tests: gamepad-only navigation of the in-game menu, controls, labels, persistence, window sizes and modes.
- Visual regression: every classified scene at 4:3, 16:9, 21:9, and 32:9, with UI at default and larger scale.
- Manual checks: listening for audio, physical controllers, playing the opening, menus, and a representative route.

A passing automated boot test does not establish a complete playthrough. Record manual play coverage separately.

## Engineering rules for agents

- Read this file before changing the build, launcher, front end, or remaster layer.
- Inspect the current tree, existing scripts, and the upstream NESRecomp runner before adding a parallel implementation.
- Keep source inputs immutable. Never edit generated code. Put changes in `core/hooks/`, `frontend/`, `launcher/`, or `symbols/`.
- Prefer calling the game's own routines over driving its menus with injected input, and prefer either over rewriting game logic.
- Prefer small, reversible changes with a focused verification command.
- Do not hide unsupported behavior behind a successful-looking UI.
- Document decisions that affect compatibility, timing, save states, or visual composition.
- Update tests and docs when a requirement changes.
- Report what was verified, what was manually inspected, and what remains unverified.

## Decisions

Defaults, unless the owner changes them:

- Runtime: native Windows executable, recompiled locally from the user's files and cached
- Launcher: native, with a bundled compiler (Zig 0.17.1) and no developer tools required on the user's machine
- Launcher and game: two executables. The prebuilt launcher builds the game executable into the cache and starts it. The game must be built locally, so it cannot be the shipped program.
- Distribution: build-locally. The release ships no game-derived code. Version 0.1.0 was published without legal review (owner decision, December 3, 2026); getting one is still advised.
- Shortcuts: direct calls into the game's routines, verified against the menu path
- Team shortcut: turns the leader toward an adjacent eligible character before inviting (owner decision, December 1, 2026). The game only checks the tile the leader faces. Turning writes the facing (`$055F`/`$0595`) that a direction press would, then the game's own Team step runs. The game's two Team pages are shown, as in the original (owner decision, December 1, 2026). Done in Phase 5.
- Settings: runtime-drawn in-game menu, fully usable with a gamepad
- Controls (owner layout, December 1, 2026): gamepad Start opens the menu, View/Share/Minus pauses (the explored-rooms map since December 3, 2026), Y Look, X Items, RB Invite, LB next character (hold for the wheel), RT fast-forward; the game's Start and Select on the stick clicks, and Confirm also starts the game at the title. The keyboard plays with the left hand (Select G, quick load F3). Notes in `docs/frontend.md`, "Controls".
- Confirm during a room change (game mode 5) runs it fast with no input (owner request); the result is identical. The same goes for a battle's opening, up to the battle's picture (December 6, 2026); until then the field's layout and effects stay (`docs/wide.md`, "The opening").
- Translation: user-supplied IPS applied in memory, or a ROM that already carries Patch 1.00. JMN and TheSiege's translation 2.0 is supported too (December 7, 2026, after a player's request): the IPS decides the version, so each dump has a Gaijin and a TheSiege version, four in all (`roms/manifest.json`, `docs/versions.md`). Battery saves are shared; save states and test references stay per version. Its own page warns of a crash when the statues are examined before Mamiya.
- Supported versions (owner decision, December 5, 2026): the original cartridge (MMC1) and the mapper 2 conversion (`[hM02]`), each recompiled from the player's own bytes, untranslated or already translated. They share battery saves (`saveId`); save states stay per version. Tests keep one set of picture references per version (`sh_version_file`), because MMC1 bank switching shifts timing by a few frames. `docs/versions.md`.
- Explored-rooms map (owner decisions, December 3, 2026): View/T opens it over the frozen game in place of plain pause; only visited rooms; teammates and locked doors shown; an optional Wide panel, off by default. Since December 5, 2026 the map is connected: rooms arranged so linked doors face each other with drawn corridors, room shapes read from the player's ROM, doors as coloured bars (owner choice of the ROM corridor shapes over solid blocks); no room colouring for items left. The first map's floor plan followed StarFighters76's GameFAQs maps; nothing is taken from them now. The visited record follows the game's own save and travels in save-state slots. `docs/map.md`, `symbols/rooms.md`.
- Wide rendering: black sides, plus a scene-table UI layout with a 16:9 safe area. Battle widescreen (owner request and mockup, December 5, 2026): in Wide the corridor's walls move 40 columns outward, widening the dark space around the enemy, the far beam stretches, the pillars' faces continue to the window's edges and the backdrop colour fills the rest, so hit flashes cover the frame. Life and Tool sit beside the battle windows; no shortcut hints in battle. It departs from "the playfield stays unmodified" at the owner's request; Original 4:3 is unchanged. `frontend/wide.c`, `docs/wide.md`.
- Battle screen (owner redesign, December 5, 2026; `docs/mockups/battle-redesign/`): in Wide where both panels and a centre window fit (640 UI pixels across the safe area), the picture moves up, the walls fade to black at the edges, and one centre window under the corridor replaces the game's windows. It shows a battle log taken from the game's text printer, the game's Tool and Call lists, the Pray meter, or a pixel copy of any other window; the enemy's name on a tag; and a five-button command bar with solid monochrome icons (owner request). Left/Right reach the game as its own Up/Down, so its cursor is never written and stops at the ends as the game's does. Tool folds everyone but the active character to one row when four items each do not fit. Palette from the game's (`$02` band). Presentation only; elsewhere the corridor layout stays. `frontend/battle.c`, `docs/wide.md`, "The battle screen".
- Smooth motion (owner request, December 5, 2026): Settings, Display, VSync, on by default. With it the window presents in step with the display: lockstep (one frame every 1, 2 or 4 refreshes) on 60/59.94/120/240 Hz-class displays, confirmed by timing the presents, otherwise frames by elapsed time with a present after each new frame (even on variable refresh). Audio is resampled to the game's pace. Pacing decides only when a frame is shown, never game state or timing. Off restores pacing by the audio queue. `frontend/pacing.c`, `docs/frontend.md`, "Smooth motion".
- Font (owner request, December 5, 2026): a more readable font. Settings, Access, Font: Clear (default, bold), Thin, or Original (the patch's own). Our fonts are our own drawings (`frontend/font.c`). They replace the patch's letter tiles in the presented picture (only where CHR RAM and the picture show the patch's glyph) and in the front end's own text. Presentation only; Original gives the reference picture back exactly. `docs/frontend.md`, "Font".
- Display settings (owner request, December 6, 2026, "settings bloat"): Preset (Modern, the default on a first start: Widescreen, panels, map panel, tool icons, hints, prompts, Lighting, Clear font, the Modern Item menu; Classic: the original 4:3 picture and font with none of them) and Aspect ratio (4:3, Widescreen, Ultrawide) replace Display mode and Safe area. Scaling (always whole steps), Pixel shape, Sprite flicker and Wide rooms (always on in Widescreen) are retired with fixed values. In 4:3 the panels sit beside the picture where they fit. `docs/frontend.md`, "Settings".
- Music under effects (owner request, December 6, 2026: "Fix the sound"): Settings, Audio, on by default. Each frame the game's sound driver runs again on a copy of the RAM with its effect flags cleared, in a small 6502 interpreter reading the player's ROM; its writes drive a second APU of our own, and the channels an effect holds are mixed back from it under the effect. Presentation only: the copy is discarded. `frontend/music.c`, `docs/frontend.md`, "Music under effects".
- Inventory (owner mockup, December 6, 2026; `docs/mockups/inventory-redesign/`): in Widescreen, Settings, Display, Item menu (Modern, the default and part of the Modern preset; Classic keeps the game's windows) replaces the Item command's windows with one panel: a column per group member (tool icon, name, HP, four cells, empty slots drawn), a detail pane, in-use and new-item pips, and button hints. The game's windows keep running underneath; the focus is the game's own cursor, Confirm opens its Use/Move window (drawn as a popover), Move previews the swap by the game's own rule, and its messages show in the pane. A Down on a column's last row is held back. Use's later windows stay the game's. Presentation only. `frontend/inventory.c`, `docs/frontend.md`, "The inventory".
- Save states: versioned, as files in the local data directory, multiple named slots
- Title menu (owner request, December 6, 2026): at the waiting title, Continue, New game, Load state, Options and Quit in the game's window style under the logo, with the title running behind it. Continue and New game press the game's own Start: Continue continues the game's save (or, with none, loads the newest save state); New game over a save asks first, then clears the save flag `$617B` so the game's own test starts a new game. The pause menu gained Reset, since the game's Save ends with "Hold RESET". Settings, Gameplay, Title menu turns it off. `docs/frontend.md`, "The title menu".
- Browser player: removed December 1, 2026 (owner decision)
- First target: Windows 11 x64
- RecompLauncher support (owner decision, December 4, 2026): `recomplauncher.json` at the repository root, copied to the top of every release zip. Its setup step and Play both run `SweetHomeLauncher.exe --cli` with the player's ROM and IPS. The IPS is optional there (December 5, 2026), passed as `--ips=<file>` so that skipping it drops the whole argument. Only when RecompLauncher starts it (`RECOMPLAUNCHER=1`) does the launcher keep the cache, saves and settings in RecompLauncher's `{data}` folder (`recompdata` inside its install of the game), print RecompLauncher's progress and `wrong-input` lines, and start the game without Quit to launcher. Everything else is unchanged. `docs/recomplauncher.md`.
- Wide rooms (owner request, December 5, 2026: "Room plus a camera change"): Always on in Widescreen (its setting was retired December 6, 2026). In the field the rest of the room is drawn from the player's ROM (room data, live CHR RAM and palette) beside the game's unmodified picture, and the horizontal camera keeps the leader in the middle of the frame, past the room's walls if need be (black there), while the game's 256 pixels stay whole in the frame (after playtesting, December 5, 2026). The room's objects outside the game's 256 pixels are drawn as its sprite routine would ($C99E/$CA68, bank $0A), so items no longer pop in; characters there are not. In game mode 4 the game's windows (found by nametable tiles that differ from the room's) move together to the middle of the frame, clear of the panels. Each frame is checked against the game's picture and falls back to black sides. While the camera scrolls vertically, the game's late top or bottom rows keep the drawing (December 6, 2026, owner report of flicker). Presentation only. `frontend/room.c`, `docs/wide.md`, "Wide rooms".
- Party of five (owner request, December 5, 2026: all five walk and fight together; built December 6, 2026, after the owner's push: "the vanilla game's logic already allows more than 3 people in a single fight"): Team joins groups up to five. The group record keeps its layout: the leader keeps count 2, and places 3 and 4 are followers with `$6174` = 3 or 4, so the game's own code still sees a group of three. 28 hook sites in `core/hooks/party.inc` (listed in `symbols/hook-sites.txt`, keyed into `core/game.toml` by `tools/hook_sites.py`) add places 3 and 4 wherever the game handles a whole group: joining, following, doors, draw order, battles, Party, split, removal, Call, items. Each does nothing for groups of three or fewer. Switching to the last member reverses the line in place; any other member trades tiles and places with the leader. The Item command shows five windows: places 3 and 4 on a second row, drawn by the game's own window call, with the cursor list served through the read policy. `symbols/routines.md`, "Groups, and a party of five".
- CRT (owner decisions, December 5, 2026): Settings, Display, CRT, Off or On. It replaced the Filter setting (Sharp, Crisp, Soft, Smooth, CRT) after the owner tried it. Our own software CRT in `frontend/filter.c` (linear light, Gaussian beam, halation, aperture grille, gentle curvature, vignette; ideas from crt-royale, none of its GPL code), on the game picture and, with the panels on, the panels and the battle screen too (December 6, 2026, owner report: the filter's source is then the whole window at the playfield's pixel grid; menus stay crisp on top), rows on up to eight threads kept running, with each output pixel's source worked out once per window size (December 6, 2026, after the owner found the game slower with CRT on: about half the time per frame). Presentation only. `docs/frontend.md`, "CRT".
- Lighting (owner request, December 5, 2026): Settings, Display, Lighting, off by default, field only. In dark rooms the lit Wax Candle ($627D = $26) shows the room drawn from the player's ROM under a smooth warm circle around the holder instead of the game's square patches; without the candle the game's darkness stays. Elsewhere, after per-room looks (December 5) and a first cold grade that the owner found "just has blue filter on it" (December 6, 2026, with a reference picture; "a cold palette LUT throughout the whole game with the exceptions of save rooms", flashlight-like light, warm light only for the candle): the house is dark (8% of the game's brightness) and the party carries one soft pool of cool light (a Gaussian of 60 pixels per character, 68% at its heart), colours at about half saturation, the teal tint on neutral colours and the shadows only, so wood and carpets stay brown; characters keep their light; cool bloom and a deep vignette. The ten fresco rooms keep a warm, bright look. Soft shadows under actors and windows. While the game's windows are open, or one of its scripted messages (mode 9), a room keeps its field verdict, so the grade stays with the inventory open and through dialogue. Sprites keep their pixels under the candle; windows keep their colours. Occlusion (December 6, 2026): the walkable floor around the party (type-0 metatiles, and the non-wall types a character stands on, connected to a character) darkens toward walls, furniture and pits, deepest under north walls. No other light sources: the ROM does not mark them. Presentation only. `frontend/light.c`, `docs/frontend.md`, "Lighting".
- Cheats (owner decisions, December 5, 2026): a Cheats tab, shown only after Settings, Gameplay, Cheats is set to Shown (hiding it turns them off): Infinite HP, No random battles, One-hit wins, Full Pray, Teleport (to the real rooms with a door to land at, through the game's own door transition, arriving at the room's first open door; it replaced Walk through walls, which set off the game's rescue of a stranded character), Give item (weapons to the weapon slot), No random battles (also the one-time ambushes, such as the courtyard's mirrors), Unlock all doors (December 6, 2026: the locked doors' switch flags, as a key sets them). Save states made with a cheat in use carry a mark in the slot list. They change game state on purpose, through RAM writes between frames and the read policy (`core/hooks/cheats.inc`). `docs/frontend.md`, "Cheats".
- License for our own code: MIT (owner decision, December 2, 2026). It excludes NESRecomp, other third-party components, the SHRP artwork, the game and the patch (`LICENSE`, scope note). Releases stay free and non-commercial because NESRecomp's license requires it.

Open decisions that need explicit notes first:

- Whether to ship Zig's prebuilt C runtime cache (about 65 s saved on first build, 72 MB) or build it during setup
- Whether to import browser-era battery saves. Browser save states cannot load natively, because upstream states are raw wasm32 structure layouts.
- Permission and terms for the English patch
- Which scenes get authored side content first, and whether side regions hold pickups or only atmosphere
- Whether to build native UI overlays for text-driven menus
- Visual style and production source for new art
- Whether to support platforms beyond Windows
