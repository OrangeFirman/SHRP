# Native front end and in-game menu (Phase 4)

Results from December 1, 2026, on the owner's Windows 11 machine.

## What exists

`frontend/` is part of the prebuilt runtime (`sh_runtime.a`). It contains no game bytes, and it has no SDL calls, so tests drive it without a window.

| File | Job |
| --- | --- |
| `fe.h` | The interface the host and tests use |
| `bindings.c` | One action model, default keys and buttons, conflict rules, key and button names per label family |
| `settings.c` | `settings.ini` in the data folder: read, validate, write atomically |
| `draw.c` | Drawing with the game's own font, read from the player's ROM, plus our own glyphs and input icons |
| `menu.c` | The in-game menu |
| `frontend.c` | Input routing, frames, battery saves, save slots, notices, contextual prompts, layout and composition |

`core/native/main.c` is now only the SDL host. It forwards events to the front end, runs frames when `fe_running()` allows them, queues audio and draws two textures: the 256×240 game picture and a window-sized overlay canvas. `core/native/machine.c` gained the steady-sprite view, which reuses `core/hooks/sprite_display.inc` unchanged, and a read-only nametable view for prompts.

## Controls

Defaults set by the owner on December 1, 2026, after playing. The keyboard plays with the left hand alone.

| Action | Keyboard | Gamepad (Xbox / PlayStation / Switch labels) |
| --- | --- | --- |
| Confirm | E | A / Cross / B (south) |
| Back | Q, Tab | B / Circle / A (east) |
| Move | WASD, arrows | D-pad, left stick |
| Items | R | X / Square / Y (west) |
| Look | F | Y / Triangle / X (north) |
| Invite | C | RB / R1 / R |
| Next character (tap); character wheel (hold) | X | LB / L1 / L |
| Character 1 to 5 | 1 to 5 | the wheel |
| Fast-forward (hold, or toggle in Settings) | Left Shift | RT / R2 / ZR |
| Quick save, quick load | F2, F3 | in the menu |
| Map (the game pauses) | T | View / Share / Minus |
| In-game menu | Esc | Start / Options / Plus |
| The game's own Start, Select | Space, G | right stick click, left stick click |
| Fullscreen | F11, Alt+Enter | menu: Display, Window |

Every action except Fullscreen can be rebound in the menu (Settings, Controls, Remap controls). Esc always opens the menu, whatever the bindings say. Gamepad labels follow the detected controller (SDL's controller type), and Settings, Controls, Button labels can override them. Buttons are read by position (`SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS=0`), so Confirm is always the south button, as AGENTS.md requires, and a Switch controller shows "B" on it.

**Settings from an earlier build.** `settings.ini` records a bindings version (`bindings=2`). A version 1 file has each binding that still equals the old default (`fe_defaults_v1` in `bindings.c`) moved to the new one. Bindings the player changed are kept, and an upgraded default yields where they took its input.

### Why these buttons

Tested on December 1, 2026 from saved states (scratch probe, `symbols/README.md`):

- **The game's Start** opens its own pause, "Stop!" (game mode 6), in the field, and it starts the game at the title. Nothing else in the tested scenes reads it. So the gamepad's Start opens the modern menu, and View/Share/Minus pauses, which matches the owner's suggestion. Since December 3, 2026 that pause is the explored-rooms map (`map.md`). The game's Start stays reachable on the right stick click (and Space).
- **The title screen** answers only the game's Start. The front end adds the game's Start to Confirm while the title waits (`$50=0`, `$51=1`), so A or E starts the game too.
- **The game's Select** changed nothing in the field or the command window, so it sits on the left stick click (and G).
- **Quick load** moved from F4 to F3. On the owner's machine F4 never reached the game, while F2 and F12 did; something outside the game appears to take it.

### Next character and the wheel

A tap of Next character (LB or X) switches to the next character, as before. Holding it for 300 ms opens the wheel: the five characters around the centre, with the game frozen (no frame runs). Point the stick, use the D-pad or arrows, or press 1 to 5, then release to switch through the game's own Party command (Phase 5 direct entry). Back cancels. The wheel opens only where the field accepts a switch.

### Room changes

When the game changes rooms (game mode 5, about 80 frames for a door), Confirm runs the rest at 16 times speed, silently. The skip sends no input to the game: the same frames run, faster. The layout test checks that a skipped room change ends in exactly the state of an untouched one.

### Menu sounds

Moving, changing a value, confirming, going back, switching tabs, opening and closing the menu and the wheel play short pulse-wave blips. They are our own synthesis, not game audio, at the game's volume. Settings, Audio, Menu sounds turns them off. A volume change plays one at the new level.

## The menu

One panel over the dimmed, frozen game, drawn in the game's own window style: its border tiles ($FB corners, $FC and $FD edges), its font, and its blinking $FE cursor, all read at runtime from the player's patched PRG (offset `$2F900`, tiles `$A0`–`$FF`, 1 bit per pixel; see `symbols/README.md`). Glyphs the font lacks (arrows, a dash, parentheses, slider segments, the PlayStation symbols) and the input icons are our own drawings in `draw.c`.

```
Pause list   Resume | Save state | Load state | Settings | Controls | Quit to launcher
Settings     tabs Display, Audio, Controls, Gameplay, Access   (LB/RB, or Z/C, shown at the ends of the tab row)
             Controls tab -> Remap controls   (the deepest page: two below the pause list)
```

| Tab | Rows |
| --- | --- |
| Display | Window (windowed, fullscreen), Display mode (Original 4:3, Wide), Scaling (fit, integer), Pixel shape (square, 4:3 TV), Sprite flicker (original, reduced), Safe area (16:9, full width), Side fill, Party panels, Tool icons, Map panel (see `wide.md`, `map.md`) |
| Audio | Volume (11 steps), Mute |
| Controls | Button labels (auto, Xbox, PlayStation, Switch), Remap controls, Reset controls |
| Gameplay | Text speed (normal, fast), Pause unfocused, Room hints, Fast-forward (hold, toggle), Forward speed (2×, 3×, 4×, 8×) |
| Access | Button prompts, UI scale (default, large) |

How it follows "Menu design" in AGENTS.md:

- **Rows.** One setting per row, label left, value right. Left and Right change values in place (◀ value ▶, or a ten-segment slider). Confirm only opens a page or runs an action.
- **Focus.** One focused row: a red bar (NES colour $16) and the game's cursor. Focus skips text that is not a row, wraps at both ends, and comes back to the same row when a page is reopened. The pause list starts on Resume each time.
- **Help.** A two-line area at the bottom of the panel describes the focused row. Notices from the menu (saved, swapped, refused) appear there in white.
- **Preview.** Display settings apply behind the menu at once. The game is paused, so a volume change plays a short tone of our own at the new level.
- **Hints.** A bar along the bottom edge shows only what works right now, as glyphs for the last device used and the selected label family.
- **Confirmation.** Overwriting a slot, Reset controls, Reset all and Quit ask first, with focus on Cancel.
- **Save and load.** Quick slot first, then Slot 1 to 8. Each row shows the date. The focused slot shows a thumbnail, plus the active character and the room number, on both pages. The panel keeps room for the preview however few slots are used. Loading closes the menu.
- **Remapping.** Confirm on an action shows "Press a key or button" with a 5-second bar. Esc cancels. A conflict offers to swap, focus on Cancel. Y (or R) restores one action's default. Menu navigation never depends on bindings: arrows, Enter, Esc, Backspace, Z, C and R on the keyboard, and the D-pad, stick, A, B, LB, RB and Y on a gamepad always work. A swap that would leave the menu without a gamepad button is refused.
- **Pixel grid.** The overlay is drawn on its own integer-scaled canvas. Its scale is chosen so that the 8 px text is at least 1/30 of the window height, given the window is 720 px tall or more. Large UI scale targets 180 lines instead of 240. Below 720 px the rule cannot hold with integer scaling, and the menu stays readable but smaller.
- **Transitions.** The backdrop fades in over 120 ms. No transition touches emulation.

The menu never runs a frame. Save states taken from it capture the frozen moment. After the menu closes, buttons still held are ignored until released, so the A that picked Resume never reaches the game.

## Shortcuts and fast-forward (Phase 5)

Next character, Items, Look, Invite and Character 1–5 enter the game's own commands directly at the field poll. No command window opens (`symbols/routines.md`, "Phase 5: direct entry"). They work in the field between steps. Elsewhere they change nothing and show "Shortcuts work in the field, between steps." Invite shows the game's two Team pages.

Fast-forward runs 2, 3, 4 or 8 frames per paced frame while held (or after a press, in toggle mode). It is silent, as in the browser, and never runs while the menu or the map is up. Each frame is an ordinary frame, so game state is the same as at normal speed. When `settings.ini` predates an action, that action keeps its defaults only where they are free. For example, a player who had put Items on Left Shift keeps it, and Fast-forward starts unbound.

## Contextual prompts

Ported from `player/layout/scenes.mjs`. The Confirm glyph appears beside the focused command row (x 239, centred on the row, or left of the window when it would not fit), and on the dialogue box's bottom border when text waits for input. Each prompt requires both the named state and the drawn window tiles. Nothing shows while text prints, in the field, or with prompts off. The glyph is the current Confirm binding for the last device deliberately used, in the selected label family, at 1× or 2× with UI scale. The left stick counts as used only past half deflection, with hysteresis, so drift never switches the device.

## Settings, saves and files

Everything lives in the data folder (`%LOCALAPPDATA%\SweetHomeRecomp` by default):

- `settings.ini` holds `key=value` lines, written atomically on every change. Out-of-range values or conflicting bindings are reset to defaults with a visible notice. A failed write shows "Settings could not be saved."
- `states/quick.state`, `states/slot1.state` to `slot8.state` use the Phase 1 container (version, core id, patched PRG hash, checksum). Damaged or foreign states are refused with the reason, and nothing changes.
- `states/*.meta` sidecars hold the save time, room, character name and a 64×60 thumbnail. They are cosmetic: a state without one still loads.

Slot names are fixed (Quick, Slot 1 to 8): naming needs text entry, which a gamepad-only menu does not have yet.

## Not in this phase

- No mouse, by design.

## Verification

`sweet-home-frontend-test.exe` (`core/native/frontend_test.c`, built by `tools/build_zig.py` and `tools/build_native.py`): 570 checks pass on both the Zig and the MSVC builds (470 at the end of Phase 4; Phase 5 added fast-forward and settings-migration checks; the map added 39 on December 3, 2026).

- **Gamepad only.** View opens the menu on Resume. The test visits every pause row and checks wrapping, then visits every Settings tab and every row, steps each value through all its states, resets each with Y, and switches tabs both ways. It remaps with Cancel and Swap, restores a default, lets a capture time out, and is refused a swap that would strand the menu. It moves Confirm and Back to the triggers and still drives the menu with A and B, then confirms Reset all. It scrolls and wraps the Controls list, saves to an empty slot, cancels and confirms an overwrite, lists and focuses slots on Load, cancels and confirms Quit, and returns to Resume.
- **No effect on the game.** The memory hash is unchanged through the whole gamepad session, the keyboard session, settings changes and saves, and no frame runs while the menu is open. A 300-frame run with the menu, a focus loss, two resizes and the map in between matches an uninterrupted run frame for frame. The button that closed the menu never reaches the game.
- **Fast-forward.** Left Shift or RT gives 4×, release returns to 1×, toggle mode works with one press each way, and the menu stops it.
- **Keyboard.** Esc, arrows, E, Enter, Q, Z, C and R all work. A key capture works, Esc cancels it, and R restores a binding. F11 toggles fullscreen.
- **Prompts.** No prompt shows in the field or while text prints. The prompt sits beside Party and follows to Item. It matches the drawn glyph exactly for keyboard and each label family, doubles with large UI, and disappears with prompts off. After Confirm is rebound to X, the prompt shows X, X runs the command, and A no longer does. The dialogue prompt shows when Look's text waits.
- **Files.** A damaged slot is refused and the game is unchanged. Settings survive a restart. A blocked settings file is reported.
- **Captures.** 284 window captures: every page at 960×720, 1280×720 and 1680×720, at both UI scales, with each label family and with keyboard glyphs, plus prompts and the map (`map.md`). `tests/fixtures/menu-captures.txt` holds their SHA-256 hashes (no pixels). Two runs and both compilers produced identical hashes. `--captures <folder>` writes the PNGs for local review. They contain game pixels, so they are never committed.

Real window (`build\zig\sweet-home.exe`, keys sent with Windows `keybd_event` scan codes, screen captures):

- Esc opens the menu, the arrows move, E opens Settings, C moves to Audio, Left lowers the volume (written to `settings.ini` as 5), Q goes back and Esc closes. The title screen then continues.
- With the menu open, two captures 3 seconds apart differ only in the blinking cursor: the game picture is frozen.

The core suites still pass on the new build: `sweet-home-test` (55 of 55), `tests/native-parity.mjs` (6,830 frames), `tests/native-session.mjs` (3,628 frames), and `tests/shipped-scan.mjs` on the runtime and on the packaged layout (no game bytes).

```powershell
python tools/build_zig.py
build\zig\sweet-home-frontend-test.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS --data-dir build\qa\fe-data --fixture tests\fixtures\menu-captures.txt
```

Use a fresh `--data-dir` each run. Add `--update-fixture` after an intended visual change, and `--captures build\qa\menu` to look at the pictures.

## Not verified

- Physical Xbox, PlayStation and Switch controllers through SDL, and stick drift on real hardware. The gamepad tests drive the same front-end calls the host makes, but not SDL's controller events.
- In the real window: fullscreen switching, focus loss and resizing. The tests cover them through the front end, not by hand.
- Listening: game audio at each volume step, and the preview tone.
- Readability at TV distance on a real television, and per-monitor DPI changes.
- "Quit to launcher" starting the launcher. The test checks only the request.
- Every scene beyond the opening route for prompt placement.
