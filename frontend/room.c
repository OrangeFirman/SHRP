/* Wide rooms: Settings, Display, Wide rooms (owner request, December 5, 2026).
 *
 * The game keeps only the 256 pixels on screen in its nametables, so Wide
 * draws the rest of the room itself, from the room data in the player's ROM
 * (symbols/rooms.md, "$EEB0"), the live CHR RAM, the live palette and the
 * switchable-metatile flags in cartridge RAM. Past the room's walls the
 * picture is black. Where the PPU hides the leftmost 8 pixels, the drawn
 * room shows through (the game's sprites are hidden there too).
 *
 *   room ($4B) -> screen list (bank 2, $8000) -> 8x8 blocks of 32 pixels
 *   (banks 0/1) -> four metatiles a block (bank 3, $8004) -> the metatile's
 *   attribute pair (bank 3, $8000): byte 0 is its first tile, laid out
 *   t, t+2 over t+1, t+3; the top two bits of byte 1 are its palette.
 *
 * The camera: the game's own ($AB/$AC x, $AE/$AF y, set at $E8F3; the
 * picture shows the scroll the PPU used, see picture_camera()) keeps the
 * leader 136 pixels from the screen's left and stops at the room's edges, so
 * in a wide frame the leader drifts off centre near a wall, under a panel.
 * Wide rooms keep the game's vertical camera and choose the horizontal one
 * again for the frame's width: the leader in the middle of the frame, past the
 * room's walls if need be (black there), as long as the game's own 256 pixels
 * stay whole inside the frame. The game's picture (sprites, dialogue,
 * windows) is placed where its camera puts it within that view.
 *
 * Around it the room's objects that the game culls to its own camera (items
 * on the floor, the room's things) are drawn as the game's sprite routine
 * would ($C99E): same frame tables in bank $0A, same tiles, offsets and
 * attributes, at our camera, including the ones it places at world less
 * camera ($0436 bit 7, $CA68) and draws only while on screen. Characters
 * and objects of bit 6 are not.
 *
 * The game's windows (game mode 4: commands, Items, Look, dialogue) are found
 * as the tiles where its picture differs from the drawn room, sprites aside,
 * and moved together to the middle of the frame, clear of the side panels;
 * the room is drawn where they were. They are pasted after the lighting.
 *
 * Presentation only. Nothing here writes to the machine. Before each frame
 * the drawn room is compared with the game's own picture at its left and
 * right edges; when they disagree (a room loading, a full-screen window, a
 * fade the palette does not show) the frame falls back to black sides with
 * the game's picture centred. */
#include <string.h>
#include "fe_internal.h"
#include "machine.h"

extern uint32_t hw_palette_argb[512];

#define PRG_BYTES (16 * 0x4000)
static const uint8_t *prg;
static int shift;   /* the game picture's offset from pic_e in the last frame */
static int drawn;   /* the last frame drew the room */
static int stale_lines;   /* lines of the game's picture the last frame took from the drawing */
#define STALE_BAND 8   /* lines at the top and bottom the game may not have updated yet */

const uint8_t *fe_room_prg(void) { return prg; }   /* the patched PRG, for sound.c */

void fe_room_load(const uint8_t *image, size_t len) {
    prg = image && len >= 16 + PRG_BYTES ? image + 16 : NULL;
}

static int rom(int bank, unsigned a) {
    size_t at = (size_t)bank * 0x4000 + (a - 0x8000);
    return a >= 0x8000 && a < 0xc000 && at < PRG_BYTES ? prg[at] : 0;
}
static unsigned rom_word(int bank, unsigned a) { return (unsigned)rom(bank, a) | (unsigned)rom(bank, a + 1) << 8; }
static unsigned room_table(int bank, unsigned table, int room) {   /* $FAE6 */
    return rom_word(bank, table + (room >= 0x80 ? 256 : 0) + 2 * (room & 0x7f));
}

/* $EED5 and $F038: the metatile at room pixel (x, y), after the switch flags. */
static unsigned metatile(int room, unsigned x, unsigned y, const uint8_t *cart) {
    int size = rom(2, rom_word(2, 0x8002) + room);
    unsigned screens = room_table(2, rom_word(2, 0x8000), room);
    unsigned index = rom(2, 0x8010 + (size & 0xf0) + (y >> 8)) + (x >> 8);
    int lo = rom(2, screens + 2 * index), hi = rom(2, screens + 2 * index + 1);
    unsigned screen = (unsigned)lo | (unsigned)((hi & 0x3f) | 0x80) << 8;
    int block = rom((hi >> 6) & 1, screen + (((y & 0xff) >> 5) << 3) + ((x & 0xff) >> 5));
    unsigned record = room_table(3, rom_word(3, 0x8004), room) + 6 * (unsigned)block;
    int quarter = (((x & 0xff) >> 3) & 2) + (((y & 0xff) >> 4) & 1);
    int high = rom(3, record + (quarter < 2 ? 4 : 5));
    unsigned m = (unsigned)rom(3, record + quarter) | (unsigned)((quarter & 1) ? high & 15 : high >> 4) << 8;
    if (m >= 0x440 && m < 0x600) {
        unsigned o = m - 0x440;
        if (cart[0x2c2 + (o >> 3)] & (1u << (o & 7))) m += 0x1c0;
    }
    return m;
}

static FeBox wins[8];
static int win_n, win_at, win_dx, win_prev, win_prev_dx;
static uint32_t win_px[256 * 240];

int fe_room_shift(void) { return shift; }
int fe_room_drawn(void) { return drawn; }
int fe_room_stale_lines(void) { return stale_lines; }
void fe_room_clear(void) { shift = 0; drawn = 0; win_n = 0; }
int fe_room_windows(FeBox *out, int *dx) {
    for (int i = 0; i < win_n; i++) out[i] = wins[i];
    *dx = win_dx;
    return win_n;
}

/* The camera the picture was drawn with. The game's ($AB/$AC, $AE/$AF) is
 * already the next frame's while the picture shows this one, so the scroll
 * comes from what the PPU used on a middle line: x from coarse X, fine X and
 * the nametable bit (less the two tiles it fetches ahead), y from coarse and
 * fine Y less the line, modulo 240 (the game's nametable rows, $F2EA). The
 * game's camera, at most a few pixels away, picks the screen. */
static void picture_camera(const uint8_t *ram, int *x, int *y) {
    int gx = ram[0xab] << 8 | ram[0xac], gy = ram[0xae] << 8 | ram[0xaf];
    *x = gx; *y = gy;
    const ShLine *lines = sh_machine_lines();
    if (!lines) return;
    const ShLine *ln = &lines[120];
    if (!(ln->mask & 0x08)) return;
    int px = (((ln->v & 31) << 3) + ln->fine_x + ((ln->v >> 10) & 1) * 256 - 16) & 255;
    int py = ((((ln->v >> 5) & 31) << 3) + ((ln->v >> 12) & 7) - 120 + 480) % 240;
    int dx = ((px - gx) % 256 + 256 + 128) % 256 - 128;
    int dy = ((py - gy) % 240 + 240 + 120) % 240 - 120;
    *x = gx + dx; *y = gy + dy;
}

/* Draws the room into a pw x 240 picture whose column c shows room x vx + c,
 * rows from room y vy. Returns 0 when the room cannot be drawn. */
static int draw_room(uint32_t *out, int pw, int vx, int vy, const uint8_t *ram, const uint8_t *cart) {
    const uint8_t *pal = sh_machine_palette();
    const ShLine *lines = sh_machine_lines();
    if (!pal || !lines) return 0;
    int room = ram[0x4b], rw = ram[0x45] * 256, rh = ram[0x46] * 256;
    unsigned attr = rom_word(3, 0x8000);
    uint32_t black = 0xff000000u;
    for (int y = 0; y < 240; y++) {
        uint32_t *row = out + (size_t)y * pw;
        int ry = vy + y;
        /* Lines the PPU did not draw background on stay black. */
        if (ry < 0 || ry >= rh || !(lines[y].mask & 0x08)) {
            for (int c = 0; c < pw; c++) row[c] = black;
            continue;
        }
        unsigned table = (lines[y].ctrl & 0x10) ? 0x1000 : 0;
        uint32_t backdrop = 0xff000000u | hw_palette_argb[pal[0] & 63];
        int c = 0;
        while (c < pw) {
            int rx = vx + c;
            if (rx < 0 || rx >= rw) {
                row[c++] = black;
                continue;
            }
            /* One 8-pixel tile row at a time. */
            unsigned m = metatile(room, (unsigned)rx, (unsigned)ry, cart);
            int base = rom(3, attr + 2 * m), p = rom(3, attr + 2 * m + 1) >> 6;
            int tile = (base + ((rx >> 3) & 1) * 2 + ((ry >> 3) & 1)) & 0xff;
            unsigned at = table + (unsigned)tile * 16 + (unsigned)(ry & 7);
            int lo = sh_machine_chr(at), hi = sh_machine_chr(at + 8);
            for (int bx = rx & 7; bx < 8 && c < pw; bx++, c++) {
                int v = (lo >> (7 - bx) & 1) | (hi >> (7 - bx) & 1) << 1;
                row[c] = v ? 0xff000000u | hw_palette_argb[pal[p * 4 + v] & 63] : backdrop;
            }
        }
    }
    return 1;
}

/* How many of the game picture's pixels in its outer tile columns the room
 * drawing reproduces, out of 1000. */
static int in_window(int x, int y) {
    for (int i = 0; i < win_n; i++)
        if (x >= wins[i].x && x < wins[i].x + wins[i].w && y >= wins[i].y && y < wins[i].y + wins[i].h) return 1;
    return 0;
}

/* How much of the game's picture agrees with the drawing at its edges, the
 * game's windows (when found) left out. */
static int agreement(const uint32_t *wide, int pw, int at, const uint32_t *pic) {
    const ShLine *lines = sh_machine_lines();
    long same = 0, total = 0;
    for (int y = 8; y < 232; y++) {
        int hidden = !(lines[y].mask & 0x02);   /* the PPU hid the leftmost 8 pixels */
        for (int i = 0; i < 16; i++) {
            int gx = i < 8 ? i + 8 * hidden : 240 + i, c = at + gx;
            if (c < 0 || c >= pw || in_window(gx, y)) continue;
            total++;
            same += wide[(size_t)y * pw + c] == (pic[y * 256 + gx] | 0xff000000u);
        }
    }
    return total ? (int)(same * 1000 / total) : 0;
}

/* ---- Objects past the game's camera ---- */

/* PRG through the game's mapping while it builds sprites: bank $0A at $8000
 * ($C87E selects it), the fixed bank above. */
static unsigned sprite_rom(unsigned a) {
    a &= 0xffff;
    if (a >= 0xc000) return prg[15 * 0x4000 + (a - 0xc000)];
    return (unsigned)rom(10, a);
}

static void draw_tile(uint32_t *out, int pw, int sx, int sy, int tile, int attr, int at, const uint8_t *pal, uint32_t backdrop) {
    const ShLine *lines = sh_machine_lines();
    for (int r = 0; r < 16; r++) {
        int py = sy + r;
        if (py < 0 || py >= 240 || !(lines[py].mask & 0x10)) continue;
        int h = lines[py].ctrl & 0x20 ? 16 : 8;
        if (r >= h) continue;
        int row = attr & 0x80 ? h - 1 - r : r;
        unsigned pattern = h == 16 ? ((unsigned)(tile & 1) << 12) + (unsigned)(tile & 254) * 16 + (unsigned)(row >> 3) * 16 :
            ((lines[py].ctrl & 8) ? 4096u : 0u) + (unsigned)tile * 16;
        int lo = sh_machine_chr(pattern + (row & 7)), hi = sh_machine_chr(pattern + (row & 7) + 8);
        for (int col = 0; col < 8; col++) {
            int px = sx + col, bit = attr & 0x40 ? col : 7 - col;
            if (px < 0 || px >= pw || (px >= at && px < at + 256)) continue;
            int ink = (lo >> bit & 1) | (hi >> bit & 1) << 1;
            if (!ink) continue;
            uint32_t *dst = out + (size_t)py * pw + px;
            if ((attr & 0x20) && *dst != backdrop) continue;   /* behind the background */
            *dst = 0xff000000u | hw_palette_argb[pal[16 + (attr & 3) * 4 + ink] & 63];
        }
    }
}

/* $C87E/$C99E for the room's objects 6-26, at camera (vx, vy), outside the
 * game picture's columns at..at+255. */
static void draw_objects(uint32_t *out, int pw, int vx, int vy, int at, const uint8_t *ram) {
    const uint8_t *pal = sh_machine_palette();
    if (!pal || !sh_machine_lines() || ram[0x7a]) return;
    uint32_t backdrop = 0xff000000u | hw_palette_argb[pal[0] & 63];
    for (int x = 6; x <= 0x1a; x++) {
        int flags = ram[0x436 + x], placed = flags & 0x80;
        if (!ram[0x400 + x] || !(flags & 0x08) || (flags & 0x40)) continue;
        if (!placed && (flags & 0x10) && !(ram[0x39] & 2)) continue;   /* blinking */
        /* $CAC9 and $CA3A: the frame's tiles and the offset list. */
        unsigned y = (unsigned)(ram[0x57a + x] + ram[0x595 + x]) & 0xff;
        int alt = ram[0x41b + x] >= 0x55;
        unsigned tiles = alt ? sprite_rom(0x80ff + y) | sprite_rom(0x8227 + y) << 8 : sprite_rom(0x8000 + y) | sprite_rom(0x8128 + y) << 8;
        unsigned k = (alt ? sprite_rom(0x834f + y) : sprite_rom(0x8250 + y)) & 0x7f;
        unsigned offsets = sprite_rom(0x8378 + k) | sprite_rom(0x83a3 + k) << 8;
        tiles += ram[0x5b0 + x];
        int n = (int)sprite_rom(tiles++);
        int wx = ram[0x451 + x] << 8 | ram[0x46c + x], wy = ram[0x4a2 + x] << 8 | ram[0x4bd + x];
        /* Beyond the room's walls (room $3E's ghosts wait there) the game
         * shows nothing; past its own picture neither do we. */
        if (wx >= ram[0x45] * 256 || wy >= ram[0x46] * 256) continue;
        int ox = wx - vx, oy = wy - vy;
        for (int t = 0; t < n && t < 64; t++, tiles += 2) {
            int tile = (int)sprite_rom(tiles), dx, dy;
            int attr = (int)(sprite_rom(tiles + 1) ^ (unsigned)(flags & 0x20));
            if (placed) {
                /* $CA68: the game places these at $066D/$06A3, world less
                 * camera, while on screen (bit 1); 8-bit offsets. */
                dx = (int8_t)sprite_rom(offsets);
                dy = (int8_t)sprite_rom(offsets + 1);
                offsets += 2;
            } else {
                /* $C9E3: 16-bit offsets; tile $FF is no tile. */
                dx = (int16_t)(sprite_rom(offsets) | sprite_rom(offsets + 1) << 8);
                dy = (int16_t)(sprite_rom(offsets + 2) | sprite_rom(offsets + 3) << 8);
                offsets += 4;
                if (tile == 0xff) continue;
            }
            draw_tile(out, pw, ox + dx, oy + dy + 1, tile, attr, at, pal, backdrop);
        }
    }
}

/* ---- The game's windows ---- */

/* The nametable tile the PPU showed at picture pixel (x, y). */
static int shown_tile(int x, int y) {
    const ShLine *ln = &sh_machine_lines()[y];
    const uint8_t *ciram = sh_machine_ciram();
    int total = (((ln->v & 31) << 3) + ((ln->v >> 10) & 1) * 256 + ln->fine_x + x - 16) & 511;
    int h = total >> 8, v = (ln->v >> 11) & 1, row = (ln->v >> 5) & 31, col = (total & 255) >> 3;
    int screen;
    switch (sh_machine_mirroring()) {
    case 0: screen = v; break;
    case 1: screen = h; break;
    case 2: screen = 0; break;
    default: screen = 1; break;
    }
    return ciram ? ciram[screen * 0x400 + row * 32 + col] : -1;
}

/* The game's windows: tiles where the nametable differs from the room's own
 * tile at the picture's camera (gx, gy), grouped into boxes. */
int fe_find_windows(int gx, int gy, FeBox *out, int max) {
    enum { CW = 33, CH = 31 };
    static uint8_t cell[CH][CW], grown[CH][CW], seen[CH][CW];
    static int stack[CW * CH];
    const uint8_t *ram = sh_machine_ram();
    const ShLine *lines = sh_machine_lines();
    uint8_t cart[8192];
    if (!prg || !lines || !sh_machine_ciram() || !sh_machine_battery(cart)) return 0;
    int room = ram[0x4b], rw = ram[0x45] * 256, rh = ram[0x46] * 256;
    unsigned attr = rom_word(3, 0x8000);
    memset(cell, 0, sizeof(cell));
    memset(grown, 0, sizeof(grown));
    memset(seen, 0, sizeof(seen));
    int ox = ((-gx) % 8 + 8) % 8, oy = ((-gy) % 8 + 8) % 8, count = 0, cells = 0;
    for (int j = 0; j < CH; j++)
        for (int i = 0; i < CW; i++) {
            int x = ox - 8 + 8 * i + 4, y = oy - 8 + 8 * j + 4;
            if (x < 0 || x >= 256 || y < 0 || y >= 240 || !(lines[y].mask & 0x08)) continue;
            int rx = gx + x, ry = gy + y;
            if (rx < 0 || rx >= rw || ry < 0 || ry >= rh) continue;
            unsigned m = metatile(room, (unsigned)rx, (unsigned)ry, cart);
            int tile = (rom(3, attr + 2 * m) + ((rx >> 3) & 1) * 2 + ((ry >> 3) & 1)) & 0xff;
            cells++;
            if (shown_tile(x, y) != tile) { cell[j][i] = 1; count++; }
        }
    /* Everything differs: darkness or loading, not windows. The Item
     * command's windows of a group of four or five cover most of the
     * picture, so while it is open only nearly everything counts. */
    int items = ram[0x50] == 1 && ram[0x51] == 4 && ram[0x53] == 1;
    if (!count || count * 100 > cells * (items ? 95 : 60)) return 0;
    for (int j = 0; j < CH; j++)
        for (int i = 0; i < CW; i++)
            if (cell[j][i])
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++)
                        if (j + b >= 0 && j + b < CH && i + a >= 0 && i + a < CW) grown[j + b][i + a] = 1;
    int found = 0;
    for (int j = 0; j < CH; j++)
        for (int i = 0; i < CW; i++) {
            if (!cell[j][i] || seen[j][i]) continue;
            int top = 0, i0 = i, i1 = i, j0 = j, j1 = j;
            stack[top++] = j * CW + i;
            seen[j][i] = 1;
            while (top) {
                int c = stack[--top], cj = c / CW, ci = c % CW;
                if (cell[cj][ci]) {
                    if (ci < i0) i0 = ci;
                    if (ci > i1) i1 = ci;
                    if (cj < j0) j0 = cj;
                    if (cj > j1) j1 = cj;
                }
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++) {
                        int nj = cj + b, ni = ci + a;
                        if (nj < 0 || nj >= CH || ni < 0 || ni >= CW || seen[nj][ni] || !grown[nj][ni]) continue;
                        seen[nj][ni] = 1;
                        stack[top++] = nj * CW + ni;
                    }
            }
            int x0 = ox - 8 + 8 * i0, x1 = ox + 8 * i1, y0 = oy - 8 + 8 * j0, y1 = oy + 8 * j1;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > 256) x1 = 256;
            if (y1 > 240) y1 = 240;
            if (x1 - x0 >= 24 && y1 - y0 >= 16 && found < max) out[found++] = (FeBox){x0, y0, x1 - x0, y1 - y0};
        }
    return found;
}

int fe_room_extend(uint32_t *wide, int pw, int e, const uint32_t *pic, int camera) {
    shift = 0;
    win_n = 0;
    const uint8_t *ram = sh_machine_ram();
    if (!prg || (ram[0x51] != 2 && ram[0x51] != 4 && !(ram[0x51] == 10 && fe_battle_intro_field())) || !ram[0x45] || !ram[0x46] || ram[0x45] > 8 || ram[0x46] > 8) return 0;
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return 0;
    int gx, gy;   /* the camera of the game's picture: its column 0 and row 0 */
    picture_camera(ram, &gx, &gy);
    int vx = gx - e;
    if (camera) {
        /* The leader in the middle, the game's 256 pixels whole in the frame. */
        int leader = cart[0x179];
        if (leader < 5) vx = (ram[0x451 + leader] << 8 | ram[0x46c + leader]) - pw / 2;
        if (vx > gx) vx = gx;
        if (vx < gx - (pw - 256)) vx = gx - (pw - 256);
    }
    if (!draw_room(wide, pw, vx, gy, ram, cart)) return 0;
    int at = gx - vx;
    /* The game's windows first (from its nametable), so that windows reaching
     * the picture's edges, such as the Item command's five, do not fail the
     * check below (December 6, 2026, owner report). */
    if (ram[0x51] == 4) {
        win_n = fe_find_windows(gx, gy, wins, 7);
        int px, py, pw2, ph;   /* the confirm prompt beside a window moves with it */
        if (win_n && fe_prompt_rect(&px, &py, &pw2, &ph)) wins[win_n++] = (FeBox){px, py, pw2, ph};
    }
    /* At the game's own camera its picture must match the drawing. */
    if (agreement(wide, pw, at, pic) < 900) { win_n = 0; return 0; }
    if (win_n) {
        /* All of them by one offset: the union in the middle of the frame,
         * kept while it stays within the centred 256 columns. */
        int u0 = 256, u1 = 0;
        for (int i = 0; i < win_n; i++) {
            if (wins[i].x < u0) u0 = wins[i].x;
            if (wins[i].x + wins[i].w > u1) u1 = wins[i].x + wins[i].w;
        }
        int dx = win_prev_dx;
        if (!win_prev || at + u0 + dx < e || at + u1 + dx > e + 256) dx = (pw - (u1 - u0)) / 2 - (at + u0);
        win_dx = win_prev_dx = dx;
        win_prev = 1;
        win_at = at;
    } else win_prev = 0;
    /* While the camera scrolls up or down, the game writes the newly shown
     * row of tiles a few frames late, into the top or bottom lines of its
     * picture (hidden in a CRT's overscan). Beside the drawn room those
     * lines would flicker, so in the field a band line that mostly disagrees
     * with the drawing keeps the drawing, sprites aside. */
    static uint8_t cover[256 * 240];
    uint8_t stale[240] = {0};
    stale_lines = 0;
    if (ram[0x51] == 2) {
        sh_machine_sprite_cover(cover);
        for (int y = 0; y < 240; y++) {
            if (y == STALE_BAND) y = 240 - STALE_BAND;
            int differ = 0, n = 0;
            for (int x = 8; x < 248; x++) {
                if (cover[y * 256 + x] || at + x < 0 || at + x >= pw) continue;
                n++;
                differ += wide[(size_t)y * pw + at + x] != (pic[y * 256 + x] | 0xff000000u);
            }
            stale[y] = n && differ * 4 > n;
            stale_lines += stale[y];
        }
    }
    draw_objects(wide, pw, vx, gy, at, ram);
    const ShLine *lines = sh_machine_lines();
    for (int y = 0; y < 240; y++)
        for (int x = (lines[y].mask & 0x02) ? 0 : 8; x < 256; x++) {
            int c = at + x;
            if (c < 0 || c >= pw) continue;
            if (stale[y] && !cover[y * 256 + x]) continue;
            if (win_n && in_window(x, y)) win_px[y * 256 + x] = pic[y * 256 + x];
            else wide[(size_t)y * pw + c] = pic[y * 256 + x];
        }
    shift = at - e;
    drawn = 1;
    return 1;
}

/* The windows fe_room_extend() took out, at their new place (after the lighting). */
void fe_room_paste_windows(uint32_t *wide, int pw) {
    for (int i = 0; i < win_n; i++)
        for (int y = wins[i].y; y < wins[i].y + wins[i].h; y++)
            for (int x = wins[i].x; x < wins[i].x + wins[i].w; x++) {
                int c = win_at + win_dx + x;
                if (c >= 0 && c < pw) wide[(size_t)y * pw + c] = win_px[y * 256 + x];
            }
}

/* For the tests: the room alone, column c showing room x vx + c. */
int fe_room_draw(uint32_t *out, int pw, int vx) {
    const uint8_t *ram = sh_machine_ram();
    uint8_t cart[8192];
    if (!prg || !sh_machine_battery(cart)) return 0;
    int gx, gy;
    picture_camera(ram, &gx, &gy);
    return draw_room(out, pw, vx, gy, ram, cart);
}

/* For the lighting (light.c): the room alone at the camera of the game's
 * picture, with that picture's column 0 at column at. */
/* For the lighting's occlusion (light.c): the type of the 16-pixel
 * metatile at room tile (tx, ty) ($EEB0: the attribute's second byte AND
 * $3F; 1 is a wall, 12 and 16 doors, 17-23 locked doors), or -1 outside the
 * room. */
int fe_room_type(int tx, int ty, const uint8_t *cart) {
    const uint8_t *ram = sh_machine_ram();
    if (!prg || tx < 0 || ty < 0 || tx >= ram[0x45] * 16 || ty >= ram[0x46] * 16) return -1;
    unsigned m = metatile(ram[0x4b], (unsigned)tx * 16, (unsigned)ty * 16, cart);
    return rom(3, rom_word(3, 0x8000) + 2 * m + 1) & 0x3f;
}

int fe_room_view_draw(uint32_t *out, int pw, int at, int *vx, int *vy) {
    const uint8_t *ram = sh_machine_ram();
    if (!prg || !ram[0x45] || !ram[0x46] || ram[0x45] > 8 || ram[0x46] > 8) return 0;
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return 0;
    int gx, gy;
    picture_camera(ram, &gx, &gy);
    *vx = gx - at;
    *vy = gy;
    return draw_room(out, pw, *vx, gy, ram, cart);
}
