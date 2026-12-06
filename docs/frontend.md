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
| `font.c` | Our readable fonts (Clear, Thin) for the game's text and these menus ("Font" below) |
| `pacing.c` | Frame pacing and audio rate for a window presented with VSync ("Smooth motion" below) |
| `menu.c` | The in-game menu |
| `frontend.c` | Input routing, frames, battery saves, save slots, notices, contextual prompts, layout and composition |

`core/native/main.c` is now only the SDL host. It forwards events to the front end, runs frames when `fe_running()` allows them (paced as in "Smooth motion" below), queues audio and draws two textures: the 256×240 game picture and a window-sized overlay canvas. `core/native/machine.c` gained the steady-sprite view, which reuses `core/hooks/sprite_display.inc` unchanged, and a read-only nametable view for prompts.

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

### The battle's command bar

In Wide, where the battle screen fits (`wide.md`, "The battle screen"), the game's command window becomes one row of five buttons. While it is open, Left and Right reach the game as its own Up and Down, so they step its cursor through Attack, Tool, Call, Pray and Run, and stop at both ends as the game's cursor does. A direction already held when the bar appears waits for its release. Elsewhere, and in Original 4:3, the directions are the game's.

### The inventory

In Widescreen, Settings, Display, **Item menu** (Modern by default, part of the Modern preset; Classic keeps the game's windows) replaces the Item command's windows with one panel, from the owner's mockup (December 6, 2026: "this is basically one of the last vanilla UI elements that remain"; `docs/mockups/inventory-redesign/SPEC.md`). `frontend/inventory.c`. In 4:3 the game's windows stay.

- **The panel** sits in the middle of the frame at the world's scale (one more with Large UI, smaller only where it would not fit; also without the party panels), 352 to 448 UI pixels wide and 216 high, over the field dimmed to 35% and half desaturated; the Life, Tool, Controls and map panels step back while it is up. One column per group member in the game's window order (the leader, then places 1 to 4): the tool icon, the name (blue for the active character), an HP bar, then four cells: the signature tool, the two carried items and the weapon slot. Empty slots are drawn as such, with a faint weapon icon in the weapon row.
- **Pips.** An orange pip marks the item behind an active effect (`$627D`; today the lit Wax Candle). A blue pip marks an item that was not in that slot when the Item command last closed; it goes when the cell is focused. That memory is the front end's only, never saved.
- **The detail pane** names the focused item with its icon, the owner and the slot ("Asuka - carried"), "In use" where it applies, and a line about it. Item names are the game's tiles; the categories (weapon, medicine, object, paper, light, and the tools' own icons), their icons and the lines are our own. Every item has a line (`item_lines` in `inventory.c`, drafted December 6, 2026 for the owner to review, at most two lines of 40 characters). The game's names are short ("+Kit", "F-Lite", "FireX", or a word and a symbol tile: a key, a knife, an ax, a sword, a spear, a candle, a ring), so the line mostly says what the thing is. What an item does is said only where the game's code shows it (the lit candle; the Runes stay with whoever holds them) or for the tools' well-known uses (the camera and the frescoes, the vacuum, the key, the kit, the lighter). Weapons can also be carried in the carried slots.
- **The focus is the game's own cursor** (`$89`, four rows per window, `0A:$BAF7`; live while `$88` holds the last item window: 5 for one character, 7 for two, 8 for three or more), so Up and Down move within a column and Left and Right one column. The game carries a Down on a column's last row to the next column's top; the front end holds that Down back, so a column ends where it ends.
- **Use and Move.** Confirm opens the game's own Use/Move window, drawn as a popover beside the cell with the game's cursor. The game uses a signature tool whichever row is picked and moves into an empty slot whichever row is picked, so the row that does nothing is grey. The game has no Drop: Move with an item on the floor in front exchanges with it.
- **Move** asks for a target with the same cursor. Valid targets have a blue outline and the rest dim to 35%, by the game's own rule: never a tool's row, not two empty slots, weapon slots only with weapon slots, and the Runes (`$3B`, `$3C`) only within one character. The chosen cell shows the incoming item, with a swap glyph when something comes back, and the source shows, ghosted, what would. The pane says why a target is refused.
- **The game's windows are hidden** under the panel where Wide rooms draws the room: they are found before the room's edge check, which leaves them out, and while the Item command is open up to 95% of the picture may be windows (the five windows of a group of five cover most of it). Where the room cannot be drawn (the check fails for other reasons), they stay, dimmed, behind the panel.
- **Messages** the game prints during the command ("Gave Silver.", "Can't exchange.") are taken from its text printer as it composes them and shown in the pane under the speaker's name. What Use leads on to (a target to pick, other windows) is the game's own and shows as it is.
- **Buttons** along the bottom show what works now, as glyphs for the last-used device: Select and Close, Select and Back, Place and Cancel, Next.
- Presentation only: the same keys with the panel on and off end in the same machine state (`sweet-home-layout-test`). Not done from the mockup: fades (the panel appears at once), a Drop confirmation (there is no Drop), and returning to the last slot on reopening (the game puts its cursor on the first; writing it would change the game's state).

### Cheats

Settings, Gameplay, **Cheats** (Hidden by default) adds a sixth tab, **Cheats** (owner decision, December 5, 2026). Hiding the tab again turns every cheat off and keeps their settings for next time.

| Row | What it does |
| --- | --- |
| Infinite HP | Living characters' HP stays at its maximum. A fallen character stays fallen. |
| No random battles | No random encounters, and none of the one-time ambushes either: the places that start a battle once (`0B:$B845`) and the objects that turn into an enemy when approached, such as the courtyard's mirrors (`0E:$9543`). An ambush already fought stays fought. Battles a room starts from its own event list still happen. |
| One-hit wins | Any hit defeats the enemy (its HP is held at 0). |
| Full Pray | Pray points never drop below the highest value seen since the cheat was turned on. |
| Teleport | Left and Right pick a room, shown with its map area (for example "1st Floor 00"); only the 78 real rooms are offered, not the door table's placeholders. Rooms with no door to land at (`$36`) are skipped. Confirm closes the menu, and once the field is idle the party goes there through the game's own door transition, arriving at the room's first open door (a locked one when it has none). |
| Unlock all doors | Sets the switch flag of every locked door whose open form is a door, as the game does when a key opens one; the two in `$3D` that open into a wall stay. A locked door already on screen looks locked until the room is entered again. |
| Give item | Left and Right pick an item by its name in the ROM's dictionary; Confirm puts it in the active character's first empty carry slot (the second is replaced when both are full). A weapon (item `$34` and up, as the game's own pickup decides) goes to the weapon slot instead, replacing the one held: Move exchanges weapons only between weapon slots, so a weapon in a carry slot could never leave it (owner report, December 6, 2026). |

How each works, with addresses, is in `core/hooks/cheats.inc` and `symbols/README.md`, "Cheats". They change game state on purpose. Save states made while a cheat was in use since the game was started or loaded carry a mark: the slot's date shows in orange and the help line adds "cheats used". The battery save carries no mark.

Teleport replaced Walk through walls (owner request, December 5, 2026): stepping onto wall tiles set off the game's rescue of a stranded character at once, so the cheat was of no use. Teleport enters the door transition (game mode 5) as a door does. The door list is in ROM, which the read policy cannot answer, so at the list's first comparison the list pointer (`$17`) is moved to RAM and the comparisons and the reads of the destination are answered: the chosen door of the chosen room (`symbols/rooms.md`, "The door transition"). The game then reads that room's list itself, places the party and loads the room. The door is the room's first open one in the map's door table (`fe_map_warp_door`), else its first locked one: arriving at door 0 dropped the party at once in rooms such as `$32` and `$3A`, whose first entry is a hole or a wall (owner report, December 6, 2026). Some rooms start their own event on arrival, as they would through a door: `$31` a battle, `$3E` its ghosts.

### Room changes

When the game changes rooms (game mode 5, about 80 frames for a door), Confirm runs the rest at 16 times speed, silently. The skip sends no input to the game: the same frames run, faster. The layout test checks that a skipped room change ends in exactly the state of an untouched one. A battle's opening (the field, then black, about five seconds) is skipped the same way, up to the battle's picture (`docs/wide.md`, "The opening").

### Font

The owner asked for a more readable font (December 5, 2026). Settings, Access, Font offers:

- **Clear** (the default): bold and upright, two-pixel stems, proper lower case with descenders.
- **Thin**: one-pixel strokes, in the same shapes.
- **Original**: the English patch's own brushy, slanted hand, as before.

Both new fonts are our own drawings (`frontend/font.c`); only tile numbers come from the game. They replace the patch's letters everywhere text is read: the game's dialogue, names, menus and item lists, and this front end's menu, notices, panels and map.

The game draws text as background tiles `$A0`–`$FF` from the pattern table at `$1000`. After each frame, `fe_font_picture` walks the picture's lines with the scroll, pattern table and mirroring the PPU used (`sh_machine_lines`), reads each tile number from nametable RAM, and redraws a cell only when:

- CHR RAM still holds the patch's glyph for that tile (low plane equal to the ROM's bytes, high plane zero), so screens that load other art there keep it;
- the picture shows exactly that glyph in two colours. A cell whose tile changed after the PPU drew it is left alone, and pixels of a third colour (a sprite over the text) keep the sprite.

The new glyph takes the cell's own two colours. Two-letter tiles keep two letters: `'s 'v 'm 'd 'r 'l 't`, `ll`, `it`, `il`, and `ght` across `$F9 $FA`. `$CD` is the patch's "i" that joins `ght` ("Lighter"). Symbols (`$CC`, `$F1`–`$F3`, `$F5`, `$F6`), the window borders and the cursor stay as the game draws them.

The font is presentation only: it reads machine state and writes the presented picture. Game state, timing and save states never change, and the Original setting gives the reference picture back exactly (the front-end and layout tests check both).

### Smooth motion

The owner asked for smoother motion (December 5, 2026). The window used to run frames whenever the audio queue ran low and present without VSync, so frames reached the display at uneven moments: some showed twice, some never, and scrolling stuttered.

Settings, Display, **VSync** (on by default) presents in step with the display, paced by `frontend/pacing.c`:

- **Lockstep** on displays within 1.5 Hz of a multiple of the NES's 60.0988 Hz (60, 59.94, 120, 240 Hz): one frame every refresh, or every second or fourth. Each frame shows for exactly the same time. The game runs at the display's pace, 0.16% slow at 60 Hz and 0.26% slow at 59.94, too little to hear or see.
- **By time** on everything else (75, 144, 165 Hz, variable refresh): frames are owed at the console's rate from the time that passed, and the window presents only after a new frame. A G-Sync or FreeSync display then refreshes with the game, evenly; a fixed one shows each frame at its next refresh.
- **Checked.** The time between presents is measured. Lockstep lasts only while the median of each 30 presents agrees with the reported rate within 5%, so a display that reports 60 Hz but refreshes at 144, or a driver that ignores VSync, falls back to pacing by time instead of running the game fast. A new display, a restored window or the setting starts over. A stall (a dragged window) is not caught up in a burst.
- **Audio** is resampled (linear) to the game's pace: stretched by the lockstep speed difference, then by at most 0.5% more to hold the queue near 50 ms. The queue is topped up with silence when it runs low (start, the end of a pause) and cleared if it ever passes 200 ms.

Off restores the earlier pacing by the audio queue. Either way the same frames run with the same input: pacing decides only when a frame reaches the screen, never what it contains, so game state, input and save states are unchanged. Fast-forward runs its 2 to 8 frames per paced frame as before.

### CRT

Settings, Display, **CRT** (Off by default). The first version offered Sharp, Crisp, Soft, Smooth and CRT; after trying them the owner kept only the CRT, as an on/off setting, and asked for a stronger one, with crt-royale as a starting point (December 5, 2026). `frontend/filter.c` is our own code, written from the ideas such shaders use; none of crt-royale's code is used (it is GPL).

It applies to the game picture and, with the panels on, to the panels and the battle screen too (owner report, December 6, 2026: the CRT "doesn't affect the UI elements of our making"). Then the filter's source is the whole window at the playfield's pixel grid: the picture, extended to the window's edges in the clear colour, with the HUD sampled in at each cell's centre (`fe_crt_source` in `frontend/frontend.c`), so the tube bends and scans the panels with the picture. Menus, notices and the map stay crisp on top. The filter works in linear light: each NES line is a Gaussian beam that widens on bright pixels (0.27 to 0.42 lines), the horizontal blend is firm, halation adds a blurred copy of the picture, an aperture grille dims the other two channels of every 3-pixel triad to 62% (with the brightness brought back up), the picture bends gently (more vertically than horizontally, less on wide frames) with rounded corners, and a vignette darkens the edges. The texture is k times the picture, k = window height / 240 rounded, from 3 to 8, lowered past about 4.5 million pixels; the host scales it linearly to the game rectangle and makes its rows on up to eight threads (about 12 ms a frame at 3840×2160 on a 12-thread CPU, 2–6 ms at common sizes). Presentation only: Off gives the reference picture, and Original 4:3 stays pixel-identical.

### Lighting

Settings, Display, **Lighting** (Off by default; owner request, December 5, 2026: "light sources, smooth falloffs and shadows, holding a candle emits a soft light around the party instead of just flat squares", automatic, with no per-room work; after playtesting, with a mockup: "just some LUT for atmosphere, a dimmer room and a subtle glow around the characters"). `frontend/light.c`, in the field only, in Original 4:3 and Wide.

It draws the room on its own from the player's ROM (`frontend/room.c`) at the camera of the game's picture. Where the game's picture differs from that drawing, the game drew something over the room: an actor, a window or text. Sprites are told apart by the PPU's own sprite pixels for the frame (`sh_machine_sprite_cover`), windows by their nametable tiles (`docs/wide.md`, "Wide rooms").

- **Other rooms.** The house is dark, and the party carries the light; the fresco rooms, where the game is saved, keep a warm, bright look. After a first cold grade the owner compared it with their reference picture (December 6, 2026: "It just has blue filter on it. Make it closer to the reference"). Measured against the game's own picture of the same room, the reference shows the room away from the party at 5 to 10% of the game's brightness and the floor beside it at about half, colours keep about half their saturation, and only neutral colours (the stone) and the shadows turn teal, while the wood and the carpets stay brown. So the house (`pool_grade` in `frontend/light.c`):
  - **The pool.** Each character in the room carries a light that falls off as a Gaussian of 60 pixels, full around the active character and 80% around the others, combined as 1 - (1 - f1)(1 - f2)...: one soft pool around the group. Brightness goes from 8% far from it to 68% at its heart.
  - **Colour.** Saturation is kept at 60% far from the light and 55% in it, with a slight gamma (1.15). The cool tint (red 80%, green 97%) applies in full to neutral colours and not at all to saturated ones, so stone reads teal-grey and wood brown. The dark is lifted a touch towards teal (about 1, 4, 4 of 255) and the light carries a faint haze (9, 12, 13 at its heart).
  - **Characters** keep at least 85% of their light and 85% of their colour, so they read in the dark.
  - Actors and windows cast a soft shadow 2 pixels right and 3 down onto the room, and the occlusion below darkens the floor along walls. The game's windows and the confirm prompt keep their colours.

  The grade stays through the game's scripted messages over the field (mode 9, such as Emi's "A chasm... If only we had a bridge."; December 6, 2026, owner report), as with its command windows (mode 4), as long as most of the picture outside the windows is the room.

  The fresco rooms (`$1A`, `$1E`, `$1F`, `$25`, `$2F`, `$3A`, `$41`, `$42`, `$46`, `$47`) keep the Cozy look: a tone curve per channel (brightness, gamma and tint), 95% of the colour, and a wide warm glow around the characters (full around the active one, 70% around the others). Warm light is otherwise the candle's alone (below). The thirteen per-room looks of December 5, and the first cold grade of December 6, are gone. Two passes follow the grade:

  - **Bloom.** What is brighter than a knee is taken at half size, blurred to about 10 pixels and added back: in the house from a low knee (luminance 50, full at 150) in a cool white, so the light around the party glows; in the fresco rooms and under the candle from luminance 120, warm.
  - **Vignette.** The frame darkens smoothly towards its corners: deep in the house (up to 70%, from a quarter of the way out), light in the fresco rooms.

  The game's windows are left out of both.
- **Dark rooms.** The game draws a dark room black and, while the active character holds the lit Wax Candle (`$627D` = `$26`), redraws it in 32-pixel blocks around them (`0B:AA07`), which shows as square patches. A room counts as dark when at least a third of what the drawing shows inside the game's view, windows aside, is black in the game's picture (room `$01` is). It was most, until the East Wing's `$45` showed the game's square patch: its candle patch is 160 pixels wide, so the lit part outweighed the dark until a wall cut it off (owner report, December 6, 2026). With the candle, Lighting shows the drawn room lit by a warm, candle-coloured circle around the holder, brighter at its heart, that fades smoothly to black, with a slow, slight flicker, with the same bloom and a light vignette. Sprites keep all their pixels, black outlines included (they used to look see-through). Without the candle the picture is the game's own. While the game's windows are open (game mode 4) a room keeps the dark or lit verdict of its last field frame: the black between and around the Item windows read as a dark room, so the grade went away whenever the inventory was open (owner report, December 6, 2026).

- **Occlusion** (owner request, December 6, 2026: "occlusion shadows to the environment in the lighting pass"). The floor darkens toward whatever bounds it: walls, furniture, pits and doors, up to 60% at a wall's foot and fading over about 16 pixels, deepest under a wall to the north and in corners, since the light falls from above as the characters' shadows do. The floor is the walkable area around the party: 16-pixel metatiles of type 0 (`$EEB0`; walls are type 1, doors 12 and 16-23, furniture and the rest their own types), and of any other type a character stands on that is not a wall or a door (room `$20`'s orange floor is type 2 and its bridges type 10, which gave the characters square shadows there: owner report, December 6, 2026), 4-connected to a character's tile, worked out for the tiles in view and six beyond each edge. Everything else occludes, so wall tops and unreachable areas drawn in floor colours are left alone. The occluders are blurred twice (box radius 8) and the field is read 1 pixel left and 3 up, so the shade is smooth along staggered walls and falls below and to the right. Both the room grade and the candle use it; sprites and windows keep their colours. `frontend/light.c` (`build_walls`, `build_ao`, `occlusion`).

There are no other light sources: the ROM does not mark candles, lamps or windows. Presentation only; Off gives the reference picture.

### Music under effects

Owner report, December 6, 2026: getting hurt cut into the music ("Fix the sound"). The NES has two pulse channels, a triangle and a noise channel, and the game's sound driver (bank `$0B`, update `$823D`, called each frame from `$C146`) gives a channel to an effect while it plays: its bit in the low nibble of `$0F` is set, the music stream on that channel keeps advancing, and only its register writes are skipped. The four channel records are at `$0150`, `$016F`, `$018E` and `$01AD` (pulse 1, pulse 2, triangle, noise).

`frontend/music.c` puts the music back. Before each frame it copies the 2 KB of RAM; after the frame it runs the driver's update on the copy, with the effect bits cleared, in a small 6502 interpreter that reads the player's own ROM (bank `$0B` and the fixed bank). The copy's register writes drive a second APU of our own (pulse, triangle, noise), mixed and filtered as the machine's own APU is (upstream `hw_apu.c`: the DAC curves, then the NES output stage). The channels an effect holds in the real machine are added from it under the effect, faded in and out over 5 ms. The copy is thrown away, so the game's state, timing and save states are untouched; only the sound changes. The interpreter's writes were compared with the real driver's, frame by frame (identical), and its music with the machine's (the same notes and levels). Settings, Audio, Music under effects (on by default) gives the original channel sharing back. It is outside the presets.

Not every effect has music to restore: the battle's hits use the noise channel, which the music does not use.

### Menu sounds

Moving, changing a value, confirming, going back, switching tabs, opening and closing the menu and the wheel play short pulse-wave blips. They are our own synthesis, not game audio, at the game's volume. Settings, Audio, Menu sounds turns them off. A volume change plays one at the new level.

## The menu

One panel over the dimmed, frozen game, drawn in the game's own window style: its border tiles ($FB corners, $FC and $FD edges), its font (or ours, with the Font setting), and its blinking $FE cursor, all read at runtime from the player's patched PRG (offset `$2F900`, tiles `$A0`–`$FF`, 1 bit per pixel; see `symbols/README.md`). Glyphs the font lacks (arrows, a dash, parentheses, slider segments, the PlayStation symbols) and the input icons are our own drawings in `draw.c`.

```
Pause list   Resume | Save state | Load state | Settings | Controls | Reset | Quit to launcher
Title menu   Continue | New game | Load state | Options | Quit to launcher   (at the title; Options is Settings)
Settings     tabs Display, Audio, Controls, Gameplay, Access   (LB/RB, or Z/C, shown at the ends of the tab row)
             Controls tab -> Remap controls   (the deepest page: two below the pause list)
```

| Tab | Rows |
| --- | --- |
| Display | Preset (Modern, Classic; Custom once one of its settings is changed), Aspect ratio (4:3, Widescreen, Ultrawide), Window (windowed, fullscreen), VSync (on, off; "Smooth motion"), Lighting, CRT, Party panels, Map panel, Tool icons (see `wide.md`, `map.md`), Item menu (Modern, Classic; "The inventory" above). Party panels are Life and Tool only: the map panel and the Controls hints follow their own settings, and in Widescreen without the party panels they still show beside the full-size playfield, a scale step smaller where they would not fit at the world's scale, and give way where they never fit (December 6, 2026, owner report) |

Presets and fewer rows (owner request, December 6, 2026, "settings bloat"). **Modern** sets Widescreen, the party panels, the map panel, tool icons, control hints, button prompts, Lighting, the Clear font and the Modern Item menu; **Classic** sets the game's own 4:3 picture and font with all of those off. The window, VSync, CRT, the safe area and the other tabs are left alone. A first start with no settings file is Modern (`fe_first_start_preset`, called by the game window; the tests start from the plain defaults). A settings file the game did not write (it has no `version` line), such as the one RecompLauncher's settings page can write before the game first runs, is still a first start: Modern, except the settings the file names (December 6, 2026, for 0.4.0). **Aspect ratio** replaces Display mode and Safe area: 4:3 is the original picture, Widescreen is Wide with the panels in the 16:9 safe area, and Ultrawide spreads them to the window's edges. In 4:3 the Life, Tool, Controls and map panels sit beside the picture where the window has room for them. Retired, with their values fixed: Scaling (always whole steps where they fit; Fit had also put the battle's centre window off), Pixel shape (square), Sprite flicker (the sprites the NES hid are drawn) and Wide rooms (always on in Widescreen). Old settings files that name them load, and those values are kept.
| Audio | Volume (11 steps), Mute, Music under effects, Menu sounds |
| Controls | Button labels (auto, Xbox, PlayStation, Switch), Remap controls, Reset controls |
| Gameplay | Text speed (normal, fast), Pause unfocused, Room hints, Title menu, Fast-forward (hold, toggle), Forward speed (2×, 3×, 4×, 8×), Cheats |
| Access | Button prompts, Control hints, UI scale (default, large), Font (Original, Clear, Thin) |

How it follows "Menu design" in AGENTS.md:

- **Rows.** One setting per row, label left, value right. Left and Right change values in place (◀ value ▶, or a ten-segment slider). Confirm only opens a page or runs an action.
- **Focus.** One focused row: a red bar (NES colour $16) and the game's cursor. Focus skips text that is not a row, wraps at both ends, and comes back to the same row when a page is reopened. The pause list starts on Resume each time.
- **Help.** A two-line area at the bottom of the panel describes the focused row. Notices from the menu (saved, swapped, refused) appear there in white.
- **Preview.** Display settings apply behind the menu at once. The game is paused, so a volume change plays a short tone of our own at the new level.
- **Hints.** A bar along the bottom edge shows only what works right now, as glyphs for the last device used and the selected label family.
- **Confirmation.** Overwriting a slot, Reset controls, Reset all, Reset, Quit and a New game over the game's save ask first, with focus on Cancel.
- **Save and load.** Quick slot first, then Slot 1 to 8. Each row shows the date. The focused slot shows a thumbnail, plus the active character and the room number, on both pages. The panel keeps room for the preview however few slots are used. Loading closes the menu.
- **Remapping.** Confirm on an action shows "Press a key or button" with a 5-second bar. Esc cancels. A conflict offers to swap, focus on Cancel. Y (or R) restores one action's default. Menu navigation never depends on bindings: arrows, Enter, Esc, Backspace, Z, C and R on the keyboard, and the D-pad, stick, A, B, LB, RB and Y on a gamepad always work. A swap that would leave the menu without a gamepad button is refused.
- **Pixel grid.** The overlay is drawn on its own integer-scaled canvas. Its scale is chosen so that the 8 px text is at least 1/30 of the window height, given the window is 720 px tall or more. Large UI scale targets 180 lines instead of 240. Below 720 px the rule cannot hold with integer scaling, and the menu stays readable but smaller.
- **Transitions.** The backdrop fades in over 120 ms. No transition touches emulation.

The menu never runs a frame. Save states taken from it capture the frozen moment. After the menu closes, buttons still held are ignored until released, so the A that picked Resume never reaches the game.

### The title menu

Owner request, December 6, 2026: "when you launch the game and on a start screen to have main menu? Stuff like continue, load, new game, options". When the title waits for Start (`$50=0`, `$51=1`, `$52=1`), a compact window opens under the game's logo, over PRESS START and the copyright lines: **Continue**, **New game**, **Load state**, **Options** and **Quit**. Rows are 12 pixels high, so five fit between the logo (it ends on the title's line 145) and the button hints. There is no help line, no dimming and no pause: the title keeps running with its music, and the game gets no input behind the menu. Back and the Menu button do nothing there, because the menu is the title. Its Options (the Settings tabs) and Load state pages return to it.

The original title answers only Start. Start runs game mode 2 (`$05:AB17`), which continues the game's save when it finds one and otherwise starts a new game with the name entry (`$CBED`). It finds one when the work area's save flag `$617B` is set (only the field command Save sets it, `$DA9A`), the save area carries the signature at `$7FFB`–`$7FFD` (the three bytes at `$05:AB44`, read from the player's ROM), and the 16-bit sum of `$7100`–`$7FFD` (`$03:BF8F`) equals `$7FFE`/`$7FFF`. A new game replaces the save area, with the flag clear, as soon as its name entry starts. The game's Save ends with "Continue? Yes / No"; No says "Hold RESET to save the data", which is what the pause menu's Reset is for.

- **Continue** is shown when there is a game save or a save state. With a game save it presses the game's Start, and the game continues its save. Otherwise it loads the newest save state (by the time in its slot file).
- **New game** presses Start. Over a game save it asks first ("Replace the game's save?", focus on Cancel) and then clears `$617B`, so the game's own test takes the new-game branch. That flag is the only value the menu writes.
- **Load state** is shown when a state exists.
- **Reset** (pause menu, after Controls) powers the machine on again with the battery-backed cartridge RAM as it is, which the game cannot tell from the console's Reset, and the title menu opens.

A save state loaded at the title another way (quick load, F3) leaves the title, and the title menu closes with it; a state made at the title brings it back. Settings, Gameplay, Title menu (on by default, outside the presets) turns it off for the plain title, where Confirm starts the game as before. `frontend/frontend.c` ("The title menu"), `frontend/menu.c` (`P_TITLE`).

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

`sweet-home-frontend-test.exe` (`core/native/frontend_test.c`, built by `tools/build_zig.py` and `tools/build_native.py`): 680 checks pass on the Zig builds of both versions (470 at the end of Phase 4; Phase 5 added fast-forward and settings-migration checks; the map added 39 on December 3, 2026, and more on December 5; the Font setting added 5; smooth motion added 16, and the gamepad run now also covers VSync, Map panel and Font; the Side fill row went with the dither; the folded Tool panel added 1; the cheats added 26; the CRT setting 10; the Wide rooms and Lighting rows 4 each; the title menu and Reset 25; a quick load at the title 1 and a first start under a settings file the game did not write 5).

- **Title menu.** It opens over the running title, on New game with nothing to continue, and the game waits behind it while Start is held. Back keeps it, Options opens Settings and Back returns. New game with no save starts the game's name entry at once. With a game save written as the game's Save writes it, the menu opens on Continue, and Continue continues it (`$50=1`). New game over it asks first, Cancel keeps it, and confirming reaches the name entry with the save replaced. With the setting off the plain title shows. Captures `title-*`.
- **Reset.** It asks first, keeps the battery RAM byte for byte, and reaches the title and its menu.
- **Gamepad only.** View opens the menu on Resume. The test visits every pause row and checks wrapping, then visits every Settings tab and every row, steps each value through all its states, resets each with Y, and switches tabs both ways. It remaps with Cancel and Swap, restores a default, lets a capture time out, and is refused a swap that would strand the menu. It moves Confirm and Back to the triggers and still drives the menu with A and B, then confirms Reset all. It scrolls and wraps the Controls list, saves to an empty slot, cancels and confirms an overwrite, lists and focuses slots on Load, cancels and confirms Quit, and returns to Resume.
- **No effect on the game.** The memory hash is unchanged through the whole gamepad session, the keyboard session, settings changes and saves, and no frame runs while the menu is open. A 300-frame run with the menu, a focus loss, two resizes and the map in between matches an uninterrupted run frame for frame. The button that closed the menu never reaches the game.
- **Fast-forward.** Left Shift or RT gives 4×, release returns to 1×, toggle mode works with one press each way, and the menu stops it.
- **Keyboard.** Esc, arrows, E, Enter, Q, Z, C and R all work. A key capture works, Esc cancels it, and R restores a binding. F11 toggles fullscreen.
- **Pacing.** 60 Hz gives one frame every refresh; 59.94 Hz is lockstep with audio stretched by 60.0988/59.94; 120 Hz alternates; 75, 144 and 165 Hz give 600 to 601 frames in 10 seconds and never two in one refresh; 144 Hz with missed refreshes keeps the game speed; a display that claims 60 Hz but refreshes at 144, and presents that never wait, both fall back to pacing by time; hitches do not end lockstep; stalls are not caught up. The resampler gives its input back at 1:1 and stretches by its ratio, and a simulated minute of play keeps the audio queue between half and twice its target.
- **Font.** In the Look dialogue, Original leaves the picture exactly as the machine drew it, Clear and Thin each redraw the text and nothing above the dialogue box, and the memory hash does not change. Clear is the default. Captures `font-original`, `font-clear` and `font-thin`.
- **Prompts.** No prompt shows in the field or while text prints. The prompt sits beside Party and follows to Item. It matches the drawn glyph exactly for keyboard and each label family, doubles with large UI, and disappears with prompts off. After Confirm is rebound to X, the prompt shows X, X runs the command, and A no longer does. The dialogue prompt shows when Look's text waits.
- **Files.** A damaged slot is refused and the game is unchanged. Settings survive a restart. A blocked settings file is reported.
- **Captures.** 288 window captures: every page at 960×720, 1280×720 and 1680×720, at both UI scales, with each label family and with keyboard glyphs, plus prompts, the three fonts and the map (`map.md`). `tests/fixtures/menu-captures.txt` holds their SHA-256 hashes (no pixels). Two runs and both compilers produced identical hashes. `--captures <folder>` writes the PNGs for local review. They contain game pixels, so they are never committed.

Real window (`build\zig\sweet-home.exe`, keys sent with Windows `keybd_event` scan codes, screen captures):

- Esc opens the menu, the arrows move, E opens Settings, C moves to Audio, Left lowers the volume (written to `settings.ini` as 5), Q goes back and Esc closes. The title screen then continues.
- With the menu open, two captures 3 seconds apart differ only in the blinking cursor: the game picture is frozen.
- Smooth motion (December 5, 2026; MMC1 build on a 144 Hz display, `SH_DEBUG_SHOT` pacing log every 2 s): with VSync on, windowed and fullscreen, 60.0 frames and 60.0 presents a second (pacing by time) and an audio queue of 15 to 75 ms. Claiming 60 Hz (`SH_DEBUG_REFRESH=60`) falls back to pacing by time within half a second, then 60.0 frames a second. VSync switched off in the menu takes effect at once and is saved; off, the old pacing holds the queue at 29 to 66 ms.
- Font (December 5, 2026; `SH_DEBUG_SHOT` captures at 1600×900, Wide): after a quick load, Look's dialogue, the Life, Tool and Controls panels, the map panel and full map, a notice and the pause menu all draw in Clear. The MSVC build passes the same front-end, layout and core suites with identical capture hashes.

The core suites still pass on the new build: `sweet-home-test` (55 of 55), `tests/native-parity.mjs` (6,830 frames), `tests/native-session.mjs` (3,628 frames), and `tests/shipped-scan.mjs` on the runtime and on the packaged layout (no game bytes).

```powershell
python tools/build_zig.py
build\zig\sweet-home-frontend-test.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS --data-dir build\qa\fe-data --fixture tests\fixtures\menu-captures.txt
```

Use a fresh `--data-dir` each run. Add `--update-fixture` after an intended visual change, and `--captures build\qa\menu` to look at the pictures.

## Not verified

- Physical Xbox, PlayStation and Switch controllers through SDL, and stick drift on real hardware. The gamepad tests drive the same front-end calls the host makes, but not SDL's controller events.
- In the real window: fullscreen switching, focus loss and resizing. The tests cover them through the front end, not by hand.
- Listening: game audio at each volume step, and the preview tone. With VSync, listening for resampling artefacts.
- Smooth motion by eye. Lockstep on a real 60 or 120 Hz display (only simulated and claimed here), and evenness on a variable-refresh display.
- Readability at TV distance on a real television, and per-monitor DPI changes. The fonts have not been read by a player through a long session.
- The Font setting beyond the opening route and the foyer: screens that load other art into the font's tiles (the ending, for one) are expected to keep it, by the CHR check, but were not visited.
- "Quit to launcher" starting the launcher. The test checks only the request.
- Every scene beyond the opening route for prompt placement.
