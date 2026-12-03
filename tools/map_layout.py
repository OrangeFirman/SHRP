"""Build the explored-rooms map layout (frontend/map/rooms.inc). Developer tool.

The game has no global floor plan (symbols/rooms.md), so room positions and
outlines are taken from StarFighters76's area maps on GameFAQs, saved by hand
in build/maps as sweet-home-map-<id>.gif/png (never committed). The door
lists come from the player's PRG (tools/rooms.py). The maps are drawn at
14/16 of the game's scale, so the game's door tiles land on the maps' door
squares. That places every room's own coordinates on its page.

Output, per room: its page, the page position of its local (0,0) in game
pixels, and its outline as 16-pixel tiles. No map image or ROM byte is written.
The file is text, one C string literal per line, so frontend/map.c compiles
it in and parses it at startup.

    pip install numpy scipy pillow
    python tools/map_layout.py            write frontend/map/rooms.inc
    python tools/map_layout.py preview    also write build/maps/preview.png
"""
from pathlib import Path
import sys

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

from cartridge import patched_prg
import rooms

ROOT = Path(__file__).resolve().parents[1]
MAPS = ROOT / "build/maps"
OUT = ROOT / "frontend/map/rooms.inc"
SC = 14 / 16      # fan-map pixels per game pixel
TILE = 14         # fan-map pixels per 16-pixel tile

# Pages in menu order, with each fan map's room pieces (found by pieces(),
# numbered top to bottom) matched to game rooms. Matching notes: symbols/rooms.md.
PAGES = [
    ("1st Floor", 18726, {0: 0x3A, 1: 0x1B, 2: 0x31, 3: 0x22, 4: 0x00, 5: 0x03, 6: 0x20, 7: 0x0E, 8: 0x1F, 9: 0x55}),
    ("2nd Floor", 18725, {0: 0x43, 1: 0x3D, 2: 0x09, 3: 0x2C, 4: 0x4B, 5: 0x34, 6: 0x49, 7: 0x4E, 8: 0x2E, 9: 0x47,
                          10: 0x35, 11: 0x04, 12: 0x2F, 13: 0x4C, 14: 0x32, 15: 0x4D, 16: 0x3B, 17: 0x3E, 18: 0x2B,
                          19: 0x2D, 20: 0x0A, 21: 0x0B, 22: 0x2A, 23: 0x29}),
    ("Courtyard", 18723, {0: 0x08, 1: 0x3C, 2: 0x07, 3: 0x06, 4: 0x3F, 5: 0x41, 6: 0x23, 7: 0x02, 8: 0x37, 9: 0x38,
                          10: 0x27, 11: 0x05, 12: 0x1A, 13: 0x25, 14: 0x24}),
    ("East Wing", 18724, {0: 0x01, 1: 0x42, 2: 0x44, 3: 0x45, 4: 0x1E, 5: 0x0D, 6: 0x0F, 7: 0x13, 8: 0x21, 9: 0x46,
                          10: 0x30}),
    ("Basement", 18722, {0: 0x14, 1: 0x11, 2: 0x48, 3: 0x39, 4: 0x1C, 5: 0x28, 6: 0x33, 7: 0x40, 8: 0x1D, 9: 0x12}),
    ("Dungeon", 18729, {0: 0x17, 1: 0x16, 2: 0x0C, 3: 0x15, 4: 0x18}),
    ("Lake", 18727, {0: 0x10}),
    ("Mamiya's Domain", 18728, {0: 0x19}),
]


def load(map_id):
    found = sorted(MAPS.glob(f"sweet-home-map-{map_id}.*"))
    if not found:
        sys.exit(f"Missing {MAPS}/sweet-home-map-{map_id}.gif (see docs/map.md).")
    return np.asarray(Image.open(found[0]).convert("RGB")).astype(int)


def door_squares(a):
    """Centres of the black 15-pixel door squares."""
    solid = ndimage.binary_erosion((a < 60).all(axis=2), structure=np.ones((5, 5)))
    lab, _ = ndimage.label(solid)
    out = []
    for sl in ndimage.find_objects(lab):
        h, w = sl[0].stop - sl[0].start + 4, sl[1].stop - sl[1].start + 4
        if 12 <= w <= 20 and 12 <= h <= 20:
            out.append(((sl[1].start + sl[1].stop) / 2, (sl[0].start + sl[0].stop) / 2))
    return out


def pieces(a, min_area=2000):
    """Room drawings: solid non-white regions (thin arrow lines removed)."""
    solid = ndimage.binary_erosion(~(a > 235).all(axis=2), structure=np.ones((5, 5)))
    lab, _ = ndimage.label(solid)
    out = []
    for i, sl in enumerate(ndimage.find_objects(lab)):
        if (lab[sl] == i + 1).sum() >= min_area:
            out.append(([sl[1].start - 2, sl[0].start - 2, sl[1].stop + 2, sl[0].stop + 2], i + 1))
    return out, lab


def place(box, doors, squares, crop, tol=4):
    """Offset of the room's (0,0) on the map: the alignment of its doors with
    the squares that keeps every door inside the drawing and matches most."""
    inside = [s for s in squares if box[0] - 4 <= s[0] <= box[2] + 4 and box[1] - 4 <= s[1] <= box[3] + 4]

    def door_at(o, d):
        return o[0] + SC * (d[0] + 8), o[1] + SC * (d[1] + 8)

    def within(o):
        return sum(box[0] - 8 <= x <= box[2] + 8 and box[1] - 8 <= y <= box[3] + 8 for x, y in (door_at(o, d) for d in doors))

    best = None
    for a in doors:
        for q in inside:
            o = (q[0] - SC * (a[0] + 8), q[1] - SC * (a[1] + 8))
            hits = sum(any(abs(s[0] - x) <= tol and abs(s[1] - y) <= tol for s in inside) for x, y in (door_at(o, d) for d in doors))
            key = (within(o), hits)
            if best is None or key > best[0]:
                best = (key, o)
    if best and best[0][1]:
        return best[1], best[0][1]
    # No door square drawn: start from the usual crop and pull doors inside.
    o = [box[0] - crop[0], box[1] - crop[1]]
    for d in doors:
        x, y = door_at(o, d)
        o[0] -= max(0, x - (box[2] - 8))
        o[1] -= max(0, y - (box[3] - 8))
    return tuple(o), 0


def outline(mask, box, o):
    cells = []
    i0, i1 = int(np.floor((box[0] - o[0]) / TILE)) - 1, int(np.ceil((box[2] - o[0]) / TILE)) + 1
    j0, j1 = int(np.floor((box[1] - o[1]) / TILE)) - 1, int(np.ceil((box[3] - o[1]) / TILE)) + 1
    for j in range(j0, j1):
        for i in range(i0, i1):
            x, y = int(o[0] + TILE * i), int(o[1] + TILE * j)
            if 0 <= x and 0 <= y and x + TILE <= mask.shape[1] and y + TILE <= mask.shape[0] and mask[y:y + TILE, x:x + TILE].mean() > 0.5:
                cells.append((i, j))
    return cells


def fill_holes(cells):
    """Tiles enclosed by the room (furniture drawn dark on the fan maps) are floor."""
    i0, j0 = min(i for i, _ in cells), min(j for _, j in cells)
    grid = np.zeros((max(j for _, j in cells) - j0 + 1, max(i for i, _ in cells) - i0 + 1), bool)
    for i, j in cells:
        grid[j - j0, i - i0] = True
    filled = ndimage.binary_fill_holes(grid)
    return cells + [(i + i0, j + j0) for j, i in zip(*np.nonzero(filled & ~grid))]


def main():
    doors = rooms.door_lists(patched_prg())
    lines = ["# Explored-rooms map layout (docs/map.md), written by tools/map_layout.py.",
             "# Room positions and outlines after StarFighters76's Sweet Home area maps (GameFAQs).",
             "# page <n> <name>",
             "# room <hex> <page> <x> <y>: page position of the room's (0,0) in game pixels",
             "# then <tile x> <tile y> <cells>: one outline row, '#' inside, '.' outside", ""]
    preview = []
    placed = set()
    for n, (name, map_id, match) in enumerate(PAGES):
        a = load(map_id)
        squares = door_squares(a)
        found, lab = pieces(a)
        if len(found) != len(match):
            sys.exit(f"{name}: found {len(found)} room drawings, expected {len(match)}.")
        lines.append(f"page {n} {name}")
        placements = []
        for k, room in match.items():
            box, label = found[k]
            o, hits = place(box, doors[room], squares, (27.5, 13.5))
            mask = ndimage.binary_dilation(lab == label, structure=np.ones((5, 5)))
            cells = outline(mask, box, o)
            # A door tile belongs to its room even where the drawing's edge
            # falls just short of it (stairs, fireplaces, thin walls).
            cells += [(x // 16, y // 16) for x, y, _, _ in doors[room] if (x // 16, y // 16) not in cells]
            cells = fill_holes(cells)
            placements.append((room, o, cells, hits))
        # Page coordinates start at the top-left room tile.
        left = min(o[0] / SC + 16 * i for _, o, cells, _ in placements for i, _ in cells)
        top = min(o[1] / SC + 16 * j for _, o, cells, _ in placements for _, j in cells)
        for room, o, cells, hits in sorted(placements):
            if room in placed:
                sys.exit(f"Room {room:02X} placed twice.")
            placed.add(room)
            x, y = round(o[0] / SC - left), round(o[1] / SC - top)
            lines.append(f"room {room:02X} {n} {x} {y}" + ("" if hits else "  # no door drawn; position estimated"))
            rows = {}
            for i, j in cells:
                rows.setdefault(j, set()).add(i)
            for j in sorted(rows):
                i0, i1 = min(rows[j]), max(rows[j])
                lines.append(f"  {i0} {j} " + "".join("#" if i in rows[j] else "." for i in range(i0, i1 + 1)))
            preview.append((n, room, x, y, cells))
        lines.append("")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    body = "".join(f'"{line}\\n"\n' for line in lines)
    OUT.write_text("/* Generated by tools/map_layout.py; parsed by frontend/map.c. */\n" + body,
                   encoding="utf-8", newline="\n")
    real = {r for r, d in doors.items() if not (len(d) == 1 and d[0][:4] == (80, 400, 0, 0))}
    print(f"{OUT.relative_to(ROOT)}: {len(placed)} rooms on {len(PAGES)} pages; not placed: "
          + (" ".join(f"{r:02X}" for r in sorted(real - placed)) or "none"))
    if sys.argv[1:] == ["preview"]:
        draw_preview(preview, doors)


def draw_preview(preview, doors):
    T = 6
    sheets = []
    for n, (name, _, _) in enumerate(PAGES):
        items = [p for p in preview if p[0] == n]
        w = max(x // 16 + i for _, _, x, _, c in items for i, _ in c) + 2
        h = max(y // 16 + j for _, _, _, y, c in items for _, j in c) + 2
        im = Image.new("RGB", (w * T, h * T), (16, 14, 20))
        g = ImageDraw.Draw(im)
        for k, (_, room, x, y, cells) in enumerate(items):
            for i, j in cells:
                g.rectangle([(x / 16 + i) * T, (y / 16 + j) * T, (x / 16 + i + 1) * T - 1, (y / 16 + j + 1) * T - 1],
                            fill=(70 + 25 * (k % 3), 60 + 20 * (k % 2), 90))
            for d in doors[room]:
                g.rectangle([(x + d[0]) / 16 * T, (y + d[1]) / 16 * T, (x + d[0]) / 16 * T + T - 1, (y + d[1]) / 16 * T + T - 1], fill=(220, 40, 35))
            i, j = min(cells, key=lambda c: (c[1], c[0]))
            g.text(((x / 16 + i) * T + 3, (y / 16 + j) * T + 2), f"{room:02X}", fill=(250, 210, 120))
        g.text((4, 2), name, fill=(255, 255, 255))
        sheets.append(im)
    width = 1600
    x = y = row = 0
    spots = []
    for im in sheets:
        if x + im.width > width:
            x, y, row = 0, y + row + 8, 0
        spots.append((x, y))
        x, row = x + im.width + 8, max(row, im.height)
    sheet = Image.new("RGB", (width, y + row))
    for im, p in zip(sheets, spots):
        sheet.paste(im, p)
    sheet.save(MAPS / "preview.png")
    print(f"{(MAPS / 'preview.png').relative_to(ROOT)}")


if __name__ == "__main__":
    main()
