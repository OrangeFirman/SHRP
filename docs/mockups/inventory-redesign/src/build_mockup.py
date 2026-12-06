"""Sweet Home inventory (Item command) redesign mockup, composed at native UI pixels (640x360, 3x = 1920x1080).

Run from this folder:  python3 build_mockup.py
Writes ../inventory-<frame>-1x.png and ../inventory-<frame>-1080p.png for the frames browse, give and compact.
All art here is our own except field.png (a game frame used as the dimmed backdrop; keep it out of release packages).
"""
import json
from PIL import Image

W, H = 640, 360
FONT = json.load(open('font.json'))
TOOL_ICONS = json.load(open('icons.json'))

# Colours, as in the battle mockup. NES index noted; use fe_color() with the index, not these RGB values.
BLACK = (0, 0, 0)            # 0x0f
WHITE = (255, 255, 255)      # 0x30
LIGHT = (174, 174, 174)      # 0x10
GRAY = (110, 110, 110)       # 0x00 (approx)
DARK = (60, 60, 60)          # 0x2d (approx) empty-slot outline
BLUE = (102, 161, 255)       # 0x21 active character, valid targets
GREEN = (54, 246, 51)        # 0x2a HP ok
YELLOW = (232, 173, 0)       # 0x28 HP hurt (approx)
RED = (214, 40, 24)          # 0x16 HP low
ACCENT = (255, 139, 51)      # 0x27 (approx) "in use" effect
FOCUS_BG = (8, 16, 140)      # 0x02 focus fill
TOOL_COL = [(0xef, 0x94, 0x50), (0x81, 0xc6, 0x9b), (0x85, 0xbb, 0xdc), (0xcd, 0x9b, 0xcb), (0xe4, 0xc3, 0x66)]

img = px = None

def new_frame():
    global img, px
    img = Image.new('RGB', (W, H), BLACK)
    px = img.load()
    # Backdrop: the frozen field, dimmed to 35% and half desaturated. Side panels are hidden while Items is open.
    field = Image.open('field.png').convert('RGB')
    fp = field.load()
    for y in range(field.height):
        for x in range(field.width):
            r, g, b = fp[x, y]
            l = (r * 30 + g * 59 + b * 11) // 100
            r, g, b = (r + l) // 2, (g + l) // 2, (b + l) // 2
            fp[x, y] = (r * 35 // 100, g * 35 // 100, b * 35 // 100)
    img.paste(field, (196, 60))

def put(x, y, c):
    if 0 <= x < W and 0 <= y < H: px[x, y] = c

def get(x, y): return px[x, y]

def fill(x, y, w, h, c):
    for j in range(y, y + h):
        for i in range(x, x + w): put(i, j, c)

def rect(x, y, w, h, c):
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c); fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c)

def dotted_rect(x, y, w, h, c):
    for i in range(x, x + w):
        if (i - x) % 2 == 0: put(i, y, c); put(i, y + h - 1, c)
    for j in range(y, y + h):
        if (j - y) % 2 == 0: put(x, j, c); put(x + w - 1, j, c)

def dashed_rect(x, y, w, h, c):
    for i in range(x, x + w):
        if (i - x) % 4 < 2: put(i, y, c); put(i, y + h - 1, c)
    for j in range(y, y + h):
        if (j - y) % 4 < 2: put(x, j, c); put(x + w - 1, j, c)

# ---------- window tiles ($FB corner, $FC horizontal, $FD vertical) ----------
def tile_corner(x, y, c=WHITE): fill(x + 2, y + 2, 4, 4, c)
def tile_h(x, y, c=WHITE): fill(x, y + 3, 8, 2, c)
def tile_v(x, y, c=WHITE): fill(x + 3, y, 2, 8, c)

def window(x, y, w, h):
    fill(x, y, w, h, BLACK)
    for i in range(x + 8, x + w - 8, 8): tile_h(i, y); tile_h(i, y + h - 8)
    for j in range(y + 8, y + h - 8, 8): tile_v(x, j); tile_v(x + w - 8, j)
    for cx, cy in ((x, y), (x + w - 8, y), (x, y + h - 8), (x + w - 8, y + h - 8)): tile_corner(cx, cy)

# ---------- Clear font, 8 px cells ----------
def text(x, y, s, c=WHITE):
    for k, ch in enumerate(s):
        g = FONT['clear'].get(ch)
        if not g: continue
        gw = max(len(r) for r in g)
        ox = x + 8 * k + (8 - gw) // 2
        for r, row in enumerate(g):
            for b, v in enumerate(row):
                if v == '#': put(ox + b, y + r, c)
    return 8 * len(s)

def tw(s): return 8 * len(s)

def titled_window(x, y, w, h, title):
    window(x, y, w, h)
    fill(x + 12, y, tw(title) + 8, 8, BLACK)
    text(x + 16, y, title)

def scale(c, k): return tuple(int(v * k) for v in c)

# ---------- 10x10 icons: tools (existing, frontend/wide.c) and item categories (new) ----------
def tool_icon(x, y, i, k=1.0):
    for j in range(10):
        for b in range(10):
            ch = TOOL_ICONS[i][j][b]
            col = {'#': (0xff, 0xf6, 0xd8), '=': (0x80, 0x75, 0x68), '+': TOOL_COL[i], 'o': (0xed, 0x9c, 0x52)}.get(ch)
            if col: put(x + b, y + j, scale(col, k))

# New category icons, same 10x10 grid and key as the tool icons: '=' outline, '#' highlight, '+' category colour.
CAT_COL = {'weapon': (0xbc, 0xc4, 0xd0), 'medicine': (0xe0, 0x60, 0x60), 'object': (0xb8, 0x80, 0x48),
           'paper': (0xe4, 0xd0, 0x98), 'light': (0xf0, 0xb0, 0x50)}
CAT_ICONS = {
 'weapon': ["........==", ".......=#=", "......=#+=", ".....=#+=.", "..=.=#+=..", "..==#+=...",
            "...=+=....", "..=+==....", ".=+=.=....", "=+=......."],
 'medicine': ["...====...", "...=##=...", "....==....", "..======..", ".=##++++=.", ".=#++#++=.",
              ".=++###+=.", ".=+++#++=.", ".=++++++=.", "..======.."],
 'object': ["..........", "..======..", ".=######=.", "=++++++++=", "=+==++==+=", "=++++++++=",
            "=+++==+++=", "=++++++++=", "==========", ".........."],
 'paper': [".=======..", ".=####=+=.", ".=#++++++=", ".=#=====+=", ".=+++++++=", ".=+=====+=",
           ".=+++++++=", ".=+====++=", ".=+++++++=", ".=========="[:10]],
 'light': ["....#.....", "...#+#....", "...#+#....", "....=.....", "...====...", "...=##=...",
           "...=#+=...", "...=#+=...", "..======..", ".========."],
}

def cat_icon(x, y, cat, k=1.0):
    for j, row in enumerate(CAT_ICONS[cat]):
        for b, ch in enumerate(row):
            col = {'#': (0xff, 0xf6, 0xd8), '=': (0x80, 0x75, 0x68), '+': CAT_COL[cat]}.get(ch)
            if col: put(x + b, y + j, scale(col, k))

# Stand-in for the game's item symbol tiles ($F1-$F3, $F5, $F6, $CC). The runtime draws the real tile.
SYMBOL = ["..#....", ".#.#...", ".#.#...", "..#....", ".###...", ".#.#...", ".###..."]
def symbol(x, y, c):
    for r, row in enumerate(SYMBOL):
        for b, v in enumerate(row):
            if v == '#': put(x + b, y + r, c)

CURSOR = [".#......", ".##.....", ".###....", ".####...", ".###....", ".##.....", ".#......", "........"]   # G_RIGHT
def cursor(x, y, c=WHITE):
    for r, row in enumerate(CURSOR):
        for b, v in enumerate(row):
            if v == '#': put(x + b, y + r, c)

# Button glyph stand-in: an 11x11 disc with the letter. The runtime uses draw.c's glyph for the bound button.
def button(x, y, letter, c=LIGHT):
    for j in range(11):
        for i in range(11):
            if (i - 5) ** 2 + (j - 5) ** 2 <= 30: put(x + i, y + j, c)
    g = FONT['clear'][letter]
    gw = max(len(r) for r in g)
    ox = x + (11 - gw) // 2
    for r, row in enumerate(g):
        for b, v in enumerate(row):
            if v == '#': put(ox + b, y + 2 + r, BLACK)

def hints(cx, y, items):
    """Centre a row of (letter, label, enabled) hints on cx."""
    widths = [11 + 4 + tw(l) for _, l, _ in items]
    total = sum(widths) + 16 * (len(items) - 1)
    x = cx - total // 2
    for (letter, label, on), w in zip(items, widths):
        button(x, y - 2, letter, LIGHT if on else DARK)
        text(x + 15, y, label, WHITE if on else GRAY)
        x += w + 16

# ---------- data ----------
# Item: (short name as the game's tiles print it, category, long name, description, symbol?)
# Long names and descriptions are placeholders, except where noted in SPEC.md.
ITEMS = {
 'Lighter': ('Lighter', 'tool', 'Lighter', "Kazuo's lighter."),
 '+Kit': ('+Kit', 'tool', 'First-aid kit', "Akiko's kit."),
 'Camera': ('Camera', 'tool', 'Camera', "Taro's camera."),
 'Vacuum': ('Vacuum', 'tool', 'Vacuum', "Asuka's vacuum."),
 'Key': ('Key', 'tool', 'Master key', "Emi's key."),
 'Wax': ('Wax', 'light', 'Wax Candle', "A stub of wax candle. While it is lit, dark rooms show around the holder's group.", True),
 'Rope': ('Rope', 'object', 'Rope', 'A coil of rope.'),
 'Tonic': ('Tonic', 'medicine', 'Tonic', 'A small bottle of tonic.'),
 'Shovel': ('Shovel', 'object', 'Shovel', 'A garden shovel with a worn handle.'),
 'Wood': ('Wood', 'object', 'Wood', 'A plank of wood.'),
 'Photo': ('Photo', 'paper', 'Photo', 'An old photograph.'),
 'Diary': ('Diary', 'paper', 'Diary', 'A diary with a cracked leather cover.'),
 'Match': ('Match', 'light', 'Match', 'A box of matches.'),
 'Mace': ('Mace', 'weapon', 'Mace', 'A heavy flanged mace.'),
 'Club': ('Club', 'weapon', 'Club', 'A stout wooden club.'),
 'Shiv': ('Shiv', 'weapon', 'Shiv', 'A short blade.'),
}
TOOL_INDEX = {'Lighter': 0, '+Kit': 1, 'Camera': 2, 'Vacuum': 3, 'Key': 4}

# (name, character id, hp, max, [tool, carry1, carry2, weapon]); None = empty
FULL = [
 ('Kazuo', 0, 150, 150, ['Lighter', 'Wax', 'Rope', 'Mace']),
 ('Akiko', 1, 100, 100, ['+Kit', 'Tonic', None, None]),
 ('Taro', 2, 84, 120, ['Camera', 'Shovel', 'Wood', 'Club']),
 ('Asuka', 3, 38, 100, ['Vacuum', 'Photo', None, 'Shiv']),
 ('Emi', 4, 100, 100, ['Key', 'Diary', 'Match', None]),
]
SLOT_NAME = ['Signature tool', 'Carried', 'Carried', 'Weapon']

# ---------- geometry (relative to the panel) ----------
COLW, GAP, PAD = 80, 4, 16
CELL_H = 20
ROW_Y = [0, 26, 49, 75]          # tool | carry 1, carry 2 | weapon: 6 px gaps between the groups
GRID_H = ROW_Y[-1] + CELL_H      # 95
HEAD_Y = 14                      # name baseline row
GRID_Y = 34                      # grid top
DESC_LINES = 2

def panel_size(n):
    grid_w = n * COLW + (n - 1) * GAP
    w = max(grid_w + 2 * PAD, 352)
    h = GRID_Y + GRID_H + 10 + 12 + 11 + 11 * DESC_LINES + 8 + 14 + 10
    h = (h + 7) & ~7
    return w, h, grid_w

def item_icon(x, y, key, k=1.0):
    short, cat = ITEMS[key][0], ITEMS[key][1]
    if cat == 'tool': tool_icon(x, y, TOOL_INDEX[key], k)
    else: cat_icon(x, y, cat, k)

def cell(x, y, key, slot, state='normal', badge=None, k=1.0, ghost_key=None):
    """state: normal | focus | empty | target | source | dim"""
    if state == 'focus':
        fill(x, y, COLW, CELL_H, FOCUS_BG); rect(x, y, COLW, CELL_H, WHITE)
    elif state == 'target':
        rect(x, y, COLW, CELL_H, BLUE)
    elif state == 'source':
        dashed_rect(x, y, COLW, CELL_H, WHITE)
    elif key is None:
        dotted_rect(x, y, COLW, CELL_H, scale(DARK, k) if k < 1 else DARK)
    else:
        rect(x, y, COLW, CELL_H, scale(GRAY, k) if k < 1 else (52, 52, 52))
    show = ghost_key if ghost_key else key
    if show is None:
        lab = 'empty'
        if slot == 3: cat_icon(x + 4, y + 5, 'weapon', 0.3 * k)
        text(x + 18, y + 7, lab, scale(GRAY, k) if state != 'target' else scale(BLUE, 0.8))
        return
    kk = k * (0.45 if (ghost_key and state == 'source') else 1)
    item_icon(x + 4, y + 5, show, kk)
    short = ITEMS[show][0]
    col = WHITE if state in ('focus',) else (LIGHT if slot == 0 else WHITE)
    text(x + 18, y + 7, short, scale(col, kk))
    if len(ITEMS[show]) > 4 and ITEMS[show][4]:
        symbol(x + 18 + tw(short) + 1, y + 7, scale(col, kk))
    if badge == 'lit':      # in-use effect: warm pip, top right
        fill(x + COLW - 6, y + 3, 3, 3, ACCENT)
    if badge == 'new':      # picked up since Items was last closed
        fill(x + COLW - 6, y + 3, 3, 3, BLUE)

def wrap(s, n):
    out, line = [], ''
    for w in s.split():
        if len(line) + len(w) + (1 if line else 0) > n: out.append(line); line = w
        else: line = (line + ' ' + w) if line else w
    if line: out.append(line)
    return out

def draw_panel(party, active, focus, mode='browse', give=None, popover=None, badges=None,
               detail=None, hint_items=None, title='Items'):
    n = len(party)
    w, h, grid_w = panel_size(n)
    x0, y0 = (W - w) // 2, (H - h) // 2
    titled_window(x0, y0, w, h, title)
    gx = x0 + (w - grid_w) // 2
    badges = badges or {}
    focus_col, focus_slot = focus
    for c, (name, cid, hp, mx, slots) in enumerate(party):
        cx = gx + c * (COLW + GAP)
        # header: tool icon, name (0x21 for the active character), HP bar
        tool_icon(cx + 1, y0 + HEAD_Y - 1, cid)
        text(cx + 14, y0 + HEAD_Y, name, BLUE if c == active else WHITE)
        if c == focus_col and mode != 'give':
            fill(cx + 14, y0 + HEAD_Y + 9, tw(name), 1, WHITE)   # focused column underline
        if mode == 'give' and c == give['to'][0]:
            fill(cx + 14, y0 + HEAD_Y + 9, tw(name), 1, BLUE)
        by = y0 + HEAD_Y + 12
        fill(cx, by, COLW, 3, (40, 40, 40))
        r4 = hp * 4 // mx
        fill(cx, by, COLW * hp // mx, 3, RED if r4 < 1 else YELLOW if r4 < 2 else GREEN)
        for s, key in enumerate(slots):
            sx, sy = cx, y0 + GRID_Y + ROW_Y[s]
            state, k, ghost = 'normal', 1.0, None
            if mode == 'give':
                src, dst = give['from'], give['to']
                valid = give['valid'](c, s)
                if (c, s) == dst:
                    state, ghost = 'focus', party[src[0]][4][src[1]]
                elif (c, s) == src:
                    state, ghost = 'source', party[dst[0]][4][dst[1]]
                    if ghost is None: ghost = None
                elif valid:
                    state = 'target'
                else:
                    k = 0.35
            elif (c, s) == (focus_col, focus_slot):
                state = 'focus'
            if mode == 'give' and (c, s) == src and party[dst[0]][4][dst[1]] is None:
                dashed_rect(sx, sy, COLW, CELL_H, WHITE)
                text(sx + 18, sy + 7, 'empty', GRAY)
                continue
            cell(sx, sy, key, s, state, badges.get((c, s)), k, ghost)
            if mode == 'give' and (c, s) == dst and key is not None:
                swap_glyph(sx + COLW - 11, sy + 6)
    # detail pane: divider with the item's icon and long name, then owner/slot line, then description
    dy = y0 + GRID_Y + GRID_H + 10
    for i in range(x0 + 8, x0 + w - 8, 8): tile_h(i, dy)
    tile_v(x0, dy); tile_v(x0 + w - 8, dy)
    icon_key, label, label_col, sub, sub_tag, desc = detail
    fill(x0 + 12, dy, 12 + tw(label) + 8, 8, BLACK)
    if icon_key: item_icon(x0 + 16, dy - 1, icon_key)
    text(x0 + 30, dy, label, label_col)
    ly = dy + 13
    text(x0 + 16, ly, sub, GRAY)
    if sub_tag:
        tag, tcol = sub_tag
        text(x0 + w - 16 - tw(tag), ly, tag, tcol)
    ly += 13
    for line in wrap(desc, (w - 32) // 8)[:DESC_LINES]:
        text(x0 + 16, ly, line, LIGHT); ly += 11
    # hint bar
    hints(x0 + w // 2, y0 + h - 22, hint_items)
    # action popover (the game's Use/Move window, drawn by us)
    if popover:
        pc, ps, rows, sel = popover
        cx = gx + pc * (COLW + GAP) + COLW
        cy = y0 + GRID_Y + ROW_Y[ps] - 4
        pw, ph = 72, 8 + len(rows) * 12 + 6
        window(cx, cy, pw, ph)
        for r, (lab, on) in enumerate(rows):
            ry = cy + 10 + r * 12
            if r == sel:
                fill(cx + 5, ry - 2, pw - 10, 11, FOCUS_BG); cursor(cx + 7, ry)
            text(cx + 18, ry, lab, (WHITE if r == sel else LIGHT) if on else GRAY)
    return x0, y0, w, h

SWAP = ["..#....", ".###...", "#.#....", "..#.#..", "....#.#", "...###.", "....#.."]
def swap_glyph(x, y, c=WHITE):
    for r, row in enumerate(SWAP):
        for b, v in enumerate(row):
            if v == '#': put(x + b, y + r, c)

def save(name):
    img.save(f'../inventory-{name}-1x.png')
    img.resize((W * 3, H * 3), Image.NEAREST).save(f'../inventory-{name}-1080p.png')

# ---------- frame 1: browse ----------
new_frame()
g = draw_panel(FULL, active=0, focus=(0, 1), badges={(0, 1): 'lit', (4, 1): 'new'},
    detail=('Wax', 'Wax Candle', WHITE, 'Kazuo - carried', ('In use', ACCENT), ITEMS['Wax'][3]),
    hint_items=[('A', 'Use', True), ('X', 'Give', True), ('Y', 'Drop', True), ('B', 'Close', True)])
save('browse'); print('browse panel', g)

# ---------- frame 2: give ----------
def weapon_targets(c, s): return s == 3 and c != 3
new_frame()
g = draw_panel(FULL, active=0, focus=(2, 3), mode='give',
    give={'from': (3, 3), 'to': (2, 3), 'valid': weapon_targets}, badges={(0, 1): 'lit'},
    detail=('Shiv', 'Give Shiv', WHITE, 'To Taro - weapon slot', ('Swap', WHITE),
            "Taro's Club goes to Asuka. Weapons fit weapon slots only."),
    hint_items=[('A', 'Place', True), ('B', 'Cancel', True)])
save('give'); print('give panel', g)

# ---------- frame 3: a group of three, action popover ----------
SMALL = [FULL[2], FULL[0], FULL[4]]
new_frame()
g = draw_panel(SMALL, active=0, focus=(0, 1),
    popover=(0, 1, [('Use', True), ('Give', True), ('Drop', True)], 0), badges={(1, 1): 'lit', (2, 1): 'new'},
    detail=('Shovel', 'Shovel', WHITE, 'Taro - carried', None, ITEMS['Shovel'][3]),
    hint_items=[('A', 'Select', True), ('B', 'Back', True)])
save('compact'); print('compact panel', g)
