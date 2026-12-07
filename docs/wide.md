# Wide display and UI layout (Phase 6)

Results from December 1, 2026. The rules are in AGENTS.md, under "Display modes", "Wide rendering contract" and "Wide UI layout". The spike is in `wide-spike.md`.

## Modes

Settings, Display:

| Row | Values | Default |
| --- | --- | --- |
| Display mode | Original 4:3, Wide | Original 4:3 |
| Safe area | 16:9, Full width | 16:9 |
| Party panels | On, Off | On |
| Tool icons | On, Off | On |
| Map panel | Off, On | Off |
| Control hints (Access tab) | On, Off | On |

- **Original 4:3** is the reference: the raw picture, integer-scaled (or fit), on black. No fill and no panels. With prompts and tool icons off it is pixel for pixel the machine's picture. A test checks this at 960×720 and 1280×720 in every scene.
- **Wide** fills the whole window, whatever its shape: 16:9, 21:9, 32:9 or anything else. AGENTS.md lists 16:9 and "21:9 and wider" as modes. Both are this one mode, which follows the window, so there is never a black bar.
- **Safe area.** The panels anchor to a centred 16:9 region by default, so on ultra-wide screens the interface stays near the action. Full width anchors them to the frame's edges.
- **Pixel shape** and **Scaling** (Square or 4:3 TV, Integer or Fit) apply in both modes.

## The playfield

The playfield stays unmodified in the centre: it is never stretched, cropped or redrawn. In Wide with panels, it shrinks by whole steps until both panels fit beside it in the safe area, but never below two thirds of its largest size. On a window too narrow for that, such as a 4:3 window in Wide mode, the panels give way and the playfield stays full size.

| Window | Playfield | Panels |
| --- | --- | --- |
| 960×720 (4:3), Wide | 3× | hidden (no room) |
| 1280×720, 1680×720, 2560×720 | 2× | 2× (Large: 2×, no room for 3×) |
| 2560×720, Full width, Large | 3× | 4× |
| 1920×1080 | 3× | 3× |

The playfield keeps the same size in every scene, so nothing jumps when panels hide in an unclassified scene.

## The sides

Outside battles the sides are black. The owner chose this on December 1, 2026, after seeing the blurred extension of the picture's edges. The Dither option that followed was removed on December 5, 2026, at the owner's request: true widescreen is to fill the sides with the scene itself, and the battle is the first scene that does.

The host draws one picture: the game's 256 columns plus, in Wide, enough columns either side to reach the window's edges at the playfield's scale (`FeLayout.pic_w`, `pic_e`; `fe_wide_picture`). Its middle 256 columns land exactly on the playfield rectangle, so Original 4:3 is unchanged.

## Wide rooms

Settings, Display, **Wide rooms** (On by default; owner request, December 5, 2026: "Room plus a camera change"). In the field, Wide shows the rest of the room beside the game's picture, and the camera follows the leader across the wider frame. `frontend/room.c`.

- **Where the tiles come from.** The game keeps only the 256 visible pixels of a room in its nametables (a three-screen corridor holds exactly 32 columns; the rest are cleared). So the front end draws the room itself, as the game's tile lookup does (`symbols/rooms.md`, `$EEB0`): screen list, 32-pixel blocks, four metatiles a block, switch flags in cartridge RAM. A metatile's attribute pair (bank 3, `$8000`) gives its first tile in byte 0, laid out t, t+2 over t+1, t+3, and its palette in the top two bits of byte 1. Pixels come from the live CHR RAM and palette RAM, so fades and the game's own tile changes follow. Nothing is copied from the ROM into our files.
- **The camera.** The game's camera (`$AB`/`$AC`, `$AE`/`$AF`, `$E8F3`) puts the leader 136 pixels from the left and stops at the room's edges. Wide rooms keep its vertical position and choose the horizontal one again for the frame: the leader in the middle of the frame, past the room's walls if need be, with black there, so the leader never walks under a side panel (owner request after playtesting, December 5, 2026). The one limit is that the game's own 256 pixels stay whole inside the frame; at 16:9 that can leave the leader a little off centre beside a wall.
- **The game's picture** (sprites, dialogue, windows, prompts) sits where its camera puts it in that view, unmodified. The picture shows the previous frame's scroll while `$AB`–`$AF` already hold the next, so the scroll is read from the PPU's middle line (coarse and fine X less the two tiles fetched ahead, coarse and fine Y less the line, modulo 240), with the game's camera choosing the screen.
- **Safety.** Each frame the drawn room must reproduce the game's picture in its outer 8-pixel columns (90%); otherwise the frame falls back to black sides, centred. Lines where the PPU drew no background stay black, and where it hid the leftmost 8 pixels the drawn room shows through.
- **Late rows.** While the camera scrolls up or down, the game writes the newly shown row of tiles a few frames late, into the top or bottom 8 lines of its picture; a CRT hid those lines in its overscan. Beside the drawn room they flickered (owner report, December 6, 2026), so in the field (game mode 2) a line in those bands where more than a quarter of the background differs from the drawing keeps the drawing, with the game's sprites on top. Original 4:3 is unchanged.
- **Room objects.** The game builds sprites only for what its camera shows, so items on the floor used to pop in. Outside its 256 pixels the front end draws the room's objects (slots 6–26) as the game's sprite routine would (`$C87E`, `$C99E`, `$CA68`, bank `$0A`): the frame's tile list from `$8000`/`$8128` (or `$80FF`/`$8227` from type `$55`), the offset list through `$8250`/`$834F` and `$8378`/`$83A3`, the frame offset `$05B0`, flips from `$0436` bit 5. Objects the game places by screen position (`$0436` bit 7, `$066D`/`$06A3`, which is world less camera and is kept only while on screen, bit 1) take 8-bit offsets; the others 16-bit ones. Only the tiles come from the ROM at run time; sprites use the live CHR RAM and palette, and hide behind the background where the game's would. Drawn at the game's own camera they match its picture (90% of their pixels in the owner's save states; the rest are sprites overlapping). Characters, and objects of `$0436` bit 6, are still drawn only by the game. An object whose world position is at or past the room's size (`$45`, `$46` screens) is not drawn: room `$3E` keeps its ghosts there until their event, and they showed beyond the walls.
- **Windows.** In game mode 4 (commands, Items, Look, Life, dialogue) the windows are found as the tiles where the nametable differs from the room's own tile at the picture's camera, grouped into boxes; the confirm prompt beside them goes along. They move together, by one offset, so that they sit in the middle of the frame, clear of the side panels (owner request, December 5, 2026), and the room is drawn where they were. The offset is kept while the windows stay within the centred 256 columns, so a second window (Use, Move) opens beside the first instead of shifting it. The windows are pasted after the lighting, so they keep their colours. In a dark room, where every tile differs, nothing is moved.
- **Limits.** Battles keep the corridor and the battle screen.

## The battle corridor

In Wide the battle's corridor opens up across the frame (owner request and mockup, December 5, 2026). Before, the enemy stood in a small box in the middle of a large black screen.

- **The gap widens.** The side walls, as the game drew them, move outward by 40 picture columns each, where there is room. The dark space between them widens, so the enemy stands in a broad hall. The far ceiling beam stretches with them: its straight middle repeats in 8-pixel steps, and its angled corners move with the walls. The enemy keeps its own size and place.
- **The front wall continues.** The pillars' flat faces continue outward to the window's edges, repeating their outer 16 columns (cornice, face and base rows together).
- **The backdrop fills the rest.** The sides above and below the corridor take the backdrop colour, as does the window around the picture. The red flash the game uses on a hit therefore fills the whole frame.
- **Panels.** Where the battle screen below fits, it takes over. Where it does not, Life and Tool move down beside the game's battle windows, level with their top (picture row 144). The Controls hints are not shown in a battle, because the field shortcuts do nothing there.

The geometry comes from the corridor itself, measured in the battle frames listed below.
- The view fills rows 32–143 between columns 32 and 223. The game's windows start at row 144.
- In rows 48–143 the walls end at columns 80 and 176, and the dark space lies between them.
- In rows 32–47, the far beam's angled corners end at 96 and 160.

The front end uses only pixels the game drew in that band. The only pixels it makes up are backdrop and repeated beam and wall.

**Guard.** The corridor widens only when the frame looks like a battle screen: rows 0–31 one colour, and the picture's margins beside the view (columns 0–31 and 224–255 of rows 32–143) the same colour. That held in every frame of the attack, Tool, Pray, Call and Run turns captured with the trailer tool, including the corridor drawing in, the windows wiping in and the hit flash. On any other frame (a first battle frame still showing the field, say) the picture is left alone with black sides.

This is presentation only. Game state, timing and save states are unchanged, and Original 4:3 still shows the battle exactly as the machine drew it. It does depart from "the original playfield stays unmodified in the centre": the walls' old columns now show the widened dark space. The owner asked for this layout.

## The battle screen

The owner's redesign (December 5, 2026; `docs/mockups/battle-redesign/SPEC.md`) replaces the game's battle windows with one centre window under the corridor, and raises Life and Tool beside it. `frontend/battle.c` draws it; the RAM it reads is in `symbols/README.md`, "Battle".

**Where.** Wide with the party panels on, when both panels and the centre window fit side by side in the safe area (640 UI pixels) and the corridor's 112 rows, an 8-pixel gap and the 132-row window fit in the height. That holds at the world UI scale with the 16:9 safe area, from 16:9 windows up, at 720 pixels and taller. Elsewhere (Large UI on a 720-pixel window, say, or a full-width safe area at 720 pixels) the battle keeps the corridor layout above, with the game's own windows.

**Layout.**
- The picture moves up so that the corridor and the centre window are centred together in the window. The rows from 144 down, where the game's windows are, take the backdrop colour.
- The walls fade toward the window's edges: in the last 128 picture columns at each end, a 4×4 ordered dither steps each colour one NES brightness row darker, then to black.
- The centre window (304×132 UI pixels) sits 8 pixels under the corridor, centred. Life and Tool sit at the safe area's edges, their tops 48 pixels above the corridor's foot.
- The active character's row in Life has a blue band and the cursor; its block in Tool has the band and white items. Life shows no switch keys in a battle.

**The centre window** follows the game's own window (`$88`):
- **Log** (the command window, or a message): the battle's messages, newest at the bottom, five lines shown and 40 kept. Each line is taken from the game's text printer as it composes it (the 20-tile buffer at `$0754 + $CF`, on the frame `$C9` becomes 2), so scrolling and wiping never repeat or cut a line. One window's lines join into one entry, wrapped at 36 characters; the newest entry is white, the two before grey, older ones darker. After a load, the message on screen is transcribed once, so a message waiting for Confirm still shows.
- **List** (`$88` = 10, the Tool item list; 15, the Call list): the game's list, transcribed from its window, with the game's highlighted row (`$89`) on the band.
- **Pray** (template 17): the game's Pray meter, copied as pixels from its window.
- **Anything else**: the game's window band (picture rows 144–231), copied as pixels into the centre window, so no window is ever lost.

While a message waits for Confirm (the printer's `$C9` = 4), the Confirm glyph follows its newest line, as the prompts put it on the game's dialogue box, unless prompts are off. The game's first message (the enemy's name, "Grave!!") waits for it, and without the glyph the battle seemed slow to start (owner report, December 6, 2026).

**The opening.** From the switch to game mode 10 the game keeps the field's picture for about 100 frames, fades it, holds black for about 185 and then brings the battle's picture in. The corridor test alone accepts a dark room and the black, so the front end follows the picture instead (`fe_battle_intro`, `frontend/frontend.c`): while the field shows, the room drawing, Lighting and the field's layout go on; once the picture is one colour it stays black with the field's panels; the battle's layout comes with the first frame that is not one colour. Before, a dark room's last field frames already took the battle's layout and dropped the effects. Confirm during the opening runs it at 16 times speed with no input, as for a room change; the skip ends with the battle's picture, so the next Confirm reaches the first message.

Above the log, at the top right, the enemy's name sits on a dark red tag on the border (`$602A`, which the game fills at battle start). Under the log, a divider names the acting character (`$6179`), with their tool icon.

**The command bar.** Attack, Tool, Call, Pray and Run as five buttons with our own 16×16 solid-shape icons; the Tool button shows the acting character's own tool. The selected button is the game's cursor (`$89`) and is drawn on the band; the others are grey. While the game's command window is open, Left and Right reach the game as its own Up and Down, which step its cursor through the same order (Attack, Tool, Call, Pray, Run). The bar stops at both ends, because the game's cursor does; nothing is written to the game's cursor. A direction already held when the bar appears waits for its release. Confirm and Back are the game's own. In Original 4:3, or where the redesign does not fit, the directions are the game's as before.

**Four items each.** A character's Tool list grows to four rows (tool, two carried items, weapon), so five full lists need 282 rows. Where the full list does not fit the room given, everyone except the active character folds to one row: the name, then the first item right-aligned and a grey "+n" for the rest. That needs at most 122 rows. Where even that does not fit, the active character folds too (88 rows). The rule applies in the field as well, where it lets the map panel fit under Tool.

The palette comes from the game's: blue band NES `$02`, the tag `$06`, names `$21`. The mockup's own colours were placeholders. Its icons were simplified to solid monochrome shapes at the owner's request.

## Scene table

`frontend/layout/scenes.c` classifies scenes from named state (`symbols/README.md`). Each classified scene lists its elements with an anchor, a margin and a scale:

| Scene | State | Elements |
| --- | --- | --- |
| field | game mode 2 | Life: left edge of the safe area, level with the playfield's top, 8 px margin. Tool: right edge, level with the top. Control hints: under Life, level with the playfield's bottom (only where it clears Life). Map (when on): right edge at the window's foot, under Tool, in the height left (only from 64 px) |
| field-window | game mode 4 with a window, or text waiting for input | same |
| battle | game mode 10 | Where it fits: the battle screen above (Life and Tool raised beside the centre window). Otherwise Life: left edge of the safe area, level with the battle windows' top (row 144), 8 px margin. Tool: right edge, same row, down to the foot. No control hints. The corridor widens (above) |
| unclassified | everything else (title, narration, cutscenes, game mode 7) | none: the plain centred composition |

The browser also showed panels in game mode 7. That has no native evidence yet, so it stays unclassified until it is checked.

Sweet Home draws all of its own interface (command lists, dialogue, Life, Items, combat) as overlays that overwrite room tiles. Following AGENTS.md's classification, none of it is "dedicated-region UI": it all stays attached to the playfield and scales with it. The relocatable elements are the front end's own panels.

## Party panels

Life and Tool are drawn in the game's window style, with the font from the player's ROM, on their own canvas at the UI scale (the world scale, or one step larger with UI scale Large, where that fits).

- **Life:** each character's name (the game's name tiles), current/maximum HP, and a bar that is green, yellow below half and red below a quarter. The active character is shown in light blue.
- **Tool:** each character's carried items and equipped weapon (orange), drawn with the item-name tiles from the ROM's own dictionary, found through the game's pointer table by item id (bank $0C `$8380`, read at `$0F:C4EE`).
- The data is read from cartridge RAM at the frame boundary: names `$6128`, HP `$6194`/`$619E`, items `$6255`, active `$6179`. Nothing is written.

## Control hints

A third panel, **Controls**, lists the field's shortcuts for the last device used: Items, Look, Invite, Switch (hold: wheel) and Menu. On the keyboard the Life panel also shows each character's 1–5 key. Turn both off with Settings, Access, Control hints. The panels are 152 UI pixels wide.

## Tool icons

These are ported from the browser's `nameIcons`. An icon for each character's signature tool (our own 10×10 art from `player/input.mjs`) sits beside the character's name wherever the game prints it in a window: Life, the Party list, dialogue titles and combat lists. The rules are the browser's: a scanline-accurate read of the visible nametable, the same window exclusions, and never over a live cursor. The icons also appear in the panels. They draw into the picture, so turn them off, together with prompts, for the untouched original.

## Verification

`sweet-home-layout-test` (`core/native/layout_test.c`): 938 checks pass on Zig builds of both game versions (921 also on MSVC before the late-rows check) (the battle's opening, the room-change skip, the font, the battle corridor, the battle screen, Wide rooms and the inventory came after the first 769; the dither's checks went with it). Wide rooms: the hall drawn from the ROM matches the game's picture at its camera (97% of pixels or more, the rest sprites), the game's picture appears unmodified at its offset at 16:9, 21:9 and 32:9 with the room beside it, every frame of a walk left, right, down and up draws the room with the leader in the middle (or the game's picture at an edge of the frame), the command window opens centred, Off keeps the picture centred, and the machine's state is unchanged. Lighting (`docs/frontend.md`): it shades the hall without touching the machine; the ten fresco rooms share the cozy look and every other real room the cold one; the fresco room `$1A`, reached by Teleport, keeps more of its light than the hall; room `$01` is found dark and left as the game draws it without the candle; with the candle a lit circle surrounds the party and the rest is black. It covers eight scenes:
- title and opening narration (unclassified)
- foyer and the scrolled main hall (field)
- command list, Look text and the Life window (field-window)
- a battle, built the way `tests/core.mjs` builds one

For each scene it checks:
- the classification
- Original at 4:3 and 16:9: the raw picture on black, no panels
- Wide at 4:3, 16:9, 21:9 and 32:9, with both UI scales, and Full width at 32:9: no stretch or crop, the centre unmodified and black sides outside the panels, both panels inside the safe area and clear of the playfield at their anchors, the UI scale rule, the safe area 16:9 or the full frame, and no panels in unclassified scenes
- in the battle with the corridor layout instead: the rows above the corridor, the windows below it and the corridor's middle are the game's own pixels; the walls reach both window edges; the walls moved out and the dark gap widened; the sides take the backdrop colour; Life and Tool sit beside the battle windows; no shortcut hints
- in the battle screen: used exactly where it fits; the rows above the corridor and its middle are the game's pixels; the walls moved out and fade to black at both edges; the centre window is under the corridor and centred, with the corridor and window centred together; the game's windows are hidden; Life and Tool raised beside the centre window; no hints
- in the battle: the enemy's name, the log's first entry (the enemy's name and "!!"), Right stepping the game's cursor from Attack to Run and stopping there, Left stepping back, Right unchanged in Original 4:3; captures of the Tool list and an attack message
- tool icons in the Life list and none in the bare field

Toggling every layout setting during a 240-frame run changes no frame's memory hash, and compositions are deterministic. The 106 captures' hashes are in `tests/fixtures/layout-captures.txt` (`layout-captures-original.txt` for the original cartridge). Both compilers produce identical hashes.

The map panel is checked in `sweet-home-frontend-test` (`map.md`): off by default, under Tool and inside the safe area at 16:9, 21:9 and 32:9, and at 21:9 with the full-width safe area and four items in every hand, under the folded Tool; none in Original 4:3.

The battle screen was also checked in real windows at 1600×900 and 3440×1440 (`SH_DEBUG_SHOT`): a quick load into a battle, the message on screen seeded into the log, then Confirm bringing up the bar on Attack.

A real 1600×900 window was driven by an in-game key script (`SH_DEBUG_KEYS`, below) and captured with the renderer's own pixels (`SH_DEBUG_SHOT`). It showed the fill, the panels at 2×, the menu over the wide layout, and the quick load. This run found a host bug, now fixed: a misplaced texture release left the fill and panels drawn from freed textures after the menu opened.

### Developer aids

With `SH_DEBUG_SHOT` set to a folder, F12 saves what the renderer drew as `shot-N.bmp` and logs the layout. `SH_DEBUG_KEYS="ms:scancode,..."` (only together with `SH_DEBUG_SHOT`) presses keys at those times without the OS. These aids are for testing; players never set them.

## Not verified

- Battles against other enemies (bosses, other backdrops: the guard keeps black sides on a frame that does not fit, but a different corridor shape would be widened at the wrong columns), game mode 7, the ending, and rooms other than the foyer and the main hall. The battle screen was seen against the Wisp and, on the original cartridge, the Evil Doll.
- In the battle screen: choosing a target after a Tool item, victory, defeat, boss and Run messages, a party at four items in battle, and Left/Right pressed in a real window (the debug key script taps too briefly for held directions; the tests drive it).
- A full-width safe area at 720 pixels with Large UI leaves the corridor layout's Tool panel shorter than even the folded list; the rest is cut off.
- Wide on real 21:9 and 32:9 monitors, and fullscreen at sizes other than the owner's 3440×1440 (where a fullscreen run started, but the captures came before the texture fix).
- Readability of the panels at TV distance.
- Authored side content (Phase 7).
