"""Build the explored-rooms map layout (frontend/map/rooms.inc). Developer tool.

The game has no floor plan: its doors are portals (symbols/rooms.md). This
tool lays each area out as a connected map, the way a survival-horror pause
map draws a house: rooms placed so that linked doors face each other, with a
drawn corridor between them that the game does not have.

Room shapes are read from the player's PRG, not stored: the walkable floor
(every 16-pixel tile whose type is not wall) reached from the room's doors,
with enclosed holes filled. frontend/map.c computes the same shapes at
startup with the same rules, so the file holds only our own data:

    page <n> <name>
    room <hex> <page> <x> <y>        tile position of the room's (0,0) on the page
    door <hex> <k> <N|S|W|E> <l> [stairs]
                                     the door's outward side, and the tiles from
                                     the door to its exit (the first tile off the
                                     floor); stairs: a staircase in the open floor
    link <hex> <k> <hex> <k> <x> <y> ...
                                     a corridor's corner tiles on the page, from
                                     the first door's exit to the second's

No ROM byte, room shape or image is written. Placement is deterministic.

    python tools/map_layout.py            write frontend/map/rooms.inc
    python tools/map_layout.py preview    also write build/maps/preview-<n>.png (needs Pillow)
"""
from collections import deque
from pathlib import Path
import heapq
import random
import sys

from cartridge import patched_prg
import rooms

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "frontend/map/rooms.inc"

# Areas, in the map screen's order, and the rooms on each. Rooms move only
# within their own area; links between areas are drawn as stairs or exits.
PAGES = [
    ("1st Floor", [0x00, 0x03, 0x0E, 0x1B, 0x1F, 0x20, 0x22, 0x31, 0x3A, 0x55]),
    ("2nd Floor", [0x04, 0x09, 0x0A, 0x0B, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x32, 0x34, 0x35, 0x3B, 0x3D,
                   0x3E, 0x43, 0x47, 0x49, 0x4B, 0x4C, 0x4D, 0x4E]),
    ("Courtyard", [0x02, 0x05, 0x06, 0x07, 0x08, 0x1A, 0x23, 0x24, 0x25, 0x27, 0x37, 0x38, 0x3C, 0x3F, 0x41]),
    ("East Wing", [0x01, 0x0D, 0x0F, 0x13, 0x1E, 0x21, 0x30, 0x42, 0x44, 0x45, 0x46]),
    ("Basement", [0x11, 0x12, 0x14, 0x1C, 0x1D, 0x28, 0x33, 0x39, 0x40, 0x48]),
    ("Dungeon", [0x0C, 0x15, 0x16, 0x17, 0x18]),
    ("Lake", [0x10]),
    ("Mamiya's Domain", [0x19]),
]

DIRS = [(0, -1), (0, 1), (-1, 0), (1, 0)]
NAME = {(0, -1): "N", (0, 1): "S", (-1, 0): "W", (1, 0): "E"}
WALL = 1
MARGIN = 2      # empty tiles kept around every room
BEND = 3        # a corridor's turn costs as much as three tiles
NEAR = 1        # and a tile beside a room or another corridor one more
TRIES = 24      # placements tried per area; the best is kept


# ---- Rooms from the PRG ----

def room_size(prg, room):
    """Tiles across and down: $8002 in bank 2 holds (screens across - 1, screens down - 1)."""
    s = rooms._byte(prg, 2, rooms._word(prg, 2, 0x8002) + room)
    return 16 * ((s >> 4) + 1), 16 * ((s & 15) + 1)


def floor(prg, room, doors):
    """The room's shape: non-wall tiles 4-connected to a door, holes filled.
    frontend/map.c (room_floor) follows the same rules."""
    w, h = room_size(prg, room)
    walk = [[rooms.tile_type(prg, rooms.metatile(prg, room, 16 * i, 16 * j)) != WALL for i in range(w)] for j in range(h)]
    keep = [[False] * w for _ in range(h)]
    todo = deque()
    for x, y, _, _ in doors:
        i, j = x >> 4, y >> 4
        if i < w and j < h and walk[j][i] and not keep[j][i]:
            keep[j][i] = True
            todo.append((i, j))
    while todo:
        i, j = todo.popleft()
        for dx, dy in DIRS:
            a, b = i + dx, j + dy
            if 0 <= a < w and 0 <= b < h and walk[b][a] and not keep[b][a]:
                keep[b][a] = True
                todo.append((a, b))
    # Holes: tiles off the floor that the outside cannot reach.
    out = [[False] * w for _ in range(h)]
    for j in range(h):
        for i in range(w):
            if (i in (0, w - 1) or j in (0, h - 1)) and not keep[j][i] and not out[j][i]:
                out[j][i] = True
                todo.append((i, j))
    while todo:
        i, j = todo.popleft()
        for dx, dy in DIRS:
            a, b = i + dx, j + dy
            if 0 <= a < w and 0 <= b < h and not keep[b][a] and not out[b][a]:
                out[b][a] = True
                todo.append((a, b))
    return {(i, j) for j in range(h) for i in range(w) if not out[j][i]}


def door_side(prg, room, cells, x, y):
    """(normal, tiles to the exit, stairs). The outward side is away from the one
    walkable tile beside the door; a staircase in the open takes the nearest edge."""
    c = (x >> 4, y >> 4)
    w, h = room_size(prg, room)
    inward = [d for d in DIRS if 0 <= c[0] + d[0] < w and 0 <= c[1] + d[1] < h
              and rooms.tile_type(prg, rooms.metatile(prg, room, x + 16 * d[0], y + 16 * d[1])) != WALL]
    stairs = len(inward) != 1
    if not stairs:
        n = (-inward[0][0], -inward[0][1])
    else:
        best = None
        for d in DIRS:
            k = 1
            while (c[0] + d[0] * k, c[1] + d[1] * k) in cells:
                k += 1
            if best is None or k < best[0]:
                best = (k, d)
        n = best[1]
    k = 0
    while (c[0] + n[0] * k, c[1] + n[1] * k) in cells:
        k += 1
    return n, k, stairs


# ---- Placement ----

def astar(s, ns, t, nt, blocked, used, limit=6000, near=frozenset()):
    """A corridor from exit s (leaving along ns) to exit t (arriving against nt).
    Tiles in near (beside a room or another corridor) cost a little more, so
    corridors keep clear of walls and of each other where they can."""
    if s == t:
        return [s], 0
    pq = [(abs(s[0] - t[0]) + abs(s[1] - t[1]), 0, s, ns)]
    best = {(s, ns): 0}
    prev = {}
    while pq and limit:
        limit -= 1
        _, g, c, d = heapq.heappop(pq)
        if c == t:
            path, k = [c], (c, d)
            while k in prev:
                k = prev[k]
                path.append(k[0])
            return path[::-1], g
        for nd in DIRS:
            if nd == (-d[0], -d[1]):
                continue
            n = (c[0] + nd[0], c[1] + nd[1])
            if n in blocked and n != t:
                continue
            cost = g + 1 + (BEND if nd != d else 0) + (4 if n in used else 0) + (NEAR if n in near else 0)
            if n == t and nd != (-nt[0], -nt[1]):
                cost += BEND
            if best.get((n, nd), 1e9) <= cost:
                continue
            best[(n, nd)] = cost
            prev[(n, nd)] = (c, d)
            heapq.heappush(pq, (cost + abs(n[0] - t[0]) + abs(n[1] - t[1]), cost, n, nd))
    return None


class Area:
    def __init__(self, rs, doors, cells, side):
        self.rs = rs
        self.cells = {r: cells[r] for r in rs}
        self.side = side
        # Links both ways within the area; one-way doors (falls, traps) are not corridors.
        self.links = []
        for a in rs:
            for ka, (_, _, b, kb) in enumerate(doors[a]):
                if b in self.cells and (a, ka) < (b, kb) and kb < len(doors[b]) and doors[b][kb][2:] == (a, ka):
                    self.links.append((a, ka, b, kb))
        self.adj = {r: [] for r in rs}
        for a, ka, b, kb in self.links:
            self.adj[a].append((ka, b, kb))
            self.adj[b].append((kb, a, ka))
        self.door = {}
        for r in rs:
            for k, (x, y, _, _) in enumerate(doors[r]):
                self.door[(r, k)] = (x >> 4, y >> 4)

    def exit(self, r, k, o):
        c = self.door[(r, k)]
        n, l, _ = self.side[(r, k)]
        return (c[0] + o[0] + n[0] * l, c[1] + o[1] + n[1] * l), n

    def place(self, rng, gap, topn=8, win=36):
        pos, occ, flo = {}, set(), set()

        def add(r, o):
            pos[r] = o
            for c in self.cells[r]:
                flo.add((c[0] + o[0], c[1] + o[1]))
                for dx in range(-MARGIN, MARGIN + 1):
                    for dy in range(-MARGIN, MARGIN + 1):
                        occ.add((c[0] + o[0] + dx, c[1] + o[1] + dy))

        def free(r, o):
            return all((c[0] + o[0], c[1] + o[1]) not in occ for c in self.cells[r])

        def estimate(r, o):
            total = 0
            for k, b, kb in self.adj[r]:
                if b in pos:
                    (ea, na), (eb, nb) = self.exit(r, k, o), self.exit(b, kb, pos[b])
                    ia = (ea[0] + na[0] * gap, ea[1] + na[1] * gap)
                    ib = (eb[0] + nb[0] * gap, eb[1] + nb[1] * gap)
                    vx, vy = eb[0] - ea[0], eb[1] - ea[1]
                    away = (na[0] * vx + na[1] * vy < 0) + (nb[0] * -vx + nb[1] * -vy < 0)
                    total += abs(ia[0] - ib[0]) + abs(ia[1] - ib[1]) + 6 * away
            return total

        def routed(r, o):
            mine = {(c[0] + o[0], c[1] + o[1]) for c in self.cells[r]}
            total = 0
            for k, b, kb in self.adj[r]:
                if b in pos:
                    (ea, na), (eb, nb) = self.exit(r, k, o), self.exit(b, kb, pos[b])
                    if ea in flo or ea in mine or eb in flo or eb in mine:
                        return 1e9
                    res = astar(ea, na, eb, nb, flo | mine, set(), limit=3000)
                    if not res:
                        return 1e9
                    total += res[1]
            return total

        remaining, parts = set(self.rs), []
        while remaining:
            seed = max(remaining, key=lambda r: (len(self.adj[r]), len(self.cells[r]), r))
            add(seed, (0, 0))
            remaining.discard(seed)
            part = [seed]
            while True:
                cand = [r for r in remaining if any(b in pos for _, b, _ in self.adj[r])]
                if not cand:
                    break
                cand.sort(key=lambda r: (-sum(1 for _, b, _ in self.adj[r] if b in pos), -len(self.cells[r]), r))
                r = cand[0] if rng.random() < 0.6 or len(cand) == 1 else cand[rng.randrange(min(3, len(cand)))]
                want = []
                for k, b, kb in self.adj[r]:
                    if b in pos:
                        eb, nb = self.exit(b, kb, pos[b])
                        c = self.door[(r, k)]
                        n, l, _ = self.side[(r, k)]
                        meet = (eb[0] + nb[0] * (2 * gap + 1), eb[1] + nb[1] * (2 * gap + 1))
                        want.append((meet[0] - c[0] - n[0] * l, meet[1] - c[1] - n[1] * l))
                cx = round(sum(t[0] for t in want) / len(want))
                cy = round(sum(t[1] for t in want) / len(want))
                spots = sorted((estimate(r, (cx + dx, cy + dy)) + 0.01 * (abs(dx) + abs(dy)), dx, dy)
                               for dx in range(-win, win + 1) for dy in range(-win, win + 1))
                frees = []
                for _, dx, dy in spots:
                    if free(r, (cx + dx, cy + dy)):
                        frees.append((cx + dx, cy + dy))
                        if len(frees) >= topn:
                            break
                if not frees:
                    sys.exit(f"Room {r:02X}: no free spot within {win} tiles.")
                add(r, min(frees, key=lambda o: routed(r, o)))
                remaining.discard(r)
                part.append(r)
            parts.append(part)
        # Areas in several pieces (joined through other areas): side by side.
        if len(parts) > 1:
            def box(part):
                xs = [c[0] + pos[r][0] for r in part for c in self.cells[r]]
                ys = [c[1] + pos[r][1] for r in part for c in self.cells[r]]
                return min(xs), min(ys), max(xs), max(ys)
            _, top, right, _ = box(parts[0])
            x = right + 6
            for part in parts[1:]:
                a0, b0, a1, _ = box(part)
                for r in part:
                    pos[r] = (pos[r][0] - a0 + x, pos[r][1] - b0 + top)
                x += a1 - a0 + 6
        return pos

    def route(self, pos):
        flo = {(c[0] + o[0], c[1] + o[1]) for r, o in pos.items() for c in self.cells[r]}
        used, routes, score = set(), [], 0
        near = set()
        for c in flo:
            for dx, dy in DIRS:
                near.add((c[0] + dx, c[1] + dy))
        order = sorted(self.links, key=lambda e: (sum(abs(u - v) for u, v in zip(self.exit(e[0], e[1], pos[e[0]])[0],
                                                                                 self.exit(e[2], e[3], pos[e[2]])[0])), e))
        for a, ka, b, kb in order:
            (ea, na), (eb, nb) = self.exit(a, ka, pos[a]), self.exit(b, kb, pos[b])
            res = astar(ea, na, eb, nb, flo, used, limit=60000, near=near)
            if not res:
                routes.append((a, ka, b, kb, None))
                score += 200
                continue
            used.update(res[0])
            for c in res[0]:
                for dx, dy in DIRS:
                    near.add((c[0] + dx, c[1] + dy))
            routes.append((a, ka, b, kb, res[0]))
            score += res[1]
        xs = [c[0] for c in flo]
        ys = [c[1] for c in flo]
        return routes, score + 0.03 * (max(xs) - min(xs)) * (max(ys) - min(ys))


def corners(path):
    """The path's first and last tiles and every turn."""
    out = [path[0]]
    for a, b, c in zip(path, path[1:], path[2:]):
        if (b[0] - a[0], b[1] - a[1]) != (c[0] - b[0], c[1] - b[1]):
            out.append(b)
    if len(path) > 1:
        out.append(path[-1])
    return out


def main():
    prg = patched_prg()
    doors = rooms.door_lists(prg)
    cells, side = {}, {}
    for _, rs in PAGES:
        for r in rs:
            cells[r] = floor(prg, r, doors[r])
            for k, (x, y, _, _) in enumerate(doors[r]):
                side[(r, k)] = door_side(prg, r, cells[r], x, y)
    lines = ["# Explored-rooms map layout (docs/map.md), written by tools/map_layout.py.",
             "# Room shapes come from the player's ROM at startup; this file holds positions and corridors.",
             "# page <n> <name>",
             "# room <hex> <page> <x> <y>: tile position of the room's (0,0) on the page",
             "# door <hex> <k> <N|S|W|E> <tiles to the exit> [stairs]",
             "# link <hex> <k> <hex> <k> <x> <y> ...: a corridor's corner tiles, exit to exit", ""]
    previews, unrouted = [], 0
    for n, (name, rs) in enumerate(PAGES):
        area = Area(rs, doors, cells, side)
        best = None
        for t in range(TRIES if len(rs) > 1 else 1):
            pos = area.place(random.Random(1000 * n + t), 1 if t % 3 else 2)
            routes, score = area.route(pos)
            if best is None or score < best[0]:
                best = (score, pos, routes)
        _, pos, routes = best
        # The page starts at its top-left floor tile.
        x0 = min(c[0] + o[0] for r, o in pos.items() for c in cells[r])
        y0 = min(c[1] + o[1] for r, o in pos.items() for c in cells[r])
        pos = {r: (o[0] - x0, o[1] - y0) for r, o in pos.items()}
        lines.append(f"page {n} {name}")
        for r in sorted(rs):
            lines.append(f"room {r:02X} {n} {pos[r][0]} {pos[r][1]}")
            for k in range(len(doors[r])):
                d, l, stairs = side[(r, k)]
                lines.append(f"door {r:02X} {k} {NAME[d]} {l}" + (" stairs" if stairs else ""))
        for a, ka, b, kb, path in sorted(routes, key=lambda e: e[:4]):
            if path is None:
                unrouted += 1
                continue
            pts = " ".join(f"{p[0] - x0} {p[1] - y0}" for p in corners(path))
            lines.append(f"link {a:02X} {ka} {b:02X} {kb} {pts}")
        lines.append("")
        previews.append((name, pos, routes, x0, y0))
        print(f"{name}: {len(rs)} rooms, {len(area.links)} corridors, score {best[0]:.0f}")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    body = "".join(f'"{line}\\n"\n' for line in lines)
    OUT.write_text("/* Generated by tools/map_layout.py; parsed by frontend/map.c. */\n" + body,
                   encoding="utf-8", newline="\n")
    print(f"{OUT.relative_to(ROOT)}: {sum(len(r) for _, r in PAGES)} rooms, {unrouted} corridors not routed")
    if sys.argv[1:] == ["preview"]:
        draw_previews(previews, cells, side, doors)


def draw_previews(previews, cells, side, doors, k=6):
    from PIL import Image, ImageDraw
    out = ROOT / "build/maps"
    out.mkdir(parents=True, exist_ok=True)
    for n, (name, pos, routes, x0, y0) in enumerate(previews):
        flo = {(c[0] + o[0] - x0, c[1] + o[1] - y0) for r, o in pos.items() for c in cells[r]}
        w = max(c[0] for c in flo) + 3
        h = max(c[1] for c in flo) + 3
        im = Image.new("RGB", ((w + 2) * k, (h + 2) * k + 14))
        g = ImageDraw.Draw(im)
        g.text((4, 2), name, fill=(255, 255, 0))

        def X(c):
            return (c[0] + 1) * k

        def Y(c):
            return (c[1] + 1) * k + 14
        for *_, path in routes:
            for a, b in zip(path or [], (path or [])[1:]):
                a, b = (a[0] - x0, a[1] - y0), (b[0] - x0, b[1] - y0)
                g.line([X(a) + k // 2, Y(a) + k // 2, X(b) + k // 2, Y(b) + k // 2], fill=(84, 84, 84), width=k // 2)
        for c in flo:
            g.rectangle([X(c), Y(c), X(c) + k - 1, Y(c) + k - 1], fill=(84, 84, 84))
        for r, o in pos.items():
            o = (o[0] - x0, o[1] - y0)
            i, j = min(cells[r], key=lambda c: (c[1], c[0]))
            g.text((X((i + o[0], j + o[1])) + 2, Y((i + o[0], j + o[1])) + 2), f"{r:02X}", fill=(255, 255, 255))
            for kk in range(len(doors[r])):
                d, l, stairs = side[(r, kk)]
                c = (doors[r][kk][0] >> 4, doors[r][kk][1] >> 4)
                b = (c[0] + o[0] + d[0] * (l - 1), c[1] + o[1] + d[1] * (l - 1))
                col = (0, 200, 255) if stairs else (255, 220, 0)
                if d[1]:
                    yy = Y(b) + (k - 1 if d[1] > 0 else 0)
                    g.line([X(b), yy, X(b) + k - 1, yy], fill=col, width=2)
                else:
                    xx = X(b) + (k - 1 if d[0] > 0 else 0)
                    g.line([xx, Y(b), xx, Y(b) + k - 1], fill=col, width=2)
        im.save(out / f"preview-{n}.png")
    print(f"previews in {out.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
