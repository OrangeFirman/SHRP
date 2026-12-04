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
| `$6255+i`, `$625A+i`, `$625F+i`, `$6264+i` | Signature tool, two carry slots, equipped weapon | The Items window showed the four corresponding entries. Zero is empty. Item labels come from the verified patched PRG at offset $33E49. The two Wood IDs share one entry. |
| `$0051`, `$0088`, `$00C2` | Game mode, window mode and template | The Life list uses window 14 and template 5. The tested combat command uses game mode 10, window 12 and template 21. Combat HP names begin at (144, 152) on a 16-pixel row spacing. The command header names the acting character. |
| `$627D+i` | Active item effect for each character | Using the Wax Candle from Items gives Taro $26 and lights his immediate surroundings in room $01. |
| `$0400+i`, `$0451/$046C+i`, `$04A2/$04BD+i`, `$055F+i` | Actor presence, high/low X and Y coordinates, facing | The Team target check uses the actor on the next cardinal tile. |
| `$004B`, `$61FD+i`, `$618F+i`, `$621B+i` | Current room, actor room and interaction filters | Native lookup at $EA09/$EA24 checks presence, room, plane and availability. |
| `$616A+i`, `$616F+i`, `$6174+i` | Follower count and links | Team writes the group at $DBB4. A follower has count $FF and a link to the leader. Since Phase 5 the shortcut leaves the game's two Team pages to the game. |
| `$0025` | Scratch; the window cursor routine (`0A:BB34`) keeps the held direction here for repeat | Written when Down moves a window cursor. Only the menu route touches it. |
| `$03C0`–`$03DF` | Palette buffer; room objects animate entries (`0E:99CD` flips `$03CF` every 4 frames on counter `$0601+X`) | Traced in the main hall |
| `$6880`–`$6FCD` | Room-object snapshot: 21 tables of 110 slots, filled by `0D:A77C` from `$0400`… `$05CB` when Party switches | Traced on both Party routes |
| `$00FD`, `$F108`, `$42FE/$42FF` | Cached cartridge control, conversion routine and nametable registers | Bit 4 at $42FE selects single-screen A/B. At $42FF it selects vertical/horizontal. |

| `$2F900` (PRG offset) | The English patch's 1-bit font, tiles `$A0`–`$FF`, 8 bytes each. Includes `$FB` corner, `$FC`/`$FD` borders and the `$FE` cursor | The game copies these into the background pattern table at `$1A00` (high plane zero). Every tile matched CHR RAM in the command window. The menu cursor is `$FE` blinking in the nametable. The front end reads the font from the player's ROM at runtime |
| Controller Select / Start | Select is unread in the field and command window; Start in the field sets game mode 6 | Memory hash after 90 frames with Select equals no input; Start changed `$51` from 2 to 6 |

The renderer checks both named state and the drawn window before placing a prompt. The wide panels read HP and item slots at the frame boundary. Other scenes keep the centered playfield.

`opening-seeds.txt` contains 7,866 instruction addresses seen by the interpreter: 5,288 from the initial run, the rest from every test suite on the original cartridge (MMC1), whose fixed bank NESRecomp does not discover by itself ([docs/versions.md](../docs/versions.md)). NESRecomp uses these addresses to discover additional compiled blocks. The file contains addresses only.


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
