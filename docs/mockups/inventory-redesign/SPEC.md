# Inventory (Item command) redesign (Wide): mockup spec

Owner request, December 6, 2026: the Item command's five windows are the last vanilla UI left, and they lack modern UI/UX.

Mockups, each at 3x (`-1080p.png`) and native UI pixels (`-1x.png`), in a 640x360 frame like the battle spec:

- `inventory-browse`: five in the group, the cursor on Kazuo's lit Wax Candle
- `inventory-give`: Asuka giving her Shiv to Taro, whose Club comes back to her
- `inventory-compact`: a group of three with the action popover open on Taro's Shovel

`src/build_mockup.py` draws all three (`python3 build_mockup.py` from `src/`). It reuses the Clear font, the tool icons and the window tiles from the battle mockup. The category icons, the swap glyph and the button discs are new drawings in that script. `src/field.png` is a game frame used as the backdrop: keep it out of release packages.

## What changes

1. **One panel replaces the five Item windows and the Use/Move window.** The game's windows still open and run (with the five-window hook in `symbols/routines.md`, "Item with five"), but they are not shown. The front end draws the panel from game state, as AGENTS.md's remaster stretch goal describes. The game's item logic is untouched.
2. **Everything else steps back.** While Items is open, the Life, Tool and Controls panels fade out (the column headers repeat Life and Tool, and the hint bar replaces Controls). The frozen field is dimmed to 35% and half desaturated. Fades last at most 150 ms.
3. **New information the vanilla windows never showed:**
   - **Empty slots are drawn**, so the player sees who has room before picking something up. Vanilla printed nothing.
   - **HP under each name**, so it's obvious who needs the Tonic or the kit without closing the menu.
   - **A detail pane** for the focused item: icon, long name, owner and slot, a two-line description, and its effect state.
   - **An "In use" pip** (warm, top right of the cell) on the item behind a character's active effect `$627D+i`. Today that's the lit Wax Candle, which is otherwise invisible in the menu.
   - **A "new" pip** (blue) on items that weren't in that slot when Items was last closed. It clears when the cell is focused. Front-end memory only, never saved into the game's save.
4. **Give shows its result before it happens.** Valid target slots get a blue outline, invalid ones dim to 35%, and both cells preview the swap: the target shows the incoming item with a swap glyph, the source shows (ghosted, dashed outline) what will come back. Vanilla Move gave no preview and no hint about the weapon-slot rule.
5. **Button hints** at the bottom show only what's available now, from the last-used device's glyphs (`draw.c`), as the in-game menu does. Unavailable actions show in 0x00 grey.

## Geometry (640x360)

Panel width is `max(n*80 + (n-1)*4 + 32, 352)` for `n` group members, height 216, centred in the frame.

| n | Panel | Grid width |
|---|---|---|
| 5 | x 96, y 72, 448x216 | 416 |
| 4 | x 138, y 72, 364x216 | 332 |
| 3 | x 144, y 72, 352x216 | 248 |
| 1–2 | x 144, y 72, 352x216 | 80 / 164 |

The grid is centred in the panel. Columns are 80 wide with 4 px gaps, in the game's window order: the leader, then places 1 to 4. Relative to the panel's top-left:

- **Title:** "Items" on the top border, as the other panels.
- **Header** per column: tool icon (10x10) at (col+1, y+13), name at col+14, y+14, in 0x21 for the active character (`$6179`) and 0x30 for the rest. A 1 px underline in 0x30 under the focused column's name (0x21 under the target's name while giving). HP bar at y+26, full column width, 3 px, on 0x2d (approx.), colours as the battle spec.
- **Grid** top at y+34. Cells are 80x20. Row tops at +0 (tool), +26 and +49 (carried), +75 (weapon): a 6 px gap separates the three groups, which replaces vanilla's dashed lines.
- **Cell contents:** icon at (+4, +5), short name at (+18, +7), the item's symbol tile (if any) right after the name, a 3x3 pip at (+74, +3).
- **Divider** at grid bottom + 10 (y+139): $FC row with $FD stubs, as the battle centre window. Over it on black from x+12: the item's icon at (x+16, y+138) and its long name at x+30.
- **Owner line** at y+152 in 0x00: "Kazuo - carried" / "Taro - weapon slot" / "Asuka - signature tool". A right-aligned tag at x+w-16: "In use" (0x27) or "Swap" (0x30).
- **Description** at y+165, two lines, 11 px pitch, wrapped at `(w-32)/8` characters (52 at n=5), in 0x10.
- **Hints** baseline at y+h-22, centred, 16 px between hints. Disc glyph 11x11, label 4 px after it.
- **Action popover:** 72 wide, starting at the focused cell's right edge, top at cell top - 4, rows at 12 px pitch from +10. The focused row gets the focus fill (x+5, ry-2, w-10, 11) and the G_RIGHT cursor at x+7. Label at x+18. It may cover the neighbouring column.

## Cell states

| State | Outline | Fill | Contents |
|---|---|---|---|
| Filled | 1 px, 0x2d-ish dark grey | none | icon, name 0x30 (tool row 0x10) |
| Empty | 1 px dotted, darker grey | none | "empty" in 0x00. The weapon row adds a 30% weapon icon |
| Focus | 1 px 0x30 | focus blue 0x02 | icon, name 0x30 |
| Give: valid target | 1 px 0x21 | none | as filled. "empty" turns 0x21 |
| Give: chosen target | 1 px 0x30 | 0x02 | the *incoming* item, plus the swap glyph at (+69, +6) if occupied |
| Give: source | 1 px dashed 0x30 | none | what comes back, at 45%. "empty" if nothing does |
| Give: invalid | as filled/empty | none | everything at 35% |

## Data (all from state the front end already reads)

- **Slots:** `$6255+i` tool, `$625A+i` and `$625F+i` carried, `$6264+i` weapon. Zero is empty.
- **Short names:** `fe_item_name()` / `draw_item()` in `frontend/wide.c`, from the player's ROM. These print the game's tiles, symbols included ($F1–$F3, $F5, $F6, $CC). The mockup's symbol is a stand-in drawing. Unnamed IDs fall back to `$XX`, as now.
- **Group and order:** `$616A`/`$616F`/`$6174`, plus the places-3–4 record from the five-member hook.
- **HP:** `$6194+i`/`$6199+i` and `$619E+i`/`$61A3+i` (stored minus one). **Names:** `$6128+6*i`. **Active:** `$6179`. **Effect:** `$627D+i`.
- **New, front-end only:** a table of item IDs and long names, descriptions and categories (`weapon`, `medicine`, `object`, `paper`, `light`; tools keep their icons). It's our own writing, so it ships. Any field left empty falls back: no long name means the short name, no description means a blank pane body, and no category means no icon.

## Behaviour

- **Navigation is the game's own.** The game's cursor is already this grid: four rows per window, with Left/Right jumping four rows (`0A:$BAF7`). So take approach (a) from the battle spec: pass D-pad input to the game's cursor and *read* the focus back. Don't invent a second cursor. Wrap and repeat behave as the game's do.
- **Confirm** opens the game's action window. The popover mirrors its rows. **X** and **Y** are shortcuts to its Give and Drop rows.
- **Give** follows the game's Move: the overlay reads the target cursor and draws the give states. Valid targets come from the rule in `symbols/README.md`: weapons (`$34` and up) go to weapon slots only, and carried items go to carried slots.
- **Drop** gets a two-choice confirmation with focus on Cancel (AGENTS.md's rule for destructive actions). It's not in the mockup. Draw it as a popover over the cell.
- **Reopening** puts focus back on the last slot if its owner is still in the group, otherwise on the leader's first carried slot.
- **Classic preset / 4:3** keep the game's own windows. The overlay belongs to Modern. Give it its own row (Display, "Item menu: Modern / Classic") so it can be switched off if something reads wrong.
- **Presentation only:** memory hashes over a scripted Use, Give and Drop must match with the overlay on and off.

## Must trace before building (the main risk)

`symbols/routines.md` says that using, giving and dropping inside the Item window haven't been traced yet. Before any of the above:

1. The cursor's RAM: the focused window (`$56`?) and row, in the browse and the target phases.
2. The action window's rows. The mockup assumes **Use / Give / Drop** (routines.md names all three). If the game's labels or order differ, the popover copies the game's.
3. **Whether Move swaps into an occupied slot or refuses.** If it refuses, show occupied targets as invalid and drop the swap preview.
4. **Whether signature tools can be given or dropped.** The mockup assumes not: on a tool, Give and Drop show in 0x00 and the hint discs dim. Correct this if the game allows it.
5. Which prompts the game opens after Use (a target pick for the kit or the Tonic, say). Those stay the game's windows for now, and they need their own pass.

## Out of scope

- The scripted "use an item here" prompt (`01:$9F88`, windows `$10`–`$12`). It could reuse this grid with the carried rows only, in a second pass.
- The battle's Tool list (covered by the battle redesign).

## Placeholders

- **Long names and descriptions are invented,** except the Wax Candle's description, which comes from the Lighting notes (`docs/frontend.md`) and `$627D`. The owner writes the real table. "First-aid kit" and "Master key" are guesses too.
- **The category icons** are drafts at the same size and key as the tool icons. The item-to-category mapping is a guess for the items shown.
- **Colours** marked approx. are guesses at palette entries, as in the battle spec. Use `fe_color()` with the indices.
- **The party** (HP, items, the new and in-use pips) is invented to show every state at once.
