"""Sweet Home battle screen redesign mockup, composed at native UI pixels (640x360, 3x = 1920x1080)."""
# Run from this folder: python3 build_mockup.py 128 centered battle-redesign 22
import json, sys
from PIL import Image

W, H = 640, 360
FONT = json.load(open('font.json'))
TOOL_ICONS = json.load(open('icons.json'))

# Colours: sampled from the game's palette where present; NES index noted.
BLACK = (0, 0, 0)          # 0x0f
WHITE = (255, 255, 255)    # 0x30
LIGHT = (174, 174, 174)    # 0x10
GRAY = (110, 110, 110)     # 0x00 (approx)
BLUE = (102, 161, 255)     # 0x21 active character
GREEN = (54, 246, 51)      # 0x2a HP ok
YELLOW = (232, 173, 0)     # 0x28 HP hurt (approx)
RED = (214, 40, 24)        # 0x16 HP low / focus (approx)
ACCENT = (255, 139, 51)    # 0x27 (approx)
FOCUS_BG = (8, 16, 140)    # 0x02 (approx) turn / selection band
WALL = (232, 95, 255)
WALL_MID = (151, 16, 255)
WALL_DARK = (84, 0, 185)
TOOL_COL = [(0xef, 0x94, 0x50), (0x81, 0xc6, 0x9b), (0x85, 0xbb, 0xdc), (0xcd, 0x9b, 0xcb), (0xe4, 0xc3, 0x66)]

img = Image.new('RGB', (W, H), BLACK)
px = img.load()

def put(x, y, c):
    if 0 <= x < W and 0 <= y < H: px[x, y] = c

def fill(x, y, w, h, c):
    for j in range(y, y + h):
        for i in range(x, x + w): put(i, j, c)

# ---------- background: the game's picture (widened corridor), native 1x ----------
ds = Image.open('ds.png').convert('RGB')
PIC_Y = int(sys.argv[4]) if len(sys.argv) > 4 else 36   # engine default 60; battle lifts it 24
VIEW_TOP, VIEW_BOT = PIC_Y + 32, PIC_Y + 144
band = ds.crop((80, 105 + 32, 720, 105 + 144))
img.paste(band, (0, VIEW_TOP))

# ---------- edge fade: two-step ordered dither, wall -> darker -> black ----------
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
DARKER = {WALL: WALL_MID, WALL_MID: WALL_DARK, WALL_DARK: BLACK}
FADE = int(sys.argv[1]) if len(sys.argv) > 1 else 176
for y in range(VIEW_TOP, VIEW_BOT):
    for x in range(W):
        d = min(x, W - 1 - x)
        if d >= FADE: continue
        t = d / FADE                        # 0 at the frame edge, 1 inside
        thr = (BAYER[y & 3][x & 3] + 0.5) / 16
        c = px[x, y]
        dark = DARKER.get(c, BLACK if c != BLACK else BLACK)
        if t < 0.5:
            px[x, y] = dark if (t * 2) > thr else BLACK
        else:
            px[x, y] = c if (t - 0.5) * 2 > thr else dark

# ---------- window tiles ($FB corner, $FC horizontal, $FD vertical) ----------
def tile_corner(x, y, c=WHITE): fill(x + 2, y + 2, 4, 4, c)
def tile_h(x, y, c=WHITE): fill(x, y + 3, 8, 2, c)
def tile_v(x, y, c=WHITE): fill(x + 3, y, 2, 8, c)

def window(x, y, w, h):
    fill(x, y, w, h, BLACK)
    for i in range(x + 8, x + w - 8, 8): tile_h(i, y); tile_h(i, y + h - 8)
    for j in range(y + 8, y + h - 8, 8): tile_v(x, j); tile_v(x + w - 8, j)
    for cx, cy in ((x, y), (x + w - 8, y), (x, y + h - 8), (x + w - 8, y + h - 8)): tile_corner(cx, cy)

# ---------- Clear font, 8 px cells (fe_text) ----------
def glyph(ch):
    return FONT['clear'].get(ch)

def text(x, y, s, c=WHITE):
    for k, ch in enumerate(s):
        g = glyph(ch)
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

def tool_icon(x, y, i, size=10):
    for j in range(size):
        for k in range(size):
            ch = TOOL_ICONS[i][j * 10 // size][k * 10 // size]
            col = {'#': (0xff, 0xf6, 0xd8), '=': (0x80, 0x75, 0x68), '+': TOOL_COL[i], 'o': (0xed, 0x9c, 0x52)}.get(ch)
            if col: put(x + k, y + j, col)

CURSOR = [".#......", ".##.....", ".###....", ".####...", ".###....", ".##.....", ".#......", "........"]   # G_RIGHT
def cursor(x, y, c=WHITE):
    for r, row in enumerate(CURSOR):
        for b, v in enumerate(row):
            if v == '#': put(x + b, y + r, c)

# ---------- party state for the mockup ----------
PARTY = [("Kazuo", 150, 150, "Lighter"), ("Akiko", 100, 100, "+Kit"), ("Taro", 120, 120, "Camera"),
         ("Asuka", 38, 100, "Vacuum"), ("Emi", 100, 100, "Key")]
ACTIVE = 2
PANEL_W = 152

def life_panel(x, y):
    h = (14 + 5 * 20 + 8 + 7) & ~7
    titled_window(x, y, PANEL_W, h, "Life")
    for i, (name, hp, mx, _) in enumerate(PARTY):
        ry = y + 14 + i * 20
        if i == ACTIVE:
            fill(x + 6, ry - 3, PANEL_W - 12, 19, FOCUS_BG)
            cursor(x + 9, ry)
        tool_icon(x + 23, ry - 1, i)
        text(x + 35, ry, name, BLUE if i == ACTIVE else WHITE)
        s = f"{hp}/{mx}"
        text(x + PANEL_W - 8 - tw(s), ry, s)
        bx, bw = x + 35, PANEL_W - 8 - 35
        fill(bx, ry + 11, bw, 3, GRAY)
        r4 = hp * 4 // mx
        fill(bx, ry + 11, bw * hp // mx, 3, RED if r4 < 1 else YELLOW if r4 < 2 else GREEN)
    return h

def tool_panel(x, y, h):
    titled_window(x, y, PANEL_W, h, "Tool")
    ry = y + 14
    for i, (name, _, _, item) in enumerate(PARTY):
        if i == ACTIVE:
            fill(x + 6, ry - 2, PANEL_W - 12, 22, FOCUS_BG)
        tool_icon(x + 10, ry - 1, i)
        text(x + 24, ry, name, BLUE if i == ACTIVE else WHITE)
        ry += 12
        text(x + 32, ry, item, WHITE if i == ACTIVE else LIGHT)
        ry += 10

# ---------- action icons, 16x16, our own drawing ----------
PAL = {'w': WHITE, 'l': LIGHT, 'g': GRAY, 'd': (0x80, 0x75, 0x68), 'p': (0xff, 0xf6, 0xd8),
       'o': (0xed, 0x9c, 0x52), 'b': (0x9a, 0x5a, 0x2a), 'c': (0x85, 0xbb, 0xdc), 'k': BLACK,
       'y': (0xe4, 0xc3, 0x66), 'r': RED}
ACTION_ICONS = {
 'Attack': [
  "................",
  ".............ww.",
  "............wlw.",
  "...........wlw..",
  "..........wlw...",
  ".........wlw....",
  "........wlw.....",
  "..yy...wlw......",
  "..yyy.wlw.......",
  "....yywlw.......",
  ".....yyw........",
  "....bbyyy.......",
  "...bbb..yy......",
  "..bbb...........",
  ".oo.............",
  ".oo.............",
 ],
 'Tool': [   # the active character's tool (Taro: camera)
  "................",
  "................",
  "................",
  "..ddd..ddddd....",
  ".dlld.dlllllld..",
  "dddddddddddddddd",
  "dlllllddddllllpd",
  "dllllddccddllllld"[:16],
  "dlllldcwccdllld.",
  "dlllldccccdlllld",
  "dlllldccccdlllld",
  "dllllddccddlllld",
  "dlllllddddllllld",
  "dddddddddddddddd",
  "................",
  "................",
 ],
 'Call': [
  "................",
  "...wwwwwwwwww...",
  "..wllllllllllw..",
  ".wllllllllllllw.",
  ".wlllllwwlllllw.",
  ".wlllllwwlllllw.",
  ".wlllllwwlllllw.",
  ".wlllllwwlllllw.",
  ".wllllllllllllw.",
  ".wlllllwwlllllw.",
  "..wllllllllllw..",
  "...wwwlwwwwww...",
  ".....wlw........",
  "....wlw.........",
  "....ww..........",
  "................",
 ],
 'Pray': [
  "................",
  ".......d........",
  "......dpd.......",
  "......dpdd......",
  ".....dppdpd.....",
  ".....dppdpd.....",
  "....ddppdppd....",
  "...dpdppdppdd...",
  "...dpdppdppdpd..",
  "...dppppdppppd..",
  "...dppppdppppd..",
  "....dpppdpppd...",
  "...dccccdccccd..",
  "...dccccdccccd..",
  "...dddddddddd...",
  "................",
 ],
 'Run': [
  "................",
  ".ddddddd........",
  ".dgggggd........",
  ".dgggggd........",
  ".dgggggd...w....",
  ".dgggggd...ww...",
  ".dggggod.wwwww..",
  ".dgggggdwwwwwww.",
  ".dgggggd.wwwww..",
  ".dgggggd...ww...",
  ".dgggggd...w....",
  ".dgggggd........",
  ".dgggggd........",
  ".ddddddd........",
  "................",
  "................",
 ],
}

def icon16(x, y, name, dim=False):
    for r, row in enumerate(ACTION_ICONS[name]):
        for b, v in enumerate(row):
            if v in PAL and v != '.':
                c = PAL[v]
                if dim: c = tuple(int(ch * 0.55) for ch in c)
                put(x + b, y + r, c)

def rect(x, y, w, h, c):
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c); fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c)

# ---------- centre window: battle log + actions ----------
LOG = [("A spirit flame appears!", GRAY), ("Kazuo attacks!", GRAY), ("The spirit takes 14 damage.", LIGHT),
       ("The spirit lashes at Asuka!", LIGHT), ("Asuka takes 62 damage.", WHITE)]
ACTIONS = ['Attack', 'Tool', 'Call', 'Pray', 'Run']
SELECTED = 0

def centre(x, y, w, h):
    window(x, y, w, h)
    # log
    ly = y + 12
    for s, c in LOG:
        text(x + 16, ly, s, c); ly += 11
    # divider with the actor's name: "[icon] Taro"
    dy = ly + 2
    for i in range(x + 8, x + w - 8, 8): tile_h(i, dy)
    tile_v(x, dy); tile_v(x + w - 8, dy)
    label = "Taro"
    fill(x + 12, dy, 12 + tw(label) + 8, 8, BLACK)
    tool_icon(x + 16, dy - 1, ACTIVE)
    text(x + 28, dy, label, BLUE)
    # buttons
    bw, bh, gap = 54, 38, 3
    total = len(ACTIONS) * bw + (len(ACTIONS) - 1) * gap
    bx0 = x + (w - total) // 2
    by = dy + 13
    for i, name in enumerate(ACTIONS):
        bx = bx0 + i * (bw + gap)
        sel = i == SELECTED
        if sel:
            fill(bx, by, bw, bh, FOCUS_BG)
            rect(bx, by, bw, bh, WHITE)
        else:
            rect(bx, by, bw, bh, GRAY)
        icon16(bx + (bw - 16) // 2, by + 5, name, dim=not sel)
        lab = name
        lx = bx + (bw - tw(lab)) // 2 + 1
        text(lx, by + 26, lab, WHITE if sel else LIGHT)
    return by + bh + 4 + 8 - y

# ---------- layout ----------
MARGIN = 8
tool_h = (14 + 8 + 5 * 22 + 7) & ~7
CW = 304
BOTTOM = H - MARGIN
cx = (W - CW) // 2
# measure the centre window's height, then bottom-anchor it
probe = img.copy()
CH = centre(cx, 0, CW, 400)
img.paste(probe)
cy = BOTTOM - CH
if mode_c := (len(sys.argv) > 2 and sys.argv[2] == 'centered'): cy = VIEW_BOT + 8
mode = sys.argv[2] if len(sys.argv) > 2 else 'raised'
SIDE_TOP = VIEW_BOT - 48
if mode == 'band':
    ly, ty = BOTTOM - 128, BOTTOM - tool_h
else:
    ly = ty = SIDE_TOP
life_panel(MARGIN, ly)
tool_panel(W - MARGIN - PANEL_W, ty, tool_h)
centre(cx, cy, CW, CH)
out = sys.argv[3] if len(sys.argv) > 3 else 'mock'
img.save(out + '_1x.png')
img.resize((W * 3, H * 3), Image.NEAREST).save(out + '_3x.png')
print('life', ly, 128, 'tool', ty, tool_h, 'centre', cx, cy, CW, CH)
