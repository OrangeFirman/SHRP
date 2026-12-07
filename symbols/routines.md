# Routine map: field commands

Phase 2 results, December 1, 2026. Addresses are in the verified English PRG (`roms/manifest.json`). `0F:` is the fixed bank at `$C000`. Other prefixes are the 16 KiB bank at `$8000`. Everything here was read from disassembly (`tools/disasm.py`) and confirmed with the instruction-exact tracer (`tools/build_trace.py`), unless marked otherwise.

The point of this map is Phase 5: shortcuts that run the game's own command code directly, instead of driving the command window with injected input.

## How the game dispatches

Every frame the main loop calls `0F:CB30`, which jumps to `0F:CDAD`. Dispatch goes through `0F:EC30`: the caller does `LDA var; JSR $EC30` and follows the call with a table of 16-bit handler addresses. `$EC30` pulls its return address off the stack, reads entry `A`, and ends with `JMP ($0019)`. `X` survives (`$1B`).

| Variable | Selects | Table | Entries (index: handler) |
| --- | --- | --- | --- |
| `$50` | top level | `0F:CDB2` | 0: `$CDE6` before the game (title, name entry, prologue), 1: `$CE5D` in game |
| `$51` | game mode | `0F:CE62` | 0 `$CEA0`, 1 `$CEA8` field rebuild, 2 `$CFF6` field, 3 `$D102`, 4 `$D2FB` command window, 5 `$DD96`, 6 `$DDDB`, 7 `$DE28`, 8 `$DEBE`, 9 `$DF7E` (seen with text running during a scripted walk; not identified), 10 `$DFD2` battle (core tests), 11 `$DFE9` |
| `$52` | command-window step | `0F:D30E` | 0 `$D318` open, 1 `$D356` choose, 2 `$D382` run, 3 `$DD1C` finish, 4 `$DD8E` return |
| `$53` | command row (in step 0, the opening sub-step) | `0F:D38C` | 0 `$D941` Party, 1 `$D57A` Item, 2 `$D39A`, 3 `$DB0A` Team, 4 `$D45A` Look, 5 `$DA63`, 6 `$DAB1` |
| `$54` | the command's own step | per command | Party `0F:D946`, Item `0F:D583`, Look `0F:D45F`, Team `0F:DB0F` |
| `$55` | sub-step | | cleared with `$54` when a row is chosen |

Mode 4's handler (`$D2FB`) sets `$7A=1` and `$3E=$6179` on every frame before dispatching on `$52`. Command handlers run with `X` = the active character.

`$FD49` sets `$51=A`, `$52=0` and `$53=0`. Every mode change seen goes through it.

## The title and Continue (December 6, 2026)

With `$50=0`, `$51` selects through `0F:CDEB`: 0 `$CDF7`, 1 `$CE11` the title (`$02:BA48`), 2 `$CE19` (`$05:AB17`), 3 `$CE35` the name entry (`$0D:8003`), 4 `$CE3D` the prologue (Start skips it to 5), 5 `$CE55` (`$05:AB4A`).

- **Title** (`$02:BA48`, steps on `$52`): step 0 draws it (room `$63`), step 1 (`$BAA9`) waits for Start (`$F9` bit `$10`), plays sound `$10` and sets `$51=2`. Nothing else is read there: no timer, no demo.
- **Mode 2** (`$05:AB17`), every frame: continues when `$617B` is nonzero, `$7FFB`â€“`$7FFD` equal the three bytes at `$05:AB44`, and `$CCB3` (`$03:BF8F`, the 16-bit sum of `$7100`â€“`$7FFD`, low byte in Y) equals `$7FFE`/`$7FFF`. Continuing (`$AB36`) copies the save area back (`$CE21`, X=0), then `$50=1`, `$51=$52=0`. Otherwise it calls `$CBED` (`$0D:A503`), the name entry, which replaces the save area with one whose flag is clear.
- **Mode 5** (`$05:AB4A`) at the end of the prologue writes the signature, copies the work area and the switch flags (`$62C2` to `$72C2`), stores the sum and starts the game (`$50=1`).
- **Save** (field command row 5, `$DA9A`): asks "Save game?", sets `$617B`, copies the work area to the save area (X=3) and stores the sum. It then asks "Continue?"; No shows "Hold RESET to save the data".

The title menu (`frontend/frontend.c`) reads these and writes only `$617B` (cleared for a New game over a save).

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

The field input handler `0F:D040`â€“`$D080` (mode 2) only queues a request when:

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
- **The switch, `$D978`â€“`$D9B5`:**
  1. `JSR $CD97` (`0D:$A747`) stores every character object in the current room into cartridge RAM (`$6880`, `$68EE`, `$695C`â€¦ tables, by way of `0D:$A77C`).
  2. It clears bit 4 of `$0436+i` for every character.
  3. It walks the character IDs, skipping unavailable ones and the active one, and takes entry `$89`. That ID goes in `$6179`.
  4. It sets `$620C+id=1` and bit 4 of `$0436+id`.
  5. `JSR $D9B9` fixes up the new character's group, links `$616A`/`$616F`/`$6174`, and runs `$DD11`.
  6. It sets `$51=1` and `$52=0`, then `JMP $CD8C` (`0D:$A76E`).
  - Mode 1 (`$CEA8`, `$CEB3`) then rebuilds the field around the new character over 29 frames (`$F1FA`, `$CEE3`, `0D:$A500`, `$DCEC`, `$E885`â€¦).
- **Direct entry:** `$53=0`, `$54=3`, `$89` = the target's row among available characters other than the active one, in ID order. This is the same rule as `next_party_row()` in `core/hooks/field_input.inc`.
- **Probe:** from the foyer (frame 6590) with row 1:
  - `$D99A` wrote `$6179` 1 to 2 on the same frame, and mode 1 ran for 29 frames, exactly as on the menu route.
  - Delaying the probe 21 frames so both routes switch at frame 6612, the state 150 frames later differed only in:
    - window bookkeeping: `$89`, `$8B`/`$8C`, `$BA`â€“`$C2`, `$0305`â€“`$0307`, and the Party-list buffer `$62A0`â€“`$62A4`
    - the request-queue position: `$62B0`/`$62B1`/`$62BA`
    - the stack page
    - the animation phase of the room's own objects 6 and 7: timers `$05B6`/`$05B7`/`$05D1`/`$05D2`, sprite attributes in `$0200`â€“`$0222`, and the copies `$0D:$A77C` stored into `$6963`â€¦, `$6CD1`â€¦, `$6D3F`â€¦
  - Those objects animate only in field mode (`0E:$8B83`). The command window pauses them, so the menu route froze them for 21 frames and the direct route didn't. 52 pixels differed, all on those objects.

### Item: row 1

- **Steps (`0F:D583`):** `$D593`, `$D607`, `$D64C`, `$D656`, `$D68C`, `$D8F8`â€¦ The handler returns immediately while `$B8` is nonzero. Step 0 opens the item window: `$88=5`, `$C2=7`.
- **Direct entry:** `$53=1`, `$54=0`.
- **Probe:** the item window opened on the same frame, matching the browser test's `$88=5`, `$C2=7`. Back closed it, and `$DD1C`, `$DD8E` returned to the field 18 frames later.
- **Inside the window** (traced December 6, 2026, for the inventory, `frontend/inventory.c`):
  - Step 0 opens one window per character: the first as window 5 (`0F:D5BD`), the second as 7 (`D5E1`) and the third as 8 (`D5F9`); window 6 is kept for Use/Move. A group of four or five (`core/hooks/party.inc`) keeps 8. `$88` is left on the last window opened, so the list below is live with `$88` = 5, 7 or 8 by the number of characters.
  - Step 1 (`$D607`) browses: `$88` = the last item window (8 with three characters or more), the cursor `$89` = window * 4 + row (row 0 the tool, 1-2 carried, 3 the weapon). Up stops at row 0, Down at row 3 goes on to the next window's row 0, Left and Right move four rows and stop at the ends. On Confirm (`$88` = 0) it keeps the slot in `$33` (`$D634`), the cursor in `$06F2`, and `$5A` = 0 for a tool, 1 for an empty slot, 2 for an item.
  - Step 2 opens the Use/Move window (window 6, template 4); step 3 (`$D656`) waits on it (`$88` = 6, `$89` its row). A tool (`$5A` = 0) is used whichever row is picked, an empty slot moved into whichever row is picked; only an item follows the row: 0 Use (step 5, `$D8F8`), 1 Move (step 4). There is no Drop.
  - Step 4 (`$D68C`) moves, by `$55`: 0 chooses (`$618F,X` refuses with a message; `$EAD0` finds an item on the floor in front: 1, exchange with it, `$D704`; else 2-4 pick a target, with `$56` in `$D7F7`); the target cursor is the same list (`$88` = 8, `$89`), with the source kept in `$06F1`. On Confirm `$D82F` checks the target slot `$34` against the source `$33`: a tool's row (below 5) or two empty slots refuse; a weapon slot (15 and up) only with a weapon slot; the Runes `$3B`/`$3C` (`$D74B`) only within one character (`$FC79` of both, else `$55` = 6). Otherwise the two slots and their extra bytes (`$6269`) are swapped, into an occupied slot too. `$6C` is the result for the message (0 refused, "Can't exchange."), printed in window 8's place by `$F8CB` (template 1, `$56` = 5).
  - Back clears the windows with `$52` = 4 for about 11 frames, then the field resumes.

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
  1. It copies `$0436`â€“`$043A` to `$03F0`, and clears `$6C` and `$614A`.
  2. It fails if `$618F+active` is set.
  3. `$EA09` finds the character on the tile the leader faces. It fails if there's none.
  4. A character with `$6180+id` and `$6296+id` set goes to `$DB59`.
  5. It stores the target in `$6029`, and turns the target to face the leader (`$055F`/`$0595`).
  6. If the target hasn't joined the party (`$6296+id`), it takes the recruitment path `$DBC1`: story state `$061C`, `$0637`, `$6296`, `$629B`.
  7. Otherwise it refuses (`$DBEB`) when the two groups would exceed three.
  8. Otherwise `$DBF5` joins them. It writes the leader's count `$616A+leader` and sets `$616A+target=$FF`, `$616F+target=leader` and `$6174`. Then it sets `$54=1`, runs `$DD11` and jumps to `$DCD4`.
- **Remaining steps (`0F:DB0F`):**
  - 1â€“3 (`$DB1D`, `$DB2C`, `$DB35`) show two informational pages.
  - 4 `$DB42` sets `$52=3`.
  - Failures use steps 5 and 6 (`$DB4C`) with a message.
- **The point faced, `$EE48`:** the leader's 16-bit position (`$0451`/`$046C` X, `$04A2`/`$04BD` Y) plus a per-facing offset from `$EE76`/`$EE7E` (X) and `$EE86`/`$EE8E` (Y): right +8/âˆ’8, left âˆ’24/âˆ’8, down âˆ’8/+8, up âˆ’8/âˆ’24. It stores the point packed as high byte OR low byte in `$1B`/`$1C`.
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
- **Team pages.** Decided December 1, 2026: show the game's two pages, as in the original. The direct Team shortcut leaves steps 1â€“3 (`$DB1D`, `$DB2C`, `$DB35`) to the game. The `$DB0A` substitution was removed in Phase 5, and the equivalence test needs no exception for these pages.
- **Equivalence test.** Compare the direct and menu routes at the same frame after the action, excluding:
  - window bookkeeping: `$88`/`$89`, `$8A`â€“`$8C`, `$BA`â€“`$C2`, `$0300`â€“`$0310`, and per-window buffers such as `$62A0`â€“`$62A4`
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

- **Always ignored:** the stack page and OAM shadow (`$0100`â€“`$02FF`), and the request ring's head, tail and parameters (`$62B0`, `$62B1`, `$62BA`â€“`$62C1`). The menu route queues one request; the direct route queues none.
- **What the windows themselves change:** the same windows are opened and cancelled with Back, held open 0â€“15 extra frames. Any byte or pixel that differs from doing nothing in one of those runs is the windows' doing. Examples: window state (`$88`â€“`$8C`, `$BA`â€“`$C2`, `$0300`â€“`$0310`), the cursor's repeat byte `$0025`, and the animation of room objects, which only runs in the field (`$05B6`/`$05B7`/`$05D1`â€“`$05D3`, `$060D`â€“`$0610`, and palette entry `$03CF`).
- **What the menu's pause does to the action:** a command window opened and cancelled (held 0â€“15 frames), then the direct shortcut.

Nametables must match exactly.

Party needs one more rule. At the switch, `$A77C` copies every room object into the snapshot tables `$6880`â€“`$6FCD`. On the menu route the Party window has those objects paused (`$0436+Y` reads 00 instead of 02), so the copies differ. In the main hall, the window's leftovers also remain in a few bytes until that room is rebuilt (`$031C`/`$031D`/`$0324`/`$0325`, `$608E`, `$60DE`â€“`$60EF`). The test therefore also switches back to the first character the same way on both routes. After that, only the snapshot copies may differ, and the pictures and nametables match exactly. This is an intentional difference: the direct route copies the objects as they are in the field, where the menu route copied them paused.

Results (all pass, 311 checks):

| Place | Party | Item | Look | Team |
| --- | --- | --- | --- | --- |
| Foyer | equivalent | equivalent | equivalent | unavailable: notice 1, nothing changes |
| Main hall (scrolled, vertical mirroring) | equivalent | equivalent | equivalent | unavailable: notice 1, nothing changes |
| Beside Kazuo, Kazuo stranded (`$6296` set by the test) | | | | equivalent; Kazuo rejoins. Also equivalent with the leader's group full, which the rescue path ignores |
| Beside Kazuo with `$6180` and `$6296`, or a full group and no rescue | | | | unavailable: notice 1, nothing changes |
| Beside Kazuo | | | | equivalent: Kazuo joins, the two pages show |
| Look text waiting | unavailable: notice 4, nothing changes | same | same | same |

No direct route ever showed the command window (`$88=1`), the Party list (`$88=4`, template 6), or mode 4 steps 0â€“1.

## Groups, and a party of five (December 5–6, 2026)

The owner asked for all five to walk and fight as one group (December 5); built December 6 in `core/hooks/party.inc`.

| Address | Meaning |
| --- | --- |
| `$616A+i` | For a leader, the number of followers (0, 1 or 2); `$FF` for a follower |
| `$616F+i` | For a leader with followers, the first follower; for a follower, its leader |
| `$6174+i` | For a follower, its place in the line (1 or 2); for a leader with two followers, the second follower |

Team's limit is `$DBAC`: `CLC`, `ADC $616A,X`, `CMP #$02`, `BCS` refuses when the two groups' follower counts add up to 2 or more, so a group never passes three people. The joining code (`$DBF5`) has two cases only: a leader alone (`$DC2F`) or with one follower (`$DC00`), and writes the second follower into `$6174` of the leader. 173 instructions read or write these three tables across banks `$00`, `$01`, `$02`, `$05`, `$0D`, `$0E` and `$0F` (110 in the fixed bank).

**The record for four and five.** The record keeps its place and meaning: the leader keeps count 2 with places 1–2 in `$616F`/`$6174`, and a follower in place 3 or 4 has `$616A=$FF`, `$616F`= its leader and `$6174`= 3 or 4. Every routine of the game still sees a valid group of three, and treats places 3–4 as followers, which it leaves alone. The game's own save carries the record as it is.

**The hooks.** Each is a `[[mod_function_hook]]` site (`symbols/hook-sites.txt`, written into `core/game.toml` with a CRC32 key by `tools/hook_sites.py`), and each does nothing unless the group it is about has a fourth member, so groups of three or fewer run the game's code unchanged (every golden frame, capture and equivalence test is unchanged).

| Site | What the game does | With places 3–4 |
| --- | --- | --- |
| `0F:$DB9D` (internal) | Team's limit | Joins up to five: the active line, the target, the rest of the target's group. With two or more in the active line they turn round as `$DC2F` does for two (the active character onto the target's tile, each member onto the one ahead, the target's group onto the last member's tile). Then `$54=1`, `$DD11`, `$DCD4`, as the game ends |
| `0F:$DC7A` | X leads lone Y (rescue `$DBC1` uses it even when X leads others, which would drop them) | The rescued character joins the end of the line |
| `0F:$DCEC` | One group into the draw order `$6225` | The whole line |
| `00:$BCAD` (from `$DD11`) | Step directions `$6220` along the line (`$BCC1` per pair) | Every pair |
| `0E:$8A35` | The line follows its leader, tail first (`$8A5B`/`$8A6A`) | Places 4 and 3 step first |
| `0D:$A96D`, `02:$BA27` (internal) | A door, and game mode 14's last step, put places 1–2 on the leader (`$FB02`, `$FB1B`) | Places 3–4 too |
| `0E:$8565`, `$85A8`, `$8628` | A scripted walk of the group to `$030B`/`$030C`: wait until all stand still, end when all are there, copy `$061C`/`$0637` | Places 3–4 included |
| `0E:$86E9` (internal) | A floor that gives way: `SBC $616A,X` takes the leader's count + 1 | Places 3–4 weigh too |
| `0E:$A1E3`, `$B233` (internal) | The battle's fighter list `$622C` (five slots) and the start's cooldown `$65A8` | Places 3–4 fight |
| `0F:$FC07` | Take X out of its group (battles, Run, Call, rescue, falls) | The game's rule for three, for any size: the members ahead stay with the leader, X is alone, the members behind follow the first of them |
| `0F:$D9B9` | X leads its group (Party; a battle's end through `$CB87`) | The last member reverses the line in place; any other trades tiles and places with the leader. Then `$DD11` |
| `0F:$DC92` | Team facing nobody: the leader leaves | The rest follow place 1, named in the message |
| `00:$BC58` | Call: if anyone in the callee's group already fights, the callee leaves its group | Places 3–4 checked |
| `0F:$FE8E` | Does the active group carry an item (three slots each) | Places 3–4 count |
| `0F:$DD2B` | Each group's light `$627D` (the lit candle) | Whole groups |
| `05:$AAA1` (internal) | The full-restore item restores the group | Places 3–4 too |
| `05:$A72F`, `$A763` (internal) | The curing item lists the ailing (`$06D0`, room for three) and cures one per pass | Places 3–4 cured after the list, one more pass each |
| `0F:$D5FE`, `$F4C1`, `0A:$BA72`, `0F:$D634` | Item's windows and cursor | Five windows (below) |
| `01:$9F88`, `$9F90` (internal) | The scripted "use an item here" prompt (0D:`$91F6` step 4) | Five windows (below) |

**Item with five.** Item (`$D57A`) opens window 5 (template 7, x 16, y 16) for the leader, 7 (template 8, x 80) for place 1 and 8 (template `$0A`, x 144) for place 2 through `$F428`, whose two parameter bytes follow its `JSR`; templates 8 and `$0A` are template 7's body at another position. Windows are 80 by 112 pixels. Places 3 and 4 open on a second row at x 16 and 80, y 128 (the Use/Move window at x 176 stays clear): the hook calls `$F428` with the parameters after `$D5F9`'s `JSR` (window 8, template `$0A` of `$6029`), while the template's position byte reads as the second row's through a PRG read override that `$F4C1` removes once the header is read. `$55=3` with `$56=2` marks place 3's window as open, `$56=3` place 4's. The cursor list (four rows per window, Left/Right four rows at a time, `0A:$BAF7`) is too long for the game's list buffer `$62A0` (16 bytes; `$62B0` on is the request queue), so `$8D/$8E` point at `$07E0` and the RAM read policy serves the list for the two reads of it (`0A:$BB4D`, `0A:$BB94`); that RAM is not otherwise touched. `$D634` gives rows 12–19 to places 3–4 (slot = owner + 0, 5, 10 or 15). Move uses window 8's list too.

**The prompt with five.** `01:$9F28` opens windows `$10`–`$12` (templates `$17`–`$19`, x 32, 96, 160, y 144, 80 lines) and walks window `$12`'s list, three rows per window; step 3 (`$9F88`) runs each frame of the walk. The prompt runs over a picture (a fresco): above y 144 the screen shows the picture's own tiles, so a window opened there shows as garbage and its closing leaves room tiles in the picture (owner report, December 7, 2026). Places 3–4 therefore share window `$12` with place 2: their rows sit at place 2's, and when the cursor reaches another of the three, `$9F88` opens `$12` again in place for that member (`$9F83`'s call, `$6029` = the member shown) and puts the cursor row back. `$9F90` turns rows 9–14 into places 3–4.

**What needs no change.** The battle's Tool list holds the acting character's own items (`0E:$A6B0`, window 10); the HP window lists all five by ID already; all five characters are drawn already (`0F:$C83F`); `0D:$A568` skips followers by `$616A` alone; the vehicle (`$8262`, `$987F`) refuses groups of three already. After a successful Run the runner comes back as place 1 under the next leader, with three as with five (the game's battle end).

**Tested** (`sweet-home-actions-test`, and by hand on owner saves): joining to four and five, the turn-round, walking, a door, Party to the last and to a middle member, Team facing nobody, five Item windows with the cursor and Move across them, a battle with five fighters to the end, Run, and the curing item with places 3–4 ailing. the scripted prompt at room `$3A`'s fresco (the picture untouched, Right through places 3–4 in window `$12`, a pick from place 3). **Read but not run:** Call with five, the floor weight, the scripted walk and game mode 14.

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

## Sprites of the room's objects

Traced December 5, 2026, for Wide rooms (`frontend/room.c`, `docs/wide.md`).

- **`0F:$C87E`** selects bank `$0A` (`$F0EE`) and walks objects 6â€“26 (`$0400+X` nonzero), forward or backward by `$C8AD` so that flicker alternates, calling `$C99E` for each. `$C85D`/`$C8B1` draw the five characters from `$066D`/`$06A3`.
- **`$C99E`** needs `$0436` bit 3. Bit 6 goes to `$C938`, bit 4 blinks on `$39` bit 1, bit 7 goes to `$CA68`; `$7A` nonzero draws none. Otherwise the position is world (`$0451`/`$046C`, `$04A2`/`$04BD`) less the camera (`$AB`/`$AC`, `$AE`/`$AF`), and each tile adds a 16-bit offset; a tile whose screen X or Y leaves 0â€“255 is culled, and tile `$FF` is none.
- **`$CA3A`** (with `$CAC9`): frame index `$057A+X` + `$0595+X`; tile list pointer from `$8000`/`$8128` (`$80FF`/`$8227` when `$041B+X` â‰¥ `$55`), plus `$05B0+X`; the first byte is the tile count, then tile and attribute pairs (attribute XOR `$0436` bit 5). Offset list: `$8250` (or `$834F`) & `$7F` indexes `$8378`/`$83A3`.
- **`$CA68`** (bit 7) needs `$0436` bit 1, which the game keeps only while the object is on screen, and places tiles at `$066D`/`$06A3` (world less camera, 8-bit) plus 8-bit offsets, two bytes a tile.
- OAM Y is the screen row less one, as usual.

### The sprite pass, and sprites it loses (December 6, 2026)

`$C7DC` starts the frame's sprite pass: the characters (`$C7FC`), the room's objects (`$C87E`) and the bank `$0E` effects write 8x8 sprites into the OAM shadow from a rotating start (`$3B`), wrapping at 64; `$CAB2` hides slot 0 and fills the unused slots. A party of five in a busy room writes more than 64, so the last overwrite the first, and which are lost alternates between frames (owner report: flicker in the courtyard with all five). `core/hooks/sprites.inc` copies each sprite as it is completed, where X still holds its OAM offset: `$C8FF` and `$C915` (characters, `$C8F3`), `$C98D` (objects with `$0436` bit 6), `$CA2A` (`$C99E`), `$CAA6` (`$CA68`) and `0E:$9F7D` (the effects' common step). The steady-sprite view (`sprite_display.inc`) finds the pass whose last write to each slot matches the OAM the PPU showed and draws the overwritten sprites, and slot 0's, as well. The hooks return 0 and change nothing.
