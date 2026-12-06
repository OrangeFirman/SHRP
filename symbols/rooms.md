# Rooms and doors

Research for the explored-rooms map (`docs/map.md`). Addresses refer to the English PRG in the manifest. Found by disassembly (`tools/disasm.py`) on December 3, 2026. Each item below says whether it has been traced in play or only read in the code.

## Room numbers

- `$004B` is the room the screen shows. `$61FD+i` is the room each character is in (`symbols/README.md`).
- Room numbers index the door table below. It has 96 slots, `$00`–`$5F`. 78 are real rooms: `$00`–`$4E` without `$26` and `$4A`, plus `$55`. The other 18 are placeholders, each with one door at (80,400) leading to door 0 of room `$00`.
- Coordinates are local to each room, in pixels, stored as `(low & $F0) | high` (16-pixel tiles). A door's position in one room and its destination's position in the next room are unrelated. So the game has no global floor plan: the map's layout has to be authored.

## Game modes that change rooms

Game mode table at `$CE62` (`$51`), read in the code only:

| Mode | Handler | Use |
| --- | --- | --- |
| 3 | `$D102` | Load an area. `$4A` is the area (`$00`–`$2F`; `$30` and above are stored in `$610F` and load area `$0F`). `$D18C` clears `$6080`–`$60FF` and sets `$4B` from the table that bank 1's `$8000` points to, indexed by `$4A`. The area also picks the music (`$D124`–`$D13A`). |
| 5 | `$DD96` | Door transition. Step 1 calls `0D:$A50B` → `$A8E5`. Confirm speeds it up (owner request, Phase 5). |

`0E:$89CA` (a room object's state handler) and `0E:$B4E5` enter mode 5. `0E:$89CA` plays sound `$2E` and skips the transition when `$6148` is set. Door objects and that flag are not traced yet.

## The door transition, `0D:$A8E5`

1. `$A747` stores the objects of the current room.
2. `$A97E` points `$17`/`$18` at the current room's door list. The pointer table is at `0D:$ACDD`, one word per room.
3. The routine walks the list in 4-byte steps until an entry's X and Y match the leader's tile (`$0451`/`$046C`, `$04A2`/`$04BD`). The list has no terminator, so the leader must be standing on a door.
4. Entry bytes: X, Y, destination door index, destination room. The routine writes the destination room to `$61FD,X`. It places the leader at the destination door's tile in the new room, at offset +8 on both axes.
5. It increments `$658A,X` and moves the leader's followers (`$616A`, `$616F`, `$6174` through `$FB02`/`$FB1B`).

The Teleport cheat (`core/hooks/cheats.inc`) uses this routine: the read policy sees RAM reads only, not the ROM list, so it moves `$17`/`$18` to RAM at the first comparison and answers the rest. Traced in play, December 5, 2026: every real room is reached, and the placeholders (`$4F`–`$5F` but `$55`) land in garbled scenes, so the front end does not offer them.

`tools/rooms.py` prints every room's doors from the player's PRG. `tools/rooms.py check` lists 25 doors whose destination does not lead back:

- the 18 placeholders
- `$05`.1, `$3A`.0 and `$4C`.1 to `$00`.0
- `$3D`.3 and `$3D`.4 to `$00`.0
- `$11`.3, a second tile beside `$11`.2
- `$36`.0, from a room that no door leads to

Several of these may be drops or one-way passages. That isn't checked in play yet.

## Room size

`$E885` (field rebuild, read in the code) reads one byte per room through the pointer at bank 2's `$8002` (`$81F0`), indexed by `$4B`. The high nibble + 1 is the width and the low nibble + 1 the height, in screens. They are stored in `$45`/`$46` and bound the camera (`$E8F3`). Room `$00` is 3×3 screens, room `$19` 3×5, and most side rooms 1×1. Every placement below agrees with these sizes.

## Floor plan

The game has none: its doors are portals. Since December 5, 2026 the map's layout (`frontend/map/rooms.inc`) is our own, written by `tools/map_layout.py` from the player's PRG (`docs/map.md`):

- **Room shapes** are not stored. A room's shape is its walkable floor: every 16-pixel tile within the room's size (above) whose type is not 1 (wall), 4-connected to a door tile, with enclosed holes filled. Type 0 is plain floor; furniture, rubble and stairs have their own types and count as floor. Big areas such as `$00` (3×3 screens) are networks of one-tile corridors with doors along them.
- **Door sides.** A door tile has one walkable neighbour; its outward side is the opposite one. A door with none or several (a staircase in the open floor: `$31`'s four stair tiles, `$2B`–`$2E`) takes the nearest edge of the floor and is drawn as a square.
- **Links.** A door leads back when the destination's door lists this door (`tools/rooms.py check`). Only those become corridors, and only within a page; the others are falls, traps or walls (above and below).
- **Pages.** Rooms are grouped into eight areas as in the first map: 1st Floor, 2nd Floor, Courtyard, East Wing, Basement, Dungeon, Lake and Mamiya's Domain.
- `$36` is not placed: no door leads to it.

Before December 5, 2026 (0.2.0 to 0.3.1) the positions and outlines followed StarFighters76's eight area maps on GameFAQs, aligned by the door squares drawn on them.

## Door tiles and locks

Read in the code on December 3, 2026, and checked against every door in the door table (`tools/rooms.py tiles`).

- `$EEB0` gives the tile type under a point. It reads the room's screen list (bank 2, `$8000` → per-room table, indexed by `$4B`), the screen's 8×8 grid of 32-pixel blocks (banks 0/1), the block's four 16-pixel metatiles (bank 3, `$8004` → per-room table, 6 bytes a block: four low bytes, then two bytes of high nibbles), and the metatile's attribute (bank 3, `$8000`, 2 bytes each; the second byte AND `$3F` is the type). `$8010` in bank 2 is a multiplication table: entry `(width-1)*16 + row` is `row × width`.
- **Switchable metatiles.** `$F038`: a metatile from `$440` up has a flag bit, byte `$62C2 + (m-$440)/8`, bit `(m-$440)&7` (masks at `$C000`). When the bit is set the game uses metatile `m+$1C0` instead. `$EF85` sets a bit and `$EFB3` clears one. The flags are in cartridge RAM, so the battery save and save states already carry them.
- **Tile types at doors.** `0E:$86FD` dispatches on the leader's tile type through the table at `$8705`. Type 16 is a door: object state 1, then the opening animation and mode 5. Type 12 is stairs or an opening: state 3 (`$881A`), mode 5 at once. Types 17–23 are locked doors: `$8779` blocks the step. Every locked door is a switchable metatile whose alternate is type 16, so its flag means unlocked.
- Exceptions found by the tool: `$02`.10 is a wall (type 0) whose alternate is stairs, a hidden passage. `$15`.10 (type 8) and four type-1 tiles (`$30`.1, `$32`.0, `$33`.2, `$37`.1) become doors. `$3D`.3 and `$3D`.4 are locked doors whose alternate is a wall. `$05`.1, `$36`.0, `$3A`.0 and `$4C`.1 are plain walls (type 1) and never open; with `$3D`.3/.4 they are the doors `tools/rooms.py check` reports as not leading back.

So the map can read every door's state from the ROM and `$62C2+` at any time, in any visited room: open (12 or 16), locked (17–23) or not a door now (anything else, drawn as wall).

## The game's own save

Traced on December 3, 2026 (new game from power-on) and read in the code:

- `00:$BD4F` (vector `$BB0F`, called through `$CE21`) copies 15 pages. X=0 copies `$7100–$7FFF` to `$6100–$6FFF` (load); X=3 copies `$6100–$6FFF` to `$7100–$7FFF` (save). The table is at `$BD72`.
- `$DA9A`, the command menu's save: sets `$617B`, copies with X=3, then stores a checksum (`$CCB3`) in `$7FFE/$7FFF`.
- `$DAEB` reloads the save (X=0) and returns to game mode 0.
- A new game (`0D:$A5CD`) first writes the starting state into the save area (`$71FD` = `$55` …), then loads it. Starting a new game replaces the save.

## Visited rooms

The game keeps no record. The transition only counts steps per character (`$658A,X`, cleared at `$A75C`). The bitfield the transition's follow-up touches (`$6312`, `0D:$A9BF`) is indexed by an object's facing, not by room. So the front end keeps its own record (`docs/map.md`).
