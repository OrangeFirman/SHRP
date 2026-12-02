# Routine map: field commands

Phase 2 results, December 1, 2026. Addresses are in the verified English PRG (`roms/manifest.json`). `0F:` is the fixed bank at `$C000`. Other prefixes are the 16 KiB bank at `$8000`. Everything here was read from disassembly (`tools/disasm.py`) and confirmed with the instruction-exact tracer (`tools/build_trace.py`), unless marked otherwise.

The point of this map is Phase 5: shortcuts that run the game's own command code directly, instead of driving the command window with injected input.

## How the game dispatches

Every frame the main loop calls `0F:CB30`, which jumps to `0F:CDAD`. Dispatch goes through `0F:EC30`: the caller does `LDA var; JSR $EC30` and follows the call with a table of 16-bit handler addresses. `$EC30` pulls its return address off the stack, reads entry `A`, and ends with `JMP ($0019)`. `X` survives (`$1B`).

| Variable | Selects | Table | Entries (index: handler) |
| --- | --- | --- | --- |
| `$50` | top level | `0F:CDB2` | 1: `$CE5D` in game |
| `$51` | game mode | `0F:CE62` | 0 `$CEA0`, 1 `$CEA8` field rebuild, 2 `$CFF6` field, 3 `$D102`, 4 `$D2FB` command window, 5 `$DD96`, 6 `$DDDB`, 7 `$DE28`, 8 `$DEBE`, 9 `$DF7E` (seen with text running during a scripted walk; not identified), 10 `$DFD2` battle (core tests), 11 `$DFE9` |
| `$52` | command-window step | `0F:D30E` | 0 `$D318` open, 1 `$D356` choose, 2 `$D382` run, 3 `$DD1C` finish, 4 `$DD8E` return |
| `$53` | command row (in step 0, the opening sub-step) | `0F:D38C` | 0 `$D941` Party, 1 `$D57A` Item, 2 `$D39A`, 3 `$DB0A` Team, 4 `$D45A` Look, 5 `$DA63`, 6 `$DAB1` |
| `$54` | the command's own step | per command | Party `0F:D946`, Item `0F:D583`, Look `0F:D45F`, Team `0F:DB0F` |
| `$55` | sub-step | | cleared with `$54` when a row is chosen |

Mode 4's handler (`$D2FB`) sets `$7A=1` and `$3E=$6179` on every frame before dispatching on `$52`. Command handlers run with `X` = the active character.

`$FD49` sets `$51=A`, `$52=0` and `$53=0`. Every mode change seen goes through it.

## The field's request queue

`$62B0` (head), `$62B1` (tail), `$62B2+i` (type) and `$62BA+i` (parameter) form an 8-entry ring:

- `$EB57` queues type `A` with parameter `X`.
- `$EB71` takes one request per frame unless `$030D` is busy (type 3 ignores that). `$EBD5` stores the parameter in `$6029`, maps the type through `0F:EBF2`, and calls `$FD49`. Type 4 also increments `$53`.

| Request type | Game mode | Queued by |
| --- | --- | --- |
| 1 | 4 (command window) | Confirm held in the field, `$D06D` |
| 2 | 7 | |
| 3 | 8 | |
| 4 | 4 with `$53=1` | Back held in the field, `$D07B` |
| 5 | 6 | Start pressed in the field, `$D05F` |
| 6 | 9 | |
| 7 | 11 | |

Eight `JSR $CB57` byte sequences in banks `$02` and `$0E` probably queue requests too. They haven't been checked as code.

### Safe point

The field input handler `0F:D040`–`$D080` (mode 2) only queues a request when:

- the queue slot is empty,
- `$40` is 0,
- `$7B` is 0, or the room `$4B` is `$1C` or `$1D`.

The Confirm test is at `$D069`, the point the current shortcut code already waits for. This is the safe call point for every direct action. The game reaches it only when the active character can take a command: between tile steps, with no request pending. The probes below poked the variables at a frame boundary while the field was idle. Phase 5 should act at `$D069` itself, as the shortcut code does today.

## The common return path

Every command ends with `$52=3`:

1. `$DD1C` waits for `$88` (window) and `$C8` (text) to be zero.
2. It calls `$CF32`, which sets `$A4=$0F` and `$59=2` and runs `$E566`.
3. It calls `$DD2B`, which is game logic. For each group leader, if the active item effect `$627D+i` is no longer an item someone in the group carries (`$625A`/`$625F`), it is cleared. Then it is copied to the members.
4. It advances to step 4. `$DD8E` calls `0E:$8033` and the field resumes with `$51=2`.

A direct action must keep this path. Entering through the dispatcher does.

## Commands

The direct entry is the same for all four. At the safe point, write:

| Variable | Value |
| --- | --- |
| `$51` | 4 |
| `$52` | 2 (run) |
| `$53` | command row |
| `$54` | the command's first step |
| `$55` | 0 |
| `$88` | 0 |

The next frame runs the game's own handler as if the row had been chosen in the command window. What's skipped: drawing the command window (`$D318`), the player's choice (`$D356`), and the request queue entry, so the ring stays one slot behind the menu route.

### Party (switch character): row 0

- **Steps (`0F:D946`):**
  - 0 `$D94E` counts the unavailable characters (`$6296+i`). If four or five are unavailable it prints a message (`$F8E8` with inline arguments). Otherwise it goes to step 2.
  - 1 `$D3F9` waits for text, then sets `$52=3`.
  - 2 `$D96A` opens the Party list (`$F428`, window 4, template 6). Its rows are built by `0A:$BA90` into `$62A0+row`.
  - 3 `$D974` waits for `$88=0`. Back (`$D36F` through `$D365`) sets `$52=3` instead.
- **The switch, `$D978`–`$D9B5`:**
  1. `JSR $CD97` (`0D:$A747`) stores every character object in the current room into cartridge RAM (`$6880`, `$68EE`, `$695C`… tables, by way of `0D:$A77C`).
  2. It clears bit 4 of `$0436+i` for every character.
  3. It walks the character IDs, skipping unavailable ones and the active one, and takes entry `$89`. That ID goes in `$6179`.
  4. It sets `$620C+id=1` and bit 4 of `$0436+id`.
  5. `JSR $D9B9` fixes up the new character's group, links `$616A`/`$616F`/`$6174`, and runs `$DD11`.
  6. It sets `$51=1` and `$52=0`, then `JMP $CD8C` (`0D:$A76E`).
  - Mode 1 (`$CEA8`, `$CEB3`) then rebuilds the field around the new character over 29 frames (`$F1FA`, `$CEE3`, `0D:$A500`, `$DCEC`, `$E885`…).
- **Direct entry:** `$53=0`, `$54=3`, `$89` = the target's row among available characters other than the active one, in ID order. This is the same rule as `next_party_row()` in `core/hooks/field_input.inc`.
- **Probe:** from the foyer (frame 6590) with row 1:
  - `$D99A` wrote `$6179` 1 to 2 on the same frame, and mode 1 ran for 29 frames, exactly as on the menu route.
  - Delaying the probe 21 frames so both routes switch at frame 6612, the state 150 frames later differed only in:
    - window bookkeeping: `$89`, `$8B`/`$8C`, `$BA`–`$C2`, `$0305`–`$0307`, and the Party-list buffer `$62A0`–`$62A4`
    - the request-queue position: `$62B0`/`$62B1`/`$62BA`
    - the stack page
    - the animation phase of the room's own objects 6 and 7: timers `$05B6`/`$05B7`/`$05D1`/`$05D2`, sprite attributes in `$0200`–`$0222`, and the copies `$0D:$A77C` stored into `$6963`…, `$6CD1`…, `$6D3F`…
  - Those objects animate only in field mode (`0E:$8B83`). The command window pauses them, so the menu route froze them for 21 frames and the direct route didn't. 52 pixels differed, all on those objects.

### Item: row 1

- **Steps (`0F:D583`):** `$D593`, `$D607`, `$D64C`, `$D656`, `$D68C`, `$D8F8`… The handler returns immediately while `$B8` is nonzero. Step 0 opens the item window: `$88=5`, `$C2=7`.
- **Direct entry:** `$53=1`, `$54=0`.
- **Probe:** the item window opened on the same frame, matching the browser test's `$88=5`, `$C2=7`. Back closed it, and `$DD1C`, `$DD8E` returned to the field 18 frames later.
- Not yet traced: using, giving and dropping items inside the window. Those are the player's own choices in the native window.

### Look: row 4

- **Steps (`0F:D45F`):**
  - 0 `$D46B` calls `0D:$A527`, sets `$6C=0` and advances.
  - If `$618F+active` is set, it goes straight to `$D4FE`.
  - Otherwise `$EAD0` looks for an object in front. If one is found, its index goes in `$6029` and `$36=$05EC+i`.
  - Otherwise `$EABE` looks for a character in front.
  - Then the text starts.
  - 1 `$D3F9` waits for text, then sets `$52=3`. The steps `$D51E`, `$D52F`, `$D552` and `$D566` handle the other outcomes. Not yet traced individually.
- **Direct entry:** `$53=4`, `$54=0`.
- **Probe:** the text started on the same frame (`$C8=1`), printed, and waited at `$C9=4`. Confirm dismissed it, and the field resumed through `$DD1C`, `$DD8E`.

### Team (invite): row 3

- **Step 0, `$DB63`:**
  1. It copies `$0436`–`$043A` to `$03F0`, and clears `$6C` and `$614A`.
  2. It fails if `$618F+active` is set.
  3. `$EA09` finds the character on the tile the leader faces. It fails if there's none.
  4. A character with `$6180+id` and `$6296+id` set goes to `$DB59`.
  5. It stores the target in `$6029`, and turns the target to face the leader (`$055F`/`$0595`).
  6. If the target hasn't joined the party (`$6296+id`), it takes the recruitment path `$DBC1`: story state `$061C`, `$0637`, `$6296`, `$629B`.
  7. Otherwise it refuses (`$DBEB`) when the two groups would exceed three.
  8. Otherwise `$DBF5` joins them. It writes the leader's count `$616A+leader` and sets `$616A+target=$FF`, `$616F+target=leader` and `$6174`. Then it sets `$54=1`, runs `$DD11` and jumps to `$DCD4`.
- **Remaining steps (`0F:DB0F`):**
  - 1–3 (`$DB1D`, `$DB2C`, `$DB35`) show two informational pages.
  - 4 `$DB42` sets `$52=3`.
  - Failures use steps 5 and 6 (`$DB4C`) with a message.
- **The point faced, `$EE48`:** the leader's 16-bit position (`$0451`/`$046C` X, `$04A2`/`$04BD` Y) plus a per-facing offset from `$EE76`/`$EE7E` (X) and `$EE86`/`$EE8E` (Y): right +8/−8, left −24/−8, down −8/+8, up −8/−24. It stores the point packed as high byte OR low byte in `$1B`/`$1C`.
- **The lookup, `$EA09`/`$EA24`:** the highest-numbered character other than the leader with `$0400` nonzero and positive, `$618F` clear, a compatible plane (`$621B` XOR not 3), `$61FD` = `$4B`, not already following the leader, and `($046C & $F0) | $0451`, `($04BD & $F0) | $04A2` equal to the point. It does not look at `$6296`.
- **`$6296+id`, a character not with the party:** set for a teammate who is separated, for example stranded after a fall. Step 0 rescues them through `$DBC1` (clears `$6296`, sets `$061C`, `$0637`, `$629B`) with no group-size check. With `$6180+id` also set it refuses through `$DB59`.
- **Direct entry:** `$53=3`, `$54=0`. The leader must already face the target, because the game only looks at the facing tile.
- **Probes**, on the recorded session frame where Kazuo joins Akiko:
  - Without turning first, the game took its own failure path (`$54=5`, then a message). Akiko faced east and Kazuo was north.
  - Writing the facing first (`$0560`=`$0596`=3, the value the current shortcut writes), the join happened on the same frame. `$DBF5` wrote `$616B=1`, `$616A=$FF`, `$616F=1` and `$6174=1`, identical to the shortcut route. The game then showed its two Team pages, which the current shortcut skips through the `$DB0A` substitution.

## Decisions for Phase 5

- **Entry point.** Act at `$D069` while the field would accept Confirm, writing the dispatcher variables above instead of faking Confirm and the row choice. No command window is drawn or closed.
- **Party.** Use the game's own row rule. Nothing else is needed.
- **Team.** Decided December 1, 2026: the shortcut turns the leader toward an adjacent eligible character, writing `$055F+leader` and `$0595+leader` as a direction press would, then enters step 0. `invite_direction()` transcribes `$EE48`, `$EA09`/`$EA24` and step 0's outcome for each facing, current facing first, and turns toward the first direction where Team succeeds. Until December 2, 2026 it approximated this with tile adjacency and skipped `$6296` characters, so it refused to rescue a stranded teammate (owner report); the browser build drove the menu and was not affected. The game's own `$EA09` lookup and step 0 still decide whether the invitation succeeds. The equivalence test compares against a menu route that turns with a direction press first.
- **Team pages.** Decided December 1, 2026: show the game's two pages, as in the original. The direct Team shortcut leaves steps 1–3 (`$DB1D`, `$DB2C`, `$DB35`) to the game. The `$DB0A` substitution was removed in Phase 5, and the equivalence test needs no exception for these pages.
- **Equivalence test.** Compare the direct and menu routes at the same frame after the action, excluding:
  - window bookkeeping: `$88`/`$89`, `$8A`–`$8C`, `$BA`–`$C2`, `$0300`–`$0310`, and per-window buffers such as `$62A0`–`$62A4`
  - the request-queue ring position
  - the stack page and OAM shadow
  - the animation phase of room objects that the menu pauses
  
  Every other byte of CPU RAM and cartridge RAM must match: characters, groups, items, effects, rooms, positions and story flags.

## Phase 5: direct entry (December 1, 2026)

`core/hooks/field_input.inc` now does what this map proposed:

1. A shortcut (`sh_shortcut`, `sh_choose_actor`) is accepted only when the field is idle (`$51=2`, no window, no text). Otherwise it reports notice 4 and changes nothing. Team is refused with notice 1 when no adjacent character qualifies, and Party with notice 2 when no one else is available.
2. It waits for the field poll's Confirm test (`BIT $FB` at `$D069`), at most 30 frames. The game reaches that point only between steps and with the request slot empty (`$D042`).
3. There it writes what the menu route's request would produce: `$6029` = the active character (the request argument: `$D037` loads X from `$6179`, `$EB57` queues it, `$EBD5` stores it), `$88=0`, `$51=4`, `$52=2`, `$53` = the row, `$54` = the first step (Party 3, with `$89` = the row; others 0), `$55=0`. For Team it first turns the leader (`$055F`/`$0595`).
4. It hides Confirm and Back from that frame's poll (`$D069`, `$D077`), so the field queues nothing. The rest of the frame runs as on the menu route, where `$EB71` also switches to mode 4 before `$D083`.
5. The next frame runs the game's own command handler. It ends through `$DD1C`/`$DD2B`/`$DD8E`. Team shows its two pages.

The read substitutions at `$BB78`, `$D35E`, `$D988` and `$DB0A` are gone. Fast text (`$C580`) stays: it is text speed, not menu driving.

### Equivalence (`core/native/actions_test.c`)

From the same state, the direct route and the menu route (Confirm, Down to the row, Confirm, and for Party the Party-list row) answer the game's pages the same way. Both then idle to the same frame. All CPU RAM, cartridge RAM, nametables and pixels are compared. A difference is accepted only where one of these explains it:

- **Always ignored:** the stack page and OAM shadow (`$0100`–`$02FF`), and the request ring's head, tail and parameters (`$62B0`, `$62B1`, `$62BA`–`$62C1`). The menu route queues one request; the direct route queues none.
- **What the windows themselves change:** the same windows are opened and cancelled with Back, held open 0–15 extra frames. Any byte or pixel that differs from doing nothing in one of those runs is the windows' doing. Examples: window state (`$88`–`$8C`, `$BA`–`$C2`, `$0300`–`$0310`), the cursor's repeat byte `$0025`, and the animation of room objects, which only runs in the field (`$05B6`/`$05B7`/`$05D1`–`$05D3`, `$060D`–`$0610`, and palette entry `$03CF`).
- **What the menu's pause does to the action:** a command window opened and cancelled (held 0–15 frames), then the direct shortcut.

Nametables must match exactly.

Party needs one more rule. At the switch, `$A77C` copies every room object into the snapshot tables `$6880`–`$6FCD`. On the menu route the Party window has those objects paused (`$0436+Y` reads 00 instead of 02), so the copies differ. In the main hall, the window's leftovers also remain in a few bytes until that room is rebuilt (`$031C`/`$031D`/`$0324`/`$0325`, `$608E`, `$60DE`–`$60EF`). The test therefore also switches back to the first character the same way on both routes. After that, only the snapshot copies may differ, and the pictures and nametables match exactly. This is an intentional difference: the direct route copies the objects as they are in the field, where the menu route copied them paused.

Results (all pass, 311 checks):

| Place | Party | Item | Look | Team |
| --- | --- | --- | --- | --- |
| Foyer | equivalent | equivalent | equivalent | unavailable: notice 1, nothing changes |
| Main hall (scrolled, vertical mirroring) | equivalent | equivalent | equivalent | unavailable: notice 1, nothing changes |
| Beside Kazuo, Kazuo stranded (`$6296` set by the test) | | | | equivalent; Kazuo rejoins. Also equivalent with the leader's group full, which the rescue path ignores |
| Beside Kazuo with `$6180` and `$6296`, or a full group and no rescue | | | | unavailable: notice 1, nothing changes |
| Beside Kazuo | | | | equivalent: Kazuo joins, the two pages show |
| Look text waiting | unavailable: notice 4, nothing changes | same | same | same |

No direct route ever showed the command window (`$88=1`), the Party list (`$88=4`, template 6), or mode 4 steps 0–1.

## Tools

- `tools/disasm.py <bank> <addr> [n]` disassembles the verified, patched PRG in memory (`words` for tables, `find` for byte patterns). It writes no ROM.
- `tools/build_trace.py` builds `build/zig/sweet-home-trace.exe` from the Zig build's objects. It's a developer tool and is not shipped.
- `tools/trace_inputs.py <scenario> <file>` writes the input scripts used above. The probe events are 16+row (Party at step 3), 24/25/26 (Item/Look/Team at step 0) and 40+direction (turn the active character).
- `tools/compare_dumps.py a b` compares two tracer dumps (CPU RAM, cartridge RAM, picture).

Example: the Party switch with its call tree, three levels deep.

```powershell
python tools/trace_inputs.py party build\qa\trace\party.events
build\zig\sweet-home-trace.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS --input build\qa\trace\party.events --from 6591 --to 6661 --watch 6000:7fff --calls 3 --out build\qa\trace\party.txt
```
