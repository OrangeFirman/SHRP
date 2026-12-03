# Explored-rooms map

A map in the style of the classic survival-horror pause map: only rooms the party has entered are drawn, and the room you are in is highlighted. There is no minimap while playing unless you turn on the Wide panel. Owner request, December 3, 2026. Research: `symbols/rooms.md`. Code: `frontend/map.c`.

## Owner decisions (December 3, 2026)

- The map opens from the gamepad's View/Share/Minus button (keyboard T), over the frozen game, like the in-game menu. That button paused the game before; the map freezes it the same way, so it replaces plain pause.
- In Wide mode, a small panel shows the current floor around the current room. It is optional, off by default, and set in Settings, Display, Map panel.
- Teammates are shown: a marker for each living character in the room they are in.
- Locked doors are marked.

## What the map shows

- **Pages.** One page per area: 1st Floor, 2nd Floor, Courtyard, East Wing, Basement, Dungeon, Lake, Mamiya's Domain. The map opens on the current room's page. LB/RB (keyboard Z/C) switch between the pages that have an explored room; pages with none are skipped.
- **Rooms.** Explored rooms in grey with a light outline. The current room is blue and blinks. Each page is fitted to its explored rooms at up to 6 pixels per 16-pixel tile (a one-screen room is 96 pixels wide). When the explored part of a page is larger than the window even at 2 pixels per tile, the D-pad or stick scrolls it and Y (keyboard R) centres it again.
- **Doors.** White: open (the game's tile type 12 or 16). Red: locked (17–23). A door whose tile is a wall now (a hidden passage not yet opened, rubble, a sealed door) is not drawn, so the map never gives away a secret. The state is read live from the game's switch flags, so a door shows unlocked as soon as the game unlocks it.
- **Teammates.** A square in each character's tool colour, with a white ring for the active character. In the room on screen it sits at the character's position; elsewhere at the room's centre, side by side. Defeated characters are not shown. A legend under the map names the characters on that page.
- **Key and credit.** "Locked", "You", and "Map: StarFighters76".
- **Wide panel.** The current room's page at 3 pixels per tile, centred on the current room, in the game's window style with the page name as its title. It is anchored to the right edge at the window's foot, under Tool. It takes the height left under Tool, at most 104 UI pixels, and gives way when less than 64 are left (Tool grows with the items carried).

## Rules

- Presentation only, like the wide layout. Opening, closing, scrolling and switching pages never run a frame or change game state; the tests check the memory hash.
- The door lists and door tiles are read from the player's ROM at startup, like the font: the door table at `0D:$ACDD`, and for each door its metatile through `$EED5`. The release ships addresses and our own layout data, never game bytes (`tests/shipped_scan.py`).
- The floor plan is our own data in `frontend/map/rooms.inc`, compiled into the front end, because the game has no global coordinates (`symbols/rooms.md`). For each room it gives its page, where its own (0,0) sits on the page in game pixels, and its outline in 16-pixel tiles, including every door tile.
- The positions and outlines follow StarFighters76's Sweet Home area maps on GameFAQs (2023). The map screen and this file credit them. `tools/map_layout.py` regenerates the file from copies saved locally in `build/maps/`. The maps themselves are never committed or shipped.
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

- the layout: 77 rooms placed once, every door of every room inside its outline, room `$36` not placed
- door states: open, locked, unlocked by its flag, a door that becomes a wall, a wall tile in the door list
- the record: the foyer after a frame, the game's save, rooms after it, Continue back to the save, a new game clearing both
- the screen: T and View open it, no frame runs and the memory hash is unchanged, it opens on the current floor, RB/LB and Z/C switch floors (and stay with one), T, View and B close it, Start and Escape go on to the menu
- slots: the record round trip, a `SHMETA1` slot keeping its preview and starting from the characters' rooms
- the record survives a restart
- the Wide panel: off by default, under Tool and inside the safe area at 16:9, 21:9 and 32:9 (16:9 and full width), none in Original 4:3
- 10 captures in `tests/fixtures/menu-captures.txt`: the map at 4:3, 16:9 and 21:9, PlayStation and keyboard glyphs, a second floor, and the panel at four widths

Not yet checked by hand: the map in a real window with a controller, and a long route through several floors with real locked doors opening.
