# Battle screen redesign (Wide): mockup spec

Owner request, December 5, 2026. Mockup: `battle-redesign-1080p.png` (3x) and `battle-redesign-1x.png` (native UI pixels). All coordinates below are UI pixels in a 640x360 frame (1920x1080 at 3x). Scale them with the frame the same way the current panels scale.

The mockup reuses the corridor from a real capture, the Clear font (`frontend/font.c`), the tool icons (`frontend/wide.c`) and the window tiles ($FB/$FC/$FD). The action icons are new drawings, defined in `src/build_mockup.py` (`ACTION_ICONS`).

## What changes from the current battle layout

1. **The game's two battle windows are replaced.** The command window ("Taro / Attack Tool Call Pray Run") and the HP window to its right are hidden. The HP window repeats the Life panel, so it goes. Commands and messages move into one new centre window: battle log on top, an action bar below.
2. **The battle is one centred block.** View (112 rows) + 8 px gap + centre window (132) = 252 rows, centred vertically, so the margins above and below match (54 px at 360). In practice the picture moves up 38 px during a battle (picture y 22 instead of 60). That is new: today only the playfield's *size* is fixed between scenes, not its position. Apply the shift on the first frame the existing battle guard passes, and remove it when the guard fails. The guard already rejects mixed field/battle frames, so the jump happens behind a black or battle frame.
3. **Life and Tool are raised** so they overlap the bottom 48 rows of the wall: top = view bottom - 48 (y 118). They keep their 8 px safe-area margins. Tool keeps its existing height rule, clipped at the bottom margin.
4. **Edge fade** on the widened wall, replacing the flat wall running to the frame edge (see below).

## Geometry (640x360)

| Element | x | y | w | h |
|---|---|---|---|---|
| View (corridor) | full width | 54 | 640 | 112 |
| Life | 8 | 118 | 152 | 128 (existing formula) |
| Tool | 480 | 118 | 152 | existing formula (136 here) |
| Centre window | 168 (centred) | 174 (view bottom + 8) | 304 | 132 |

The centre window is 304 wide so it clears both panels by 8 px. Inside it, relative to its top-left:

- **Log:** 5 lines, text at x+16, first baseline y+12, 11 px pitch. That is 36 chars per line in 8 px cells. Newest line in 0x30 (white), the two before it in 0x10, the oldest in 0x00. New lines push the old ones up.
- **Divider:** $FC row at y+69, with $FD stubs on the border columns. Over it, on black from x+12: the active character's 10x10 tool icon at (x+16, y+68) and name at x+28, in 0x21.
- **Action bar:** 5 buttons, 54x38, 3 px gaps, centred, top at y+82. Icon 16x16 at (+19, +5), label centred at +26 (Clear font, 8 px cells; "Attack" is 48 px).
  - Selected: filled with the focus blue (approx. `#08108C`, nearest NES dark blue), 1 px 0x30 outline, icon at full colour, label 0x30.
  - Others: 1 px 0x00 outline, icon at about 55% brightness, label 0x10.
  - While the game is not taking a command (enemy turn, messages playing), draw every button in the unselected style.
- Bottom border at y+124.

**Tool icon is contextual:** the Tool button shows the active character's tool (Taro: camera). That needs 16x16 versions of all five tools. The mockup has the camera only.

## Party panels in battle

- Life: in battle, drop the 1-5 key glyphs (character switching does nothing there). The active row gets a focus-blue band (x+6, ry-3, w-12, 19) and the G_RIGHT cursor at x+9, and keeps the 0x21 name.
- Tool: the active character's block gets the same band (x+6, ry-2, w-12, 22). Its item text turns 0x30 instead of 0x10.
- HP bar colours are unchanged (0x2a / 0x28 / 0x16). The mockup sets Asuka to 38/100 to show the hurt colour.

## Edge fade

This applies only to view rows, on columns within `FADE` = 128 px of either frame edge (scale with the frame). With `d` = distance to the nearest edge, `t = d / FADE`, and `T` = 4x4 Bayer threshold `(B[y&3][x&3] + 0.5) / 16`:

- `t < 0.5`: draw `darker(c)` if `2t > T`, else black
- `t >= 0.5`: draw `c` if `2t - 1 > T`, else `darker(c)`

`darker` goes one step down the corridor's own colours: `#E85FFF -> #9710FF -> #5400B9 -> black`, and anything else maps to black. Map these to the NES indices the corridor actually uses rather than hard-coding RGB. Dither in picture columns so the pattern stays fixed when the frame width changes. The panels cover part of the fade. The visible part (above the panels) is the point.

## Behaviour

- Input is horizontal: Left/Right move the selection (wrapping), Confirm picks. That suits a gamepad, and the hint glyphs stay hidden as now.
- **Main risk: input mapping.** The game's cursor is a 2-column grid (Attack/Tool/Call | Pray/Run). The new bar is one row. The plan in AGENTS.md moves away from injected menu input, so decide on one of two approaches: (a) read the game's cursor from RAM and only *display* it in the bar, translating Left/Right into the game's own cursor moves, or (b) call the command routines directly, the way the field shortcuts do. Either way, the RAM addresses for the battle cursor and the active actor need finding first (`symbols/`).
- **Log text:** messages the game prints in its battle window go into the log. `font.c` already identifies the patch font's tiles in the picture, and its `single[]` table maps tiles to characters. That can turn the hidden window's text rows into strings. Append a line when a new message finishes printing.
- **Sub-menus** (Tool target choice, the Call list, item lists) are game windows that the mockup doesn't cover. They need their own pass: they could open as a list inside the log area.

## Placeholders

- "spirit flame" and all the log lines are invented. Use the patch's real battle strings.
- The colour values marked approx. are guesses at palette entries (0x00, 0x16, 0x28, 0x27, the focus blue). Use `fe_color()` with the indices given.
- `src/` holds the generator script and its inputs. `src/ds.png` is a game frame, so keep it out of release packages.
