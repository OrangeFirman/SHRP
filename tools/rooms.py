"""Print the mansion's door graph from the verified, patched PRG. Developer tool.

The door transition (0D:$A8E5, game mode 5) looks up the current room's door
list through the pointer table at 0D:$ACDD (one word per room). Each door is
four bytes: X and Y as (low & $F0) | high, the destination door's index and
the destination room. Nothing is written; the output stays on screen.

    python tools/rooms.py            every room's doors
    python tools/rooms.py check      doors whose destination does not lead back
    python tools/rooms.py tiles      each door's metatile, tile type and lock flag

Tile types (symbols/rooms.md, "Door tiles and locks"): 16 door, 12 stairs or
opening, 17-23 locked door. A metatile from $440 up has a flag bit at $62C2+;
when it is set the game shows metatile + $1C0 instead.
"""
import sys

from cartridge import patched_prg

BANK = 0x0D
POINTERS = 0xACDD


def read(prg, addr):
    return prg[BANK * 0x4000 + addr - 0x8000]


def door_lists(prg):
    """Room number -> [(x, y, destination room, destination door)]."""
    pointers = []
    for room in range(128):
        p = read(prg, POINTERS + 2 * room) | read(prg, POINTERS + 2 * room + 1) << 8
        if pointers and p <= pointers[-1]:
            break
        pointers.append(p)
        if POINTERS + 2 * (room + 1) >= pointers[0]:  # the table ends where the first list starts
            break
    ends = pointers[1:] + [pointers[-1] + 4]
    rooms = {}
    for room, (start, end) in enumerate(zip(pointers, ends)):
        doors = []
        for a in range(start, end, 4):
            b = [read(prg, a + i) for i in range(4)]
            doors.append(((b[0] & 0x0F) << 8 | (b[0] & 0xF0), (b[1] & 0x0F) << 8 | (b[1] & 0xF0), b[3], b[2]))
        rooms[room] = doors
    return rooms


def _byte(prg, bank, addr):
    return prg[bank * 0x4000 + addr - 0x8000]


def _word(prg, bank, addr):
    return _byte(prg, bank, addr) | _byte(prg, bank, addr + 1) << 8


def _room_table(prg, bank, table, room):
    """$FAE6: one word per room, the second 256 bytes for rooms $80 and up."""
    return _word(prg, bank, table + (256 if room >= 0x80 else 0) + 2 * (room & 0x7F))


def metatile(prg, room, x, y):
    """The 16-pixel metatile at room pixel (x, y): $EED5, unswitched."""
    size = _byte(prg, 2, _word(prg, 2, 0x8002) + room)
    screens = _room_table(prg, 2, _word(prg, 2, 0x8000), room)
    index = _byte(prg, 2, 0x8010 + (size & 0xF0) + (y >> 8)) + (x >> 8)
    lo, hi = _byte(prg, 2, screens + 2 * index), _byte(prg, 2, screens + 2 * index + 1)
    screen = lo | ((hi & 0x3F) | 0x80) << 8
    block = _byte(prg, (hi >> 6) & 1, screen + ((y & 0xFF) >> 5 << 3) + ((x & 0xFF) >> 5))
    record = _room_table(prg, 3, _word(prg, 3, 0x8004), room) + 6 * block
    quarter = ((x & 0xFF) >> 3 & 2) + ((y & 0xFF) >> 4 & 1)
    high = _byte(prg, 3, record + (4 if quarter < 2 else 5))
    return _byte(prg, 3, record + quarter) | ((high >> 4) if quarter % 2 == 0 else (high & 15)) << 8


def tile_type(prg, m):
    return _byte(prg, 3, _word(prg, 3, 0x8000) + 2 * m + 1) & 0x3F


def main():
    prg = patched_prg()
    rooms = door_lists(prg)
    if sys.argv[1:] == ["tiles"]:
        for room, doors in rooms.items():
            out = []
            for k, (x, y, _, _) in enumerate(doors):
                m = metatile(prg, room, x, y)
                s = f"{k}:{m:03X}/{tile_type(prg, m)}"
                if 0x440 <= m < 0x600:
                    o = m - 0x440
                    s += f"[${0x62C2 + (o >> 3):04X}.{o & 7} -> {tile_type(prg, m + 0x1C0)}]"
                out.append(s)
            print(f"{room:02X}: " + " ".join(out))
        return
    if sys.argv[1:] == ["check"]:
        for room, doors in rooms.items():
            for k, (x, y, to, door) in enumerate(doors):
                back = rooms.get(to, [])
                if door >= len(back) or back[door][2:] != (room, k):
                    print(f"room {room:02X} door {k} ({x},{y}) -> {to:02X}.{door} does not lead back")
        return
    for room, doors in rooms.items():
        print(f"{room:02X}: " + "  ".join(f"({x},{y})->{to:02X}.{door}" for x, y, to, door in doors))
    print(f"{len(rooms)} rooms, {sum(len(d) for d in rooms.values())} doors")


if __name__ == "__main__":
    main()
