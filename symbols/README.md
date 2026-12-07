# RAM and address map

Addresses below refer to the English PRG identified in the manifest. The opening route supplies the test cases. The probe reads CPU RAM after the core returns at a frame boundary.

| Address | Observed use | Evidence |
| --- | --- | --- |
| `$046D` | Controlled foyer actor's X coordinate on this route | The west input takes it from 88 to 72. The north input leaves it at 88. |
| `$04BE` | Same actor's Y coordinate | North takes it from 120 to 104. West leaves it at 104. |
| `$0088` | Window mode | The window constructor at `$F438` stores the mode. The verified top-level command list uses 1. |
| `$0089` | Selected command row in that window | Down changes Party (0) to Item (1). Three more presses reach Look (4). |
| `$008A` | Cursor initialization state | The window constructor clears it. The active command cursor has value 1. |
| `$00C2` | Window template | The constructor stores its template selector at `$F448`. The foyer command list uses 0. |
| `$00C8`, `$00C9` | Text active and text handler index | The dispatcher at `$C3B1` checks the active flag and dispatches by the index. Index 2 prints text. Index 4 calls the input-wait handler at `$C6DA`. |
| `$00E7` | Automatic text advance | The wait handler checks this flag before the Confirm edge. The opening narration advances on its own. Look waits for input. |
| `$00F9`, `$00FB` | Port 1 newly pressed and held buttons | The original poll at `$C221` strobes the controller and computes both masks. The text wait tests bit 7 for Confirm. |
| `$0307` | Window half-width in pixels | The standard 160-pixel dialogue box has value 80. The render hook also checks its actual corner tiles. |
| `$C57C` | Fast glyph printing | The text routine tests bit 7 of the held-button byte here. The shortcut changes the frame counter read at $C580 while a page is accelerated. The page-advance handler continues to read the real controller. |
| `$E000` | PRG bank register | During the opening, writes of values 0 through 14 selected the corresponding 16 KiB bank at `$8000`. The bank at `$C000` stayed at 15. |
| `$D069` | Field Confirm test, the shortcuts' safe point | Since Phase 5 the shortcuts enter the game's own command here (see routines.md, "Phase 5: direct entry"). `$BB78`/`$D35E`/`$D988`/`$DB0A`, which the old shortcuts substituted, are no longer touched. |
| `$6179`, `$6296+i`, `$D988` | Active actor, Party eligibility flag and selected Party row | The game scans actor IDs 0 through 4, skipping the active actor and nonzero flags. The Party shortcut selects the next eligible ID with wraparound. |
| `$6128+6*i` | Six name tiles per actor, padded with $FF | Party list icons follow the visible name tiles. The wheel reads the same names. |
| `$6194+i/$6199+i`, `$619E+i/$61A3+i` | Current and maximum HP, stored as low/high bytes minus one | The Life window showed 41 after the low byte was set to 40 and 277 for $0114. Taro taking damage reduced current HP alone. The negative defeated sentinel appears as XXX in Life. |
| `$6255+i`, `$625A+i`, `$625F+i`, `$6264+i` | Signature tool, two carry slots, equipped weapon | The Items window showed the four corresponding entries. Zero is empty. Item labels come from the verified patched PRG: `$0F:C4EE` reads the name pointer at `$8380 + 2 * id` in bank $0C. Patch 1.00's names are in id order (both Wood IDs point to one entry); TheSiege's are not. |
| `$0051`, `$0088`, `$00C2` | Game mode, window mode and template | The Life list uses window 14 and template 5. The tested combat command uses game mode 10, window 12 and template 21. Combat HP names begin at (144, 152) on a 16-pixel row spacing. The command header names the acting character. |
| `$627D+i` | Active item effect for each character | Using the Wax Candle from Items gives Taro $26 and lights his immediate surroundings in room $01. |
| `$0400+i`, `$0451/$046C+i`, `$04A2/$04BD+i`, `$055F+i` | Actor presence, high/low X and Y coordinates, facing | The Team target check uses the actor on the next cardinal tile. |
| `$004B`, `$61FD+i`, `$618F+i`, `$621B+i` | Current room, actor room and interaction filters | Native lookup at $EA09/$EA24 checks presence, room, plane and availability. |
| `$616A+i`, `$616F+i`, `$6174+i` | Follower count and links | Team writes the group at $DBB4. A follower has count $FF and a link to the leader. Since Phase 5 the shortcut leaves the game's two Team pages to the game. |
| `$0025` | Scratch; the window cursor routine (`0A:BB34`) keeps the held direction here for repeat | Written when Down moves a window cursor. Only the menu route touches it. |
| `$03C0`–`$03DF` | Palette buffer; room objects animate entries (`0E:99CD` flips `$03CF` every 4 frames on counter `$0601+X`) | Traced in the main hall |
| `$6880`–`$6FCD` | Room-object snapshot: 21 tables of 110 slots, filled by `0D:A77C` from `$0400`… `$05CB` when Party switches | Traced on both Party routes |
| `$00FD`, `$F108`, `$42FE/$42FF` | Cached cartridge control, conversion routine and nametable registers | Bit 4 at $42FE selects single-screen A/B. At $42FF it selects vertical/horizontal. |

| `$2F900` (PRG offset) | The English patch's 1-bit font, tiles `$A0`–`$FF`, 8 bytes each. Includes `$FB` corner, `$FC`/`$FD` borders and the `$FE` cursor | The game copies these into the background pattern table at `$1A00` (high plane zero). Every tile matched CHR RAM in the command window. The menu cursor is `$FE` blinking in the nametable. The front end reads the font from the player's ROM at runtime. Two-letter tiles: `$DB` 's, `$DD` 'v, `$DE` 'm, `$DF` 'd, `$E0` 'r, `$E1` 'l, `$E2` ll, `$E3` 't, `$EF` it, `$F8` il, `$F9 $FA` ght; `$CD` is an "i" that joins `ght`; `$D8` is an ellipsis, `$A4` a second full stop. `frontend/font.c` redraws these in our fonts (`docs/frontend.md`, "Font") |
| Controller Select / Start | Select is unread in the field and command window; Start in the field sets game mode 6 | Memory hash after 90 frames with Select equals no input; Start changed `$51` from 2 to 6 |

The renderer checks both named state and the drawn window before placing a prompt. The wide panels read HP and item slots at the frame boundary. Other scenes keep the centered playfield.

`opening-seeds.txt` contains 7,866 instruction addresses seen by the interpreter: 5,288 from the initial run, the rest from every test suite on the original cartridge (MMC1), whose fixed bank NESRecomp does not discover by itself ([docs/versions.md](../docs/versions.md)). NESRecomp uses these addresses to discover additional compiled blocks. The file contains addresses only.


## Battle

Mapped December 5, 2026 for the battle screen (`frontend/battle.c`, `docs/wide.md`). Read only; the front end writes none of these.

| Address | Use | Evidence |
| --- | --- | --- |
| `$0051` = 10 | Battle game mode | Every battle frame traced |
| `$0088` | Battle window: 12 command, 10 Tool item list, 15 Call list, 0 a message or Pray | Traced through each command |
| `$00C2` | Template: 21 command, 13 Tool list, 20 Call, 17 Pray, 1 and 9 messages. Not reliable alone; read with `$88` | Traced |
| `$0089` | Command cursor: 0 Attack, 1 Tool, 2 Call, 3 Pray, 4 Run. Down adds one and Up subtracts one, with no wrap; Right and Left jump between the columns (0 and 3). In a list, the highlighted row | Traced; the layout test steps it |
| `$6179` | Acting character in a battle (the leader in the field) | The command header names it |
| `$602A`… | Enemy name in game codes (+`$A0` gives tiles), ended by `$FF`. `$FCB8` copies it at battle start from bank `$0C` through the pointer at `$837E` | Traced; tags read Wisp and Evil Doll |
| `$00C8`, `$00C9` | Printer active and handler: 1 composes a line (`$C3ED`), 2 prints it (`$C571`), 3 scrolls, 4 waits | Dispatcher at `$C3B1` |
| `$00CC`/`$00CD`, `$00CB`, `$00CE`/`$00CF` | String pointer, index into it, line offsets | Traced |
| `$0754 + $CF` | The composed line, 20 tiles (upper row at `$0740 + $CF`); `$CF` is 0, 40, 80 or 120, and 0 starts the window again | The log takes each line on the frame `$C9` becomes 2 |
| String codes | Below `$5F`: tile + `$A0`; `$5F` space; `$EB` and up control codes, handlers at `$C418`. `$F7` inserts the `$6179` name, `$F8` the `$6029` name | Disassembly |
| Window tiles | `$FB` corner, `$FC` horizontal, `$FD` vertical, `$FE` cursor, `$FF` blank, `$EE` dash. The battle windows' top row is screen row 18; the message and Pray windows span columns 2–21. Pray's meter uses `$91`–`$94` | Nametable reads |

## Cheats

Found December 5, 2026 for the cheats (`core/hooks/cheats.inc`).

| Address | Use | Evidence |
| --- | --- | --- |
| `$617D`, `$617F` | Random-encounter countdown and its step. `$0E:81BA` sets `$617F` to `$FF` while the leader steps (0 after); `$0D:ABD2` adds it to `$617D`, and a negative result starts a battle with an enemy from the room's table (`$0D:ABF4`, `$624E`) | A 300-step walk met a Wisp without the cheat and none with `$617D` held at `$40` |
| `$06E0`, `$06E2`, `$06E3` | The field's other battle check (`$D0AE`): with `$06E0` set, `$06E3` negative starts a battle at once (`$0E:B268` writes `$FF`, `$0E:8208` 8), else `$06E2`/`$06E3` count down | Disassembly |
| `$6252`, `$6250` | Enemy HP, low and high. `$0E:AAAF` subtracts the damage; the enemy falls when the high byte goes negative. `$0E:A4C3` loads it from tables at `$BD65`/`$BD84` by enemy (`$624E`) | 7 to 6 on a 1-damage hit, 6 to 2 after Pray; one attack wins with it held at 0 |
| `$61C6+i` | Pray points, stored minus one (14 shows 15) | 14 to 12 after Taro prayed |
| `$0E:81A3` | The leader's step: the direction from `$FB`, then `$0E:86FD` tests the target tile (`$EEB0`'s type through the jump table at `$8705`; type 1 refuses) | Traced with the stack at `$EEB0` (return `$86FF`) |
| `$0E:8891` | The tile under each actor, every frame: `$EE9C`, stored in `$6202,X`, then per-type effects | Most `$EEB0` calls |
| `$0045`, `$0046` | Room width and height in screens of 256 pixels | 1 and 1 in the foyer |
| `$0051` = 5, `$0052` = 0 | Teleport: enters the door transition as a door does (`0E:$89CA`). At `0D:$A8F5` the door-list pointer `$17`/`$18` is set to `$0700`, so the reads at `$A921` (door) and `$A925` (room) are RAM reads the read policy answers; the comparisons at `$A8FA`, `$A901`, `$A90D` and `$A914` are answered with the leader's own tile. The door read at `$A921` names the arrival door: the room's first open door in the map's table, else its first locked one (December 6, 2026; door 0 is a hole or a wall in `$32` and `$3A`) | From the foyer to room `$0D`, and every real room by script; all 96 door-table rooms from the owner's save (December 6, 2026) |
| `0B:$B845` | One-time place ambush: a battle with enemy 7 once, recorded in `$659F`. No random battles returns from it | Disassembly |
| `0E:$9543` | An object that becomes an enemy when approached (enemies `$18` and up; the courtyard's mirrors): skipped unless already fought, which is bit `$C000,Y` of `$659E` with Y = `$055F,X` | Disassembly; owner report of mirror battles with the cheat on |
| `$6264+i`, `$6278+i` | The weapon slot and its extra byte (`$6269` + slot). Items `$34` and up are weapons, as the pickup rule decides (`$D71F`/`$D753`); Move exchanges only weapon slots (15 and up) with each other, so Give item puts a weapon in the weapon slot | Owner report: a weapon given to a carry slot could not be moved |

## Dispatch and command routines

The game's mode dispatcher, the field's request queue, and the routines behind Party, Item, Look and Team are mapped in [routines.md](routines.md). Key addresses:

| Address | Use | Evidence |
| --- | --- | --- |
| `$0050`–`$0055` | Dispatch levels: top level, game mode (2 field, 4 command window, 1 field rebuild), command-window step, command row, command step, sub-step | `$EC30` jump tables at `$CDB2`, `$CE62`, `$D30E`, `$D38C`; traced |
| `$EC30` | Jump through the table that follows the call (`JMP ($0019)`) | Disassembly; tracer |
| `$FD49` | Set game mode `$51=A` and clear `$52`/`$53` | Every traced mode change |
| `$62B0`–`$62BA` | Field request queue: head, tail, 8 types, 8 parameters. `$EB57` queues; `$EB71`/`$EBD5` dequeue into `$FD49` through `$EBF2` | Traced: field Confirm queues type 1 |
| `$D040`–`$D080` | Field input handler and the safe point for direct actions (Confirm test at `$D069`) | Disassembly |
| `$DD1C`, `$DD2B`, `$DD8E` | Common return from every command. `$DD2B` clears item effects the group no longer carries | Traced |
| `$D978`–`$D9B5` | Party switch | Traced; probe |
| `$DB63`, `$DBF5` | Team step 0 and the join | Traced; probe |
| `$6029` | Argument of the current request or command (target, row) | Traced |
