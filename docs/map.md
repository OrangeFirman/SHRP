# Explored-rooms map

A map in the style of the classic survival-horror pause map: only rooms the party has entered are drawn, and the room you are in is highlighted. There is no minimap while playing unless you turn on the Wide panel. Owner request, December 3, 2026. Research: `symbols/rooms.md`. Code: `frontend/map.c`.

## Owner decisions (December 3, 2026)

- The map opens from the gamepad's View/Share/Minus button (keyboard T), over the frozen game, like the in-game menu. That button paused the game before; the map freezes it the same way, so it replaces plain pause.
- In Wide mode, a small panel shows the current floor around the current room. It is optional, off by default, and set in Settings, Display, Map panel.
- Teammates are shown: a marker for each living character in the room they are in.
- Locked doors are marked.

## Owner decisions (December 5, 2026): the connected map

- The rooms of each page are arranged so that linked doors face each other, with a drawn corridor between them, as a survival-horror pause map draws a house. The game has no corridors: its doors are portals. The corridors are there so a player can see where each door leads and plan a route.
- Room shapes are the walkable floor read from the player's ROM, so the large areas (the main hall, the courtyard) show as their real corridor networks with rooms off them. The owner chose this over solid room blocks after comparing both.
- Doors are bars on the wall, coloured by state, as in a survival-horror map, not squares.
- No room colouring for items left behind: a weapon that cannot be carried along would keep its room marked for ever.

## What the map shows

- **Pages.** One page per area: 1st Floor, 2nd Floor, Courtyard, East Wing, Basement, Dungeon, Lake, Mamiya's Domain. The map opens on the current room's page. LB/RB (keyboard Z/C) switch between the pages that have an explored room; pages with none are skipped.
- **Rooms.** Explored rooms in grey with a light outline, in the shape of their walkable floor. The current room is blue and blinks on the full map. Each page is fitted to its explored rooms at up to 6 pixels per 16-pixel tile (a one-screen room is 96 pixels wide). When the explored part of a page is larger than the window even at 2 pixels per tile, the D-pad or stick scrolls it and Y (keyboard R) centres it again.
- **Doors.** A bar on the wall where the door is: yellow open (the game's tile type 12 or 16), red locked (17–23), cyan for stairs and doors to another page. A staircase standing in the open floor is a square. A door whose tile is a wall now (a hidden passage not yet opened, rubble, a sealed door) is not drawn, so the map never gives away a secret. The state is read live from the game's switch flags, so a door shows unlocked as soon as the game unlocks it.
- **Corridors.** A grey path from door to door, drawn whole once both rooms are explored. From an explored room to one not yet entered, only a two-tile stub shows that the door leads somewhere. Doors that do not lead back (falls and traps) have no corridor. A corridor whose door is hidden is not drawn.
- **Teammates.** A square in each character's tool colour, with a white ring for the active character, on the tile the character stands on. In the room on screen that is the live object table (`$0451`/`$046C`, `$04A2`/`$04BD` + id); in any other room it is the game's own position record (`$69CA`/`$6A38`, `$6AA6`/`$6B14` + id), which the door routine (`$A76E`) and the party switch fill from the live table, so a group left by a door shows by that door (December 5, 2026, after a player saw it at the room's centre). Markers are not shifted apart: the active character is drawn last, on top of a follower one step behind (before, the side-by-side rule could push a follower onto the leader's spot while walking). Only a position outside the room falls back to the room's centre, side by side. Defeated characters are not shown. A legend under the map names the characters on that page.
- **Key.** "Door", "Locked", "Stairs", "You".
- **Wide panel.** The current room's page at 3 pixels per tile, in the game's window style with the page name as its title. The current room is blue and steady there: the panel only ever centres on it, so the blink said nothing (owner request, December 6, 2026). A room that fits is centred; a larger one (the 1st floor hall, the East Wing) follows the active character and stops at the edge of the explored floor (December 5, 2026, after a player saw the panel stay on the middle of those rooms with the party out of view). The full map, when it must scroll, also opens on the active character. It is anchored to the right edge at the window's foot, under Tool, and takes the height left there, at most 104 UI pixels. Where less than 64 are left (Tool grows with the items carried, and a full-width safe area on a 21:9 or wider window makes UI pixels larger), it moves under Life at the left foot and the Controls hints give way to it: the player turned the map on, and the hints are on by default (December 5, 2026, after a player found no map at 21:9 with the full-width safe area). Where neither column has 64, it gives way.

## Rules

- Presentation only, like the wide layout. Opening, closing, scrolling and switching pages never run a frame or change game state; the tests check the memory hash.
- The door lists and door tiles are read from the player's ROM at startup, like the font: the door table at `0D:$ACDD`, and for each door its metatile through `$EED5`. The release ships addresses and our own layout data, never game bytes (`tests/shipped_scan.py`).
- Each room's shape is computed at startup from the player's ROM (`room_floor`): every 16-pixel tile whose type (`$EEB0`'s table) is not wall, 4-connected to one of the room's door tiles, with holes that the outside cannot reach filled in. The room's size is the byte at bank 2 `$8002` + room (screens across and down, less one).
- The floor plan is our own data in `frontend/map/rooms.inc`, compiled into the front end, because the game has no global coordinates (`symbols/rooms.md`). For each room it gives its page and the tile where its own (0,0) sits on the page; for each door its outward side and the tiles from the door to its exit; for each corridor its corner tiles. It holds no shapes and no game bytes.
- `tools/map_layout.py` writes the file from the player's PRG. For each page it places the rooms one at a time, most connected first, at the free spot whose routed corridors to the rooms already placed are shortest, with linked doors facing each other and two empty tiles around every room; corridors are routed on the tile grid around the rooms, a turn costing three tiles and a tile beside a room or another corridor one more. It tries 24 orders and keeps the one with the shortest corridors and smallest page. The result is deterministic. `python tools/map_layout.py preview` also draws each page to `build/maps/`.
- The first version (0.2.0) took its room positions and outlines from StarFighters76's Sweet Home area maps on GameFAQs, and still owes them the page grouping of rooms into areas. Since the connected map, nothing is taken from their maps, and they are not needed to build.
- A room not in the layout is never drawn. Room `$36` is not placed: no door leads to it.

## The visited record

The game keeps no record of visited rooms (`symbols/rooms.md`), so the front end keeps one: a bit for each of the 96 room slots, set when the active character's room is the room on screen in game mode 2 or 4.

It follows the game's own save. The game's Save command copies cartridge RAM `$6100–$6FFF` to `$7100–$7FFF`; Continue copies it back; a new game rewrites the save area and loads it. After every frame the front end compares the two areas' rooms, active character, HP and switch flags, and keeps two records, the current one and the one at the game's last save:

| At the frame boundary | Meaning | Record |
| --- | --- | --- |
| The save area changed; the working state did not; they agree | The game saved | saved = current |
| Both changed and now agree | A new game | both cleared |
| The working state changed to agree with an unchanged save area | Continue | current = saved |

So Continue after a game over or a restart shows the map as it was at the save, and a new game starts with an empty map.

- **Beside the battery save.** `battery/<hash>.map` in the data folder: "SHMAP1", then both records. Written atomically with the battery save, every 30 frames when it changed, and when the menu or the map opens. A write failure shows a notice.
- **Save-state slots.** The slot's metadata file carries both records (`SHMETA2`). Loading the slot restores them, so loading an earlier state never shows rooms reached later. The machine state's format is unchanged, so earlier states still load. A slot from before the map (`SHMETA1`) loads with the rooms the characters are in.

Limitation: when Continue loads a save whose rooms, HP and flags equal the current working state exactly, no change is visible and the current record stays. This needs a reload right after saving, before anything else changes.

## Tests

`sweet-home-frontend-test` (`core/native/frontend_test.c`, "The explored-rooms map"), on the Zig and MSVC builds:

- the layout: 77 rooms placed once, each with a floor; every door's exit at the floor's edge; every corridor joins the two exits in straight runs and crosses no room; room `$36` not placed
- door states: open, locked, unlocked by its flag, a door that becomes a wall, a wall tile in the door list
- the record: the foyer after a frame, the game's save, rooms after it, Continue back to the save, a new game clearing both
- the screen: T and View open it, no frame runs and the memory hash is unchanged, it opens on the current floor, RB/LB and Z/C switch floors (and stay with one), T, View and B close it, Start and Escape go on to the menu
- slots: the record round trip, a `SHMETA1` slot keeping its preview and starting from the characters' rooms
- the record survives a restart
- teammate positions: the live table in the room on screen, the game's position record elsewhere, a guess outside the room, none for the dead
- the Wide panel's centre: a room that fits stays centred, a larger one follows the character and stops at the floor's edge on every side
- the Wide panel: off by default, under Tool and inside the safe area at 16:9, 21:9 and 32:9 (16:9 and full width), under Life with no hints at 21:9 full width with full hands, shown at 16:9 with full hands, none in Original 4:3
- 11 captures in `tests/fixtures/menu-captures.txt`: the map at 4:3, 16:9 and 21:9, PlayStation and keyboard glyphs, a second floor, the panel at four widths, and under Life at 21:9 full width

In a real window (December 5, 2026, 1600×900, keyboard through `SH_DEBUG_KEYS`): T opens the connected map over the frozen game and closes it, and the Wide map panel sits under Tool. Not yet checked by hand: the map with a controller, and a long route through several floors with real locked doors opening.
