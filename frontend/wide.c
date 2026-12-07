/* Wide presentation (Phase 6): the widened battle corridor, the party panels and
 * the tool icons beside names in the game's own windows. The redesigned
 * battle's centre window is battle.c.
 *
 * Nothing here changes the machine. Party data is read from cartridge RAM at
 * the frame boundary; item names are the player's own ROM's dictionary
 * (PRG $33E49), drawn as the game's tiles; the tool icons are our own art
 * (carried over from the removed browser player). See docs/wide.md. */
#include <stdio.h>
#include <string.h>
#include "fe_internal.h"
#include "layout/layout.h"
#include "machine.h"

/* ---- Item names: the translation's dictionary, as tile strings ---- */
#define ITEM_DICT 0x33E49
#define ITEM_DICT_END 0x33FDB
#define ITEMS 0x48
static uint8_t item_tiles[ITEMS][16], item_len[ITEMS];

void fe_items_load(const uint8_t *image, size_t len) {
    memset(item_len, 0, sizeof(item_len));
    if (len < 16 + ITEM_DICT_END) return;
    const uint8_t *d = image + 16 + ITEM_DICT;
    int count = 1, start = 0;   /* entry 0 is "no item" */
    for (int end = 0; end < ITEM_DICT_END - ITEM_DICT && count < ITEMS; end++) {
        if (d[end] != 0xff) continue;
        if (end > start) {
            int n = end - start > 16 ? 16 : end - start;
            for (int i = 0; i < n; i++) item_tiles[count][i] = (uint8_t)(d[start + i] + 0xa0);
            item_len[count++] = (uint8_t)n;
            /* Both Wood IDs ($0B, $0C) share one entry. */
            if (count == 0x0c && count < ITEMS) { memcpy(item_tiles[count], item_tiles[count - 1], 16); item_len[count] = item_len[count - 1]; count++; }
        }
        start = end + 1;
    }
}

/* ---- Party data from cartridge RAM (ported from the browser player's readParty) ---- */
typedef struct { uint8_t name[6]; int name_len, hp, max, active; uint8_t items[4]; } Member;

static int hp_at(const uint8_t *cart, unsigned lo) {
    int v = (int16_t)(cart[lo] | (cart[lo + 5] << 8)) + 1;   /* stored minus one */
    return v < 0 ? 0 : v;
}

static int read_party(Member out[5]) {
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return 0;
    int any = 0;
    for (int i = 0; i < 10; i++) any |= cart[0x19e + i];
    if (!any) return 0;
    for (int id = 0; id < 5; id++) {
        Member *m = &out[id];
        memcpy(m->name, cart + 0x128 + id * 6, 6);
        m->name_len = 6;
        while (m->name_len && m->name[m->name_len - 1] == 0xff) m->name_len--;
        m->hp = hp_at(cart, 0x194 + id);
        m->max = hp_at(cart, 0x19e + id);
        m->active = cart[0x179] == id;
        for (int s = 0; s < 4; s++) m->items[s] = cart[0x255 + s * 5 + id];
    }
    return 5;
}

/* ---- Tool icons: our own 10x10 art, one per character's signature tool ---- */
static const char *const art[5][10] = {
    {"....oo....","...o#o....","...ooo....","....o.....","...===....","..=###=...","..=+..=...","..=+..=...","..=+++=...","...===...."},
    {"..........","...===....","..=...=...","=+++++++=.","=++##+++=.","=+####++=.","=++##+++=.","=+++++++=.","=========.",".........."},
    {"..........","..===.....",".=###=.==.","=++++++++=","=+===++##=","=+=##=+++=","=+=##=+++=","=++==++++=","==========",".........."},
    {"....===...","...=...=..","...=...=..","..=....=..","..=...+++.","..=..++++=","..=..+#++=",".===.++++=","====..=.=.",".........."},
    {".......==.","......=##=",".....=+..=",".....=+..=","....=++==.","...=+=....","..=+=.....",".=+++=....","=++==.....",".==......."},
};
static const uint32_t tool_color[5] = {0xffef9450, 0xff81c69b, 0xff85bbdc, 0xffcd9bcb, 0xffe4c366};

static uint32_t icon_pixel(int id, char c) {
    switch (c) {
    case '#': return 0xfffff6d8;
    case '=': return 0xff807568;
    case '+': return tool_color[id];
    case 'o': return 0xffed9c52;
    default: return 0;
    }
}

/* Draws the icon at size 8 or 10 (nearest), like the browser's drawImage. */
static void draw_icon(uint32_t *px, int stride, int height, int x, int y, int id, int size) {
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++) {
            uint32_t c = icon_pixel(id, art[id][j * 10 / size][i * 10 / size]);
            if (c && x + i >= 0 && x + i < stride && y + j >= 0 && y + j < height) px[(y + j) * stride + x + i] = c;
        }
}

/* ---- Icons beside names in the game's windows (ported from the browser player's nameIcons) ---- */
enum { CORNER = 0xfb, HORIZONTAL = 0xfc, VERTICAL = 0xfd, BLANK = 0xff };
static int wall(int t) { return t == CORNER || t == VERTICAL; }
static int letter(int t) { return (t >= 0xa0 && t <= 0xcb && t != 0xa4) || (t >= 0xd0 && t <= 0xd7) || t == 0xf0; }

int fe_visible_tile_row(const ShLine *line, const uint8_t *tiles, int mirror, uint8_t row[32]);
static int visible_tile_row(const ShLine *line, const uint8_t *tiles, int mirror, uint8_t row[32]) {
    return fe_visible_tile_row(line, tiles, mirror, row);
}

/* The 32 background tiles a scanline shows, left to right; returns the
 * pixel column where the first whole tile starts. */
int fe_visible_tile_row(const ShLine *line, const uint8_t *tiles, int mirror, uint8_t row[32]) {
    int v = line->v, fine = line->fine_x;
    int scroll = ((v >> 5) & 32) + (v & 31) - 2 + (fine ? 1 : 0);
    int base = ((v >> 5) & 31) * 32;
    for (int col = 0; col < 32; col++) {
        int x = (scroll + col) & 63;
        int page = mirror == 0 ? (v >> 11) & 1 : mirror == 1 ? x >> 5 : mirror - 2;
        row[col] = tiles[page * 1024 + base + (x & 31)];
    }
    return (8 - fine) & 7;
}

static int has_ink(const uint32_t *p, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || x + w > 256 || y + h > 240) return 1;
    uint32_t first = p[y * 256 + x];
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (p[(y + j) * 256 + x + i] != first) return 1;
    return 0;
}

typedef struct { int id, x, y, size, on_border; } Icon;

static int icon_space(const uint8_t *row, int first, int end, int left, int right, int origin, int y,
                      const uint32_t *pixels, int roster, Icon *out) {
    /* Keep the five list icons in a column. Single spaces in speech and window
     * titles take an 8 px icon. Never paint over a live cursor. */
    int after = row[end] == (fe_siege() ? 0xa4 : 0xd9) || row[end] == 0xda ? end + 1 : end;
    int slots[3], n = 0;
    if (roster) slots[n++] = first + 5 > end ? first + 5 : end;
    slots[n++] = after;
    slots[n++] = first - 1;
    for (int i = 0; i < n; i++) {
        int col = slots[i];
        if (col <= left || col >= right || row[col] != BLANK) continue;
        int x = origin + col * 8;
        if (col >= end && col + 1 < right && row[col + 1] == BLANK && y > 0 && y + 9 < 240 && !has_ink(pixels, x + 2, y - 1, 10, 10)) {
            *out = (Icon){0, x + 2, y - 1, 10, 0};
            return 1;
        }
        if (!has_ink(pixels, x, y, 8, 8)) { *out = (Icon){0, x, y, 8, 0}; return 1; }
    }
    if (row[left] == CORNER) {
        int cands[2] = {end, first - 1};
        for (int i = 0; i < 2; i++)
            if (cands[i] > left && cands[i] < right && row[cands[i]] == HORIZONTAL) { *out = (Icon){0, origin + cands[i] * 8, y, 8, 1}; return 1; }
    }
    return 0;
}

static int name_icons(const uint32_t *pixels, Icon *icons, int max) {
    const uint8_t *ram = sh_machine_ram(), *tiles = sh_machine_ciram();
    int mode = ram[0x88], battle = ram[0x51] == 10;
    if (!(mode || ram[0xc8] || battle)) return 0;
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return 0;
    uint8_t names[5][6];
    int lens[5];
    for (int id = 0; id < 5; id++) {
        memcpy(names[id], cart + 0x128 + id * 6, 6);
        int len = 6;
        while (len && names[id][len - 1] == BLANK) len--;
        lens[id] = len;
        for (int i = 0; i < len; i++) {
            int t = names[id][i];
            if (!(letter(t) || t == 0xa4 || t == 0xce || t == BLANK)) { lens[id] = 0; break; }
        }
    }
    const ShLine *lines = sh_machine_lines();
    int mirror = sh_machine_mirroring(), count = 0;
    uint8_t row[33];
    row[32] = BLANK;
    for (int y = 0; y <= 232; y++) {
        const ShLine *line = &lines[y];
        if (((line->v >> 8) & 0x70) || !(line->mask & 8)) continue;   /* top pixel row of a tile, background on */
        int origin = visible_tile_row(line, tiles, mirror, row);
        int edge = -1;
        for (int right = 0; right < 32 && origin + 8 * right + 8 <= 256; right++) {
            if (!wall(row[right])) continue;
            int left = edge;
            edge = right;
            if (left < 0 || right - left < 3 || row[left] != row[right]) continue;
            /* These windows hold commands or item names; a character renamed
             * "Attack" must not get an icon there. */
            if (row[left] == VERTICAL && ((left == 22 && right == 29 && y >= 32 && y <= 128) ||
                (battle && mode == 12 && left == 2 && right == 16 && y >= 160) ||
                (mode == 5 && left == 2 && right == 11 && y >= 32))) continue;
            if (mode == 14 && left == 2 && right == 15 && y == 16) continue;   /* Life title */
            for (int col = left + 1; col < right; col++) {
                if (letter(row[col - 1])) continue;
                int matches[5], nm = 0;
                for (int id = 0; id < 5; id++) {
                    int len = lens[id];
                    if (!len || names[id][0] != row[col] || col + len > right || letter(row[col + len])) continue;
                    if (!memcmp(names[id], row + col, (size_t)len)) matches[nm++] = id;
                }
                if (!nm) continue;
                int x = origin + 8 * col;
                int field_list = x == 32 && (mode == 4 || mode == 14), combat_list = x == 144 && battle;
                int list_y = y - (field_list ? 32 : 152), list_id = list_y / 16;
                int roster = (field_list || combat_list) && list_y >= 0 && list_y % 16 == 0 && list_id < 5;
                int actor = -1;
                if (nm == 1) actor = matches[0];
                else if (roster) for (int i = 0; i < nm; i++) if (matches[i] == list_id) actor = list_id;
                if (actor < 0 || !has_ink(pixels, x, y, lens[actor] * 8, 8)) continue;
                Icon slot;
                if (icon_space(row, col, col + lens[actor], left, right, origin, y, pixels, roster, &slot)) {
                    int clash = 0;
                    for (int i = 0; i < count; i++) if (icons[i].y == slot.y && (icons[i].x - slot.x < slot.size && slot.x - icons[i].x < slot.size)) clash = 1;
                    if (!clash && count < max) { slot.id = actor; icons[count++] = slot; }
                }
                col += lens[actor] - 1;
            }
        }
    }
    return count;
}

void fe_draw_tool_icons(uint32_t *picture) {
    Icon icons[24];
    int n = name_icons(picture, icons, 24);
    for (int i = 0; i < n; i++) {
        if (icons[i].on_border)
            for (int j = 0; j < icons[i].size; j++)
                for (int k = 0; k < icons[i].size; k++) picture[(icons[i].y + j) * 256 + icons[i].x + k] = 0xff000000u;
        draw_icon(picture, 256, 240, icons[i].x, icons[i].y, icons[i].id, icons[i].size);
    }
}

/* ---- The battle corridor, widened (owner request and mockup, December 5,
 * 2026) ----
 * In Wide the battle's corridor opens up across the frame:
 *   - the dark space between its side walls widens, so the enemy stands in a
 *     broad hall instead of a small box: the walls, as the game drew them,
 *     move outward by up to GAP columns each, and the far ceiling beam
 *     stretches with them (its straight middle repeats in 8-pixel steps; its
 *     angled corners move with the walls);
 *   - the front pillars' flat faces continue outward to the window's edges as
 *     a wall (their outer 16 columns, repeated);
 *   - everything else at the sides takes the backdrop colour, so the screen
 *     flashes the game uses on a hit fill the whole frame.
 * The enemy and everything else in the middle stay where the game put them,
 * at their own size.
 *
 * The geometry is the corridor's, measured from the picture (docs/wide.md):
 * the walls end at columns 80 and 176 in rows 48-143, and the beam's corners
 * at 96 and 160 in rows 32-47. Only pixels the game drew in the band are
 * used; the only pixels made up are backdrop and repeated beam and wall.
 *
 * It applies only when the frame has the corridor's frame around it: rows
 * 0-31 one colour, and the picture's margins beside the view (columns 0-31
 * and 224-255 of rows 32-143) that same colour. Otherwise (a frame still
 * showing the field, or anything unexpected) the picture is left alone and
 * the sides stay black. */
#define BEAM_BOTTOM 48
#define BEAM_STEP 8
#define FACE 16      /* the pillar face's outer columns, repeated outward */
#define GAP 40       /* columns each wall moves outward, where there is room */

/* The corridor's frame around the view, in a picture with stride pw. */
static int guard(const uint32_t *p, int pw) {
    uint32_t bg = p[0];
    for (int y = 0; y < BATTLE_VIEW_TOP; y++)
        for (int x = 0; x < 256; x++) if (p[y * pw + x] != bg) return 0;
    for (int y = BATTLE_VIEW_TOP; y < BATTLE_VIEW_BOTTOM; y++)
        for (int x = 0; x < BATTLE_VIEW_LEFT; x++)
            if (p[y * pw + x] != bg || p[y * pw + 255 - x] != bg) return 0;
    return 1;
}

int fe_battle_guard(const uint32_t *picture) { return guard(picture, 256); }

uint32_t fe_battle_extend(uint32_t *w, int pw, int e) {
    const uint32_t *p = w + e;   /* the game's picture, stride pw */
    uint32_t bg = p[0];
    if (!guard(p, pw)) return 0;
    /* Keep at least one face width of wall outside each pillar. */
    int shift = e + BATTLE_VIEW_LEFT - FACE;
    if (shift > GAP) shift = GAP;
    if (shift < 0) shift = 0;
    static uint32_t band[256];
    for (int y = 0; y < 240; y++) {
        uint32_t *row = w + (size_t)y * pw;
        for (int x = 0; x < e; x++) row[x] = bg;
        for (int x = e + 256; x < pw; x++) row[x] = bg;
        if (y < BATTLE_VIEW_TOP || y >= BATTLE_VIEW_BOTTOM) continue;
        memcpy(band, row + e, sizeof(band));
        int beam = y < BEAM_BOTTOM;
        int a = beam ? 96 : 80, b = beam ? 160 : 176;   /* the middle that stays */
        uint32_t *mid = row + e;   /* picture columns; negative reaches the left side */
        int l0 = BATTLE_VIEW_LEFT - shift, r0 = BATTLE_VIEW_RIGHT + shift;
        for (int x = l0; x < a; x++)
            mid[x] = beam ? band[a + (((x - a) % BEAM_STEP) + BEAM_STEP) % BEAM_STEP] : bg;
        for (int x = b; x < r0; x++)
            mid[x] = beam ? band[b - BEAM_STEP + (x - b) % BEAM_STEP] : bg;
        for (int x = BATTLE_VIEW_LEFT; x < a; x++) mid[x - shift] = band[x];
        for (int x = b; x < BATTLE_VIEW_RIGHT; x++) mid[x + shift] = band[x];
        for (int x = -e; x < l0; x++)
            mid[x] = band[BATTLE_VIEW_LEFT + (((x - l0) % FACE) + FACE) % FACE];
        for (int x = r0; x < pw - e; x++)
            mid[x] = band[BATTLE_VIEW_RIGHT - FACE + (x - r0) % FACE];
    }
    return bg | 0xff000000u;
}

/* The redesigned battle's edge fade (owner mockup, December 5, 2026): the
 * widened wall darkens toward both frame edges in two dithered steps, each a
 * step down the NES palette's brightness rows (0x2n -> 0x1n -> 0x0n ->
 * black), so it works for any corridor's colours. Within FADE picture
 * columns of either end of the picture, never inside the game's own 256,
 * with a 4x4 Bayer threshold anchored to the game's columns. View rows only. */
#define FADE 128
extern uint32_t hw_palette_argb[512];

static uint32_t darker(uint32_t c) {
    for (int i = 0; i < 64; i++)
        if ((hw_palette_argb[i] | 0xff000000u) == (c | 0xff000000u)) {
            if ((i & 15) >= 13 || i < 16) return 0xff000000u | hw_palette_argb[0x0f];
            return 0xff000000u | hw_palette_argb[i - 16];
        }
    return 0xff000000u | hw_palette_argb[0x0f];
}

void fe_battle_fade(uint32_t *w, int pw, int e) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int fade = e < FADE ? e : FADE;
    if (fade < 4) return;
    uint32_t last_c = 0, last_d = 0;
    for (int y = BATTLE_VIEW_TOP; y < BATTLE_VIEW_BOTTOM; y++) {
        uint32_t *row = w + (size_t)y * pw;
        for (int side = 0; side < 2; side++)
            for (int d = 0; d < fade; d++) {
                int x = side ? pw - 1 - d : d;
                uint32_t c = row[x];
                if (c != last_c) { last_c = c; last_d = darker(c); }
                double t = (double)d / fade, thr = (bayer[y & 3][(x - e) & 3] + 0.5) / 16;
                if (t < 0.5) row[x] = 2 * t > thr ? last_d : 0xff000000u | hw_palette_argb[0x0f];
                else if (!(2 * t - 1 > thr)) row[x] = last_d;
            }
    }
}

/* ---- Party panels ---- */
static void draw_tiles(FeCanvas *c, int x, int y, const uint8_t *tiles, int n, uint32_t color) {
    for (int i = 0; i < n; i++) fe_tile(c, x + 8 * i, y, tiles[i], color);
}

void fe_draw_tool_icon(FeCanvas *c, int x, int y, int id) { if (id >= 0 && id < 5) draw_icon(c->px, c->w, c->h, x, y, id, 10); }

uint32_t fe_character_color(int id) { return tool_color[id >= 0 && id < 5 ? id : 0]; }

int fe_draw_name(FeCanvas *c, int x, int y, int id, uint32_t color) {
    uint8_t cart[8192];
    if (id < 0 || id >= 5 || !sh_machine_battery(cart)) return 0;
    int n = 6;
    while (n && cart[0x128 + id * 6 + n - 1] == 0xff) n--;
    draw_tiles(c, x, y, cart + 0x128 + id * 6, n, color);
    return 8 * n;
}

static void titled_window(FeCanvas *c, int x, int y, int w, int h, const char *title) {
    fe_window(c, x, y, w, h);
    int tw = fe_text_width(title);
    fe_fill(c, x + 12, y, tw + 8, 8, fe_color(C_BLACK));
    fe_text(c, x + 16, y, title, fe_color(C_WHITE));
}

int fe_life_height(void) { return (FE_PANEL_TOP + 5 * 20 + 8 + 7) & ~7; }

/* In the redesigned battle (battle.c) the character whose turn it is gets a
 * band and the cursor, and the switch keys go (switching does nothing there). */
void fe_draw_life(FeCanvas *c, int x, int y, int battle) {
    Member m[5];
    int n = read_party(m), h = fe_life_height();
    titled_window(c, x, y, FE_PANEL_W, h, "Life");
    for (int i = 0; i < n; i++) {
        int ry = y + FE_PANEL_TOP + i * 20;
        uint32_t name_color = fe_color(m[i].active ? 0x21 : C_WHITE);
        if (battle && m[i].active) {
            fe_fill(c, x + 6, ry - 3, FE_PANEL_W - 12, 19, fe_color(C_BAND));
            fe_glyph(c, x + 9, ry, G_RIGHT, fe_color(C_WHITE));
        }
        /* The key that switches to this character, when the keyboard is in use. */
        int key = fe.s.bind[ACT_CHOOSE1 + i].key[0];
        if (!battle && !fe.last_pad && key && fe.s.control_hints) fe_input_glyph(c, x + 7, ry - 2, 0, key, 0);
        if (fe.s.tool_icons) draw_icon(c->px, c->w, c->h, x + 23, ry - 1, i, 10);
        else if (m[i].active && !battle) fe_tile(c, x + 24, ry, 0xfe, fe_color(C_WHITE));
        draw_tiles(c, x + 35, ry, m[i].name, m[i].name_len, name_color);
        char hp[16];
        snprintf(hp, sizeof(hp), "%d/%d", m[i].hp, m[i].max);
        fe_text(c, x + FE_PANEL_W - 8 - fe_text_width(hp), ry, hp, fe_color(C_WHITE));
        int bar_x = x + 35, bar_w = FE_PANEL_W - 8 - 35;
        int fillw = m[i].max > 0 ? bar_w * (m[i].hp > m[i].max ? m[i].max : m[i].hp) / m[i].max : 0;
        int ratio4 = m[i].max > 0 ? m[i].hp * 4 / m[i].max : 0;   /* < 1/4 low, < 1/2 hurt */
        fe_fill(c, bar_x, ry + 11, bar_w, 3, fe_color(C_GRAY));
        fe_fill(c, bar_x, ry + 11, fillw, 3, fe_color(ratio4 < 1 ? 0x16 : ratio4 < 2 ? 0x28 : 0x2a));
    }
}

/* Each character carries up to four items (the signature tool, two carried
 * items and the equipped weapon), one per row under the name. With five
 * characters at four items that is 282 rows, more than the panel has beside
 * the playfield or in the battle. So when the full list does not fit, every
 * character but the active one folds to a single row: the name, and the
 * first item at the right with "+n" for the rest. The active character keeps
 * the full list. The folded panel needs at most 122 rows. */
static int items_of(const Member *m) {
    int items = 0;
    for (int s = 0; s < 4; s++) items += m->items[s] != 0;
    return items;
}

/* fold 0: every list in full; 1: everyone but the active character on one
 * row; 2: everyone on one row (a panel too short even for 1). */
static int folded_row(const Member *m, int fold) { return fold == 2 || (fold == 1 && !m->active); }

static int tool_height(const Member *m, int n, int fold) {
    int h = FE_PANEL_TOP + 8;
    for (int i = 0; i < n; i++)
        h += folded_row(&m[i], fold) ? 12 : 12 + 10 * (items_of(&m[i]) ? items_of(&m[i]) : 1);
    return (h + 7) & ~7;
}

static int tool_fold(const Member *m, int n, int max_h) {
    int fold = 0;
    while (fold < 2 && tool_height(m, n, fold) > max_h) fold++;
    return fold;
}

int fe_tool_height_within(int max_h) {
    Member m[5];
    int n = read_party(m);
    return tool_height(m, n, tool_fold(m, n, max_h));
}

int fe_tool_height(void) { return fe_tool_height_within(1 << 20); }

const char *fe_item_name(int item, char *out, size_t len) {
    if (len) out[0] = 0;
    if (item > 0 && item < ITEMS && item_len[item]) fe_tiles_text(item_tiles[item], item_len[item], out, len);
    return out;
}

static void draw_item(FeCanvas *c, int x, int y, int item, int max_chars, uint32_t color) {
    int len = item < ITEMS ? item_len[item] : 0;
    if (len) draw_tiles(c, x, y, item_tiles[item], len > max_chars ? max_chars : len, color);
    else { char t[8]; snprintf(t, sizeof(t), "$%02X", item); fe_text(c, x, y, t, color); }
}

/* For the inventory (inventory.c): an item's name as the game's tiles. */
int fe_item_width(int item) { return item > 0 && item < ITEMS && item_len[item] ? 8 * item_len[item] : 24; }
int fe_draw_item(FeCanvas *c, int x, int y, int item, int max_chars, uint32_t color) {
    draw_item(c, x, y, item, max_chars, color);
    int w = fe_item_width(item);
    return w > 8 * max_chars ? 8 * max_chars : w;
}

void fe_draw_tool(FeCanvas *c, int x, int y, int max_h, int battle) {
    Member m[5];
    int n = read_party(m), fold = tool_fold(m, n, max_h), h = tool_height(m, n, fold);
    if (h > max_h) h = max_h & ~7;
    titled_window(c, x, y, FE_PANEL_W, h, "Tool");
    int ry = y + FE_PANEL_TOP, bottom = y + h - 8, max_chars = (FE_PANEL_W - 32 - 8) / 8;
    for (int i = 0; i < n && ry + 8 <= bottom; i++) {
        uint32_t name_color = fe_color(m[i].active ? 0x21 : C_WHITE);
        int items = items_of(&m[i]), folded = folded_row(&m[i], fold);
        if (battle && m[i].active)
            fe_fill(c, x + 6, ry - 2, FE_PANEL_W - 12, folded ? 12 : 12 + 10 * (items ? items : 1), fe_color(C_BAND));
        if (fe.s.tool_icons) draw_icon(c->px, c->w, c->h, x + 10, ry - 1, i, 10);
        draw_tiles(c, x + 24, ry, m[i].name, m[i].name_len, name_color);
        if (folded) {
            /* One row: the first item at the right, then "+n" for the rest. */
            int first = 0;
            for (int s = 0; s < 4 && !first; s++) first = m[i].items[s];
            char more[4] = "";
            if (items > 1) snprintf(more, sizeof(more), "+%d", items - 1);
            int room = (FE_PANEL_W - 8 - 24 - 8 * m[i].name_len - 8) / 8 - (int)strlen(more);
            if (first && room > 0) {
                int len = first < ITEMS && item_len[first] ? item_len[first] : 3;
                if (len > room) len = room;
                int right = x + FE_PANEL_W - 8 - 8 * (int)strlen(more);
                draw_item(c, right - 8 * len, ry, first, len, fe_color(C_LIGHT));
                fe_text(c, right, ry, more, fe_color(C_GRAY));
            } else if (!first) fe_text(c, x + FE_PANEL_W - 8 - 40, ry, "Empty", fe_color(C_GRAY));
            ry += 12;
            continue;
        }
        ry += 12;
        int shown = 0;
        for (int s = 0; s < 4; s++) {
            int item = m[i].items[s];
            if (!item) continue;
            if (ry + 8 > bottom) break;
            /* Slot 3 is the equipped weapon; in a battle the active
             * character's items are white on the band. */
            uint32_t color = fe_color(battle && m[i].active ? C_WHITE : s == 3 ? C_ACCENT : C_LIGHT);
            draw_item(c, x + 32, ry, item, max_chars, color);
            ry += 10;
            shown++;
        }
        if (!shown && ry + 8 <= bottom) { fe_text(c, x + 32, ry, "Empty", fe_color(C_GRAY)); ry += 10; }
    }
}

/* ---- Control hints: the field's shortcuts, for the last device used ---- */
static const struct { int action; const char *label; } hint_rows[] = {
    {ACT_ITEMS, "Items"}, {ACT_LOOK, "Look"}, {ACT_INVITE, "Invite"},
    {ACT_SWITCH, "Switch"}, {-1, "hold: wheel"}, {ACT_MENU, "Menu"},
};
#define HINT_ROWS ((int)(sizeof(hint_rows) / sizeof(hint_rows[0])))

int fe_hints_height(void) { return (FE_PANEL_TOP + HINT_ROWS * 13 + 6 + 7) & ~7; }

void fe_draw_hints(FeCanvas *c, int x, int y) {
    titled_window(c, x, y, FE_PANEL_W, fe_hints_height(), "Controls");
    int pad = fe.last_pad, fam = fe_family(), codes[HINT_ROWS], label_x = 44;
    /* The labels start clear of the widest glyph (a gamepad's Menu button is wide). */
    for (int i = 0; i < HINT_ROWS; i++) {
        codes[i] = -1;
        if (hint_rows[i].action < 0) continue;
        const FeBinding *b = &fe.s.bind[hint_rows[i].action];
        codes[i] = pad ? b->pad : b->key[0];
        if (!pad && hint_rows[i].action == ACT_MENU) codes[i] = 41;   /* Esc always opens the menu */
        if ((pad ? codes[i] >= 0 : codes[i] > 0) && 8 + fe_input_glyph_width(pad, codes[i], fam) + 6 > label_x)
            label_x = 8 + fe_input_glyph_width(pad, codes[i], fam) + 6;
    }
    for (int i = 0; i < HINT_ROWS; i++) {
        int ry = y + FE_PANEL_TOP + i * 13, code = codes[i];
        if (hint_rows[i].action < 0) { fe_text(c, x + label_x, ry, hint_rows[i].label, fe_color(C_LIGHT)); continue; }
        if (pad ? code >= 0 : code > 0) fe_input_glyph(c, x + 8, ry - 2, pad, code, fam);
        else fe_text(c, x + 12, ry, "-", fe_color(C_GRAY));
        fe_text(c, x + label_x, ry, hint_rows[i].label, fe_color(C_WHITE));
    }
}

/* ---- Character wheel: five seats around the centre, clockwise from the top ---- */
void fe_draw_wheel(FeCanvas *c, int selected, unsigned mask, int active) {
    static const int seat_x[5] = {0, 62, 38, -38, -62}, seat_y[5] = {-58, -18, 46, 46, -18};
    Member m[5];
    int n = read_party(m);
    int cx = c->w / 2, cy = c->h / 2 - 8;
    fe_blend(c, 0, 0, c->w, c->h, 0x80000000u);
    for (int i = 0; i < 5; i++) {
        int w = 64, h = 32, x = (cx + seat_x[i] - w / 2) & ~1, y = cy + seat_y[i] - h / 2;
        int available = (mask >> i) & 1;
        fe_window(c, x, y, w, h);
        if (i == selected) fe_fill(c, x + 4, y + 4, w - 8, h - 8, fe_color(C_FOCUS));
        if (fe.s.tool_icons && available) draw_icon(c->px, c->w, c->h, x + 8, y + 11, i, 10);
        uint32_t color = fe_color(!available ? C_GRAY : i == active ? 0x21 : C_WHITE);
        if (i < n) draw_tiles(c, x + 20, y + 12, m[i].name, m[i].name_len > 5 ? 5 : m[i].name_len, color);
    }
    const char *title = "Switch to";
    fe_text(c, cx - fe_text_width(title) / 2, cy + 10, title, fe_color(C_LIGHT));
    /* Hints: release the Next character input to switch, Back to cancel. */
    int pad = fe.last_pad, fam = fe_family();
    int sw = pad ? fe.s.bind[ACT_SWITCH].pad : fe.s.bind[ACT_SWITCH].key[0];
    int back = pad ? FE_PAD_B : (fe.s.bind[ACT_BACK].key[0] ? fe.s.bind[ACT_BACK].key[0] : 41);
    const char *a = "Release to switch", *b = "Cancel";
    int total = fe_input_glyph_width(pad, sw, fam) + 4 + fe_text_width(a) + 14 + fe_input_glyph_width(pad, back, fam) + 4 + fe_text_width(b);
    int x = (c->w - total) / 2, y = c->h - 15;
    fe_blend(c, 0, c->h - 18, c->w, 18, 0xd0000000u);
    x += fe_input_glyph(c, x, y, pad, sw, fam) + 4;
    x += fe_text(c, x, y + 2, a, fe_color(C_WHITE)) + 14;
    x += fe_input_glyph(c, x, y, pad, back, fam) + 4;
    fe_text(c, x, y + 2, b, fe_color(C_WHITE));
}
