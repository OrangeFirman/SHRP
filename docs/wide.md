# Wide display and UI layout (Phase 6)

Results from December 1, 2026. The rules are in AGENTS.md, under "Display modes", "Wide rendering contract" and "Wide UI layout". The spike is in `wide-spike.md`.

## Modes

Settings, Display:

| Row | Values | Default |
| --- | --- | --- |
| Display mode | Original 4:3, Wide | Original 4:3 |
| Safe area | 16:9, Full width | 16:9 |
| Side fill | Black, Dither | Black |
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

## Side fill

The sides are black by default. The owner chose this on December 1, 2026, after seeing the blurred extension of the picture's edges, which is now gone. It replaces AGENTS.md's earlier "no plain black bars" rule. **Dither** is the alternative: a static 4×4 Bayer pattern of dark-grey dots on the NES pixel grid, thinning out over 56 pixels from the playfield's edge. It never depends on the picture.

## Scene table

`frontend/layout/scenes.c` classifies scenes from named state (`symbols/README.md`). Each classified scene lists its elements with an anchor, a margin and a scale:

| Scene | State | Elements |
| --- | --- | --- |
| field | game mode 2 | Life: left edge of the safe area, level with the playfield's top, 8 px margin. Tool: right edge, level with the top. Control hints: under Life, level with the playfield's bottom (only where it clears Life). Map (when on): right edge at the window's foot, under Tool, in the height left (only from 64 px) |
| field-window | game mode 4 with a window, or text waiting for input | same |
| battle | game mode 10 | same |
| unclassified | everything else (title, narration, cutscenes, game mode 7) | none: the plain centred composition |

The browser also showed panels in game mode 7. That has no native evidence yet, so it stays unclassified until it is checked.

Sweet Home draws all of its own interface (command lists, dialogue, Life, Items, combat) as overlays that overwrite room tiles. Following AGENTS.md's classification, none of it is "dedicated-region UI": it all stays attached to the playfield and scales with it. The relocatable elements are the front end's own panels.

## Party panels

Life and Tool are drawn in the game's window style, with the font from the player's ROM, on their own canvas at the UI scale (the world scale, or one step larger with UI scale Large, where that fits).

- **Life:** each character's name (the game's name tiles), current/maximum HP, and a bar that is green, yellow below half and red below a quarter. The active character is shown in light blue.
- **Tool:** each character's carried items and equipped weapon (orange), drawn with the item-name tiles from the ROM's own dictionary (PRG `$33E49`; both Wood IDs share one entry).
- The data is read from cartridge RAM at the frame boundary: names `$6128`, HP `$6194`/`$619E`, items `$6255`, active `$6179`. Nothing is written.

## Control hints

A third panel, **Controls**, lists the field's shortcuts for the last device used: Items, Look, Invite, Switch (hold: wheel) and Menu. On the keyboard the Life panel also shows each character's 1–5 key. Turn both off with Settings, Access, Control hints. The panels are 152 UI pixels wide.

## Tool icons

These are ported from the browser's `nameIcons`. An icon for each character's signature tool (our own 10×10 art from `player/input.mjs`) sits beside the character's name wherever the game prints it in a window: Life, the Party list, dialogue titles and combat lists. The rules are the browser's: a scanline-accurate read of the visible nametable, the same window exclusions, and never over a live cursor. The icons also appear in the panels. They draw into the picture, so turn them off, together with prompts, for the untouched original.

## Verification

`sweet-home-layout-test` (`core/native/layout_test.c`): 853 checks pass on Zig and MSVC builds (the side fill and the room-change skip came after the first 769). It covers eight scenes:
- title and opening narration (unclassified)
- foyer and the scrolled main hall (field)
- command list, Look text and the Life window (field-window)
- a battle, built the way `tests/core.mjs` builds one

For each scene it checks:
- the classification
- Original at 4:3 and 16:9: the raw picture on black, no panels
- Wide at 4:3, 16:9, 21:9 and 32:9, with both UI scales, and Full width at 32:9: no stretch or crop, the centre unmodified, the fill not black where the picture's edge is not, both panels inside the safe area and clear of the playfield at their anchors, Life centred on the playfield, the UI scale rule, the safe area 16:9 or the full frame, and no panels in unclassified scenes
- tool icons in the Life list and none in the bare field

Toggling every layout setting during a 240-frame run changes no frame's memory hash, and compositions are deterministic. The 112 captures' hashes are in `tests/fixtures/layout-captures.txt`. Both compilers produce identical hashes.

The map panel is checked in `sweet-home-frontend-test` (`map.md`): off by default, under Tool and inside the safe area at 16:9, 21:9 and 32:9, none in Original 4:3.

A real 1600×900 window was driven by an in-game key script (`SH_DEBUG_KEYS`, below) and captured with the renderer's own pixels (`SH_DEBUG_SHOT`). It showed the fill, the panels at 2×, the menu over the wide layout, and the quick load. This run found a host bug, now fixed: a misplaced texture release left the fill and panels drawn from freed textures after the menu opened.

### Developer aids

With `SH_DEBUG_SHOT` set to a folder, F12 saves what the renderer drew as `shot-N.bmp` and logs the layout. `SH_DEBUG_KEYS="ms:scancode,..."` (only together with `SH_DEBUG_SHOT`) presses keys at those times without the OS. These aids are for testing; players never set them.

## Not verified

- Battles against other enemies, game mode 7, the ending, and rooms other than the foyer and the main hall.
- Wide on real 21:9 and 32:9 monitors, and fullscreen at sizes other than the owner's 3440×1440 (where a fullscreen run started, but the captures came before the texture fix).
- Readability of the panels at TV distance.
- Authored side content (Phase 7).
