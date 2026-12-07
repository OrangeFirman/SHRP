/* The redesigned inventory (Wide), from the owner's mockup, December 6, 2026
 * (docs/mockups/inventory-redesign/SPEC.md; docs/frontend.md, "The
 * inventory").
 *
 * While the game's Item command is open ($51 = 4, $53 = 1), one panel in the
 * middle of the frame takes the place of its windows: a column per group
 * member in the game's window order (the leader, then places 1-4), each with
 * the tool icon, name and HP, then the four slots as cells (the signature
 * tool, two carried items, the weapon), empty ones drawn as such. Under the
 * grid a detail pane names the focused item, its owner and slot, a line about
 * it, and whether its effect is in use; along the bottom, the buttons that do
 * something now.
 *
 * The game's windows still open and run underneath (core/hooks/party.inc
 * opens five); the front end only draws over them (frontend.c leaves them
 * out of the picture). Nothing here writes to the machine:
 *   - The focus is the game's own cursor: $89 indexes its list of four rows
 *     per window ($88 = 8, list 0A:$BAF7), so Up and Down move within a
 *     column and Left and Right four rows, one column. frontend.c holds back
 *     a Down on a column's last row, which the game would carry to the next
 *     column's top.
 *   - Confirm opens the game's Use/Move window ($54 = 3, $88 = 6; $89 its
 *     row), drawn here as a popover beside the cell. The game uses a tool
 *     whichever row is picked and moves into an empty slot whichever row is
 *     picked (0F:$D656), so the row that does nothing there is greyed.
 *   - Move asks for a target with the same cursor ($54 = 4, $88 = 8; the
 *     source is $06F1). The cells show what the swap would give, by the
 *     game's own rule (0F:$D82F): never into a tool's row, not two empty
 *     slots, weapon slots only with weapon slots, and the two Runes ($3B,
 *     $3C) only within one character.
 *   - The game's messages ("Can't exchange.") are taken from its text
 *     printer as it composes them (as the battle log does) and shown in the
 *     detail pane.
 * Use leads on to the game's own windows (a target to pick, a message about
 * the item), which show as they are: the panel gives way.
 *
 * Names, item names and symbols are the game's tiles from the player's ROM.
 * The category icons and the swap glyph are our own drawings, from the
 * mockup. The descriptions are our own writing. */
#include <stdio.h>
#include <string.h>
#include "fe_internal.h"
#include "machine.h"

#define COLW 80
#define GAP 4
#define PAD 16
#define CELL_H 20
#define HEAD_Y 14
#define GRID_Y 34
#define GRID_H 95
static const int row_y[4] = {0, 26, 49, 75};

enum { ST_OFF, ST_BROWSE, ST_ACTION, ST_TARGET, ST_MESSAGE, ST_CLOSING };

static struct {
    uint8_t seen[20];      /* the slots when Items was last closed, by character and slot */
    int seen_valid;
    uint8_t fresh[20];     /* picked up since: the "new" pip, until focused */
    int was_open;
    uint8_t page[160];     /* the message being printed, as tiles */
    int page_n, last_c9, last_cb, last_cf;
} inv;

/* ---- The game's state ---- */

/* In game ($50 = 1): the prologue before it also runs mode 4, with $53 as
 * its own sub-step (symbols/routines.md). */
static int item_open(const uint8_t *r) { return r[0x50] == 1 && r[0x51] == 4 && r[0x53] == 1; }

/* The game's cursor list is live: $88 holds the last item window the game
 * opened. Step 0 opens the first character's window as window 5, the second
 * as 7 and the third as 8 (0F:D5BD, D5E1, D5F9; window 6 is Use/Move), and a
 * group of four or five keeps 8 (traced December 6, 2026). */
static int on_list(const uint8_t *r) {
    int owners[5], n = sh_item_windows(owners);
    return r[0x88] == (n <= 1 ? 5 : n == 2 ? 7 : 8);
}

static int state(const uint8_t *r) {
    if (!item_open(r)) return ST_OFF;
    int step = r[0x54];
    if (r[0x52] == 4) return ST_CLOSING;           /* Back: the windows are being cleared */
    if (step <= 2) return ST_BROWSE;
    if (step == 3) return r[0x88] == 6 ? ST_ACTION : ST_BROWSE;
    if (step == 4) {
        if (on_list(r)) return ST_TARGET;
        if (r[0x88] == 0 && (r[0xc8] || r[0xc2] == 1)) return ST_MESSAGE;
        return ST_BROWSE;
    }
    /* Use: only a plain message stays here; anything else is the game's. */
    if (r[0x88] == 0 && r[0xc2] == 1) return ST_MESSAGE;
    return ST_OFF;
}

int fe_inventory_state(void) { return state(sh_machine_ram()); }

/* The panel is up: the Item command is open and the frame has room. */
int fe_inventory_active(int fits) { return fits && fe.s.item_menu && state(sh_machine_ram()) != ST_OFF; }

/* frontend.c: a Down on a column's last row is held back. */
int fe_inventory_block_down(void) {
    const uint8_t *r = sh_machine_ram();
    int s = state(r);
    return (s == ST_BROWSE || s == ST_TARGET) && on_list(r) && (r[0x89] & 3) == 3;
}

typedef struct { int n, owner[5], hp[5], max[5]; uint8_t slot[5][4], effect[5]; } Party;

static int hp_at(const uint8_t *cart, unsigned lo) {
    int v = (int16_t)(cart[lo] | (cart[lo + 5] << 8)) + 1;
    return v < 0 ? 0 : v;
}

static int read_party(Party *p) {
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return 0;
    p->n = sh_item_windows(p->owner);
    for (int w = 0; w < p->n; w++) {
        int id = p->owner[w];
        p->hp[w] = hp_at(cart, 0x194 + id);
        p->max[w] = hp_at(cart, 0x19e + id);
        p->effect[w] = cart[0x27d + id];
        for (int s = 0; s < 4; s++) p->slot[w][s] = cart[0x255 + s * 5 + id];
    }
    return p->n;
}

/* Move's rule (0F:$D82F): source cell a, target cell b (window * 4 + row). */
static int rune(int item) { return item == 0x3b || item == 0x3c; }
static int move_valid(const Party *p, int a, int b) {
    int wa = a >> 2, ra = a & 3, wb = b >> 2, rb = b & 3;
    if (wa >= p->n || wb >= p->n || rb == 0 || ra == 0) return 0;
    int ia = p->slot[wa][ra], ib = p->slot[wb][rb];
    if (!ia && !ib) return 0;
    if ((ra == 3) != (rb == 3)) return 0;
    if ((rune(ia) || rune(ib)) && p->owner[wa] != p->owner[wb]) return 0;
    return 1;
}

/* ---- The message, from the text printer ---- */

static void take_line(const uint8_t *r) {
    int cf = r[0xcf];
    if (cf > 0x800 - 0x754 - 20) return;
    if (!cf) inv.page_n = 0;
    uint8_t line[20];
    int n = 0;
    for (int i = 0; i < 20; i++) {
        uint8_t t = r[0x754 + cf + i];
        if (t < 0xa0 || t >= 0xfb) t = 0xff;
        if (t == 0xff && (!n || line[n - 1] == 0xff)) continue;
        line[n++] = t;
    }
    while (n && line[n - 1] == 0xff) n--;
    if (!n) return;
    if (inv.page_n && inv.page_n < (int)sizeof(inv.page)) inv.page[inv.page_n++] = 0xff;
    for (int i = 0; i < n && inv.page_n < (int)sizeof(inv.page); i++) inv.page[inv.page_n++] = line[i];
}

void fe_inventory_after_frame(void) {
    const uint8_t *r = sh_machine_ram();
    int s = state(r), open = s != ST_OFF;
    if (open && r[0xc8] && r[0xc9] == 2 && (inv.last_c9 != 2 || r[0xcb] != inv.last_cb || r[0xcf] != inv.last_cf)) take_line(r);
    inv.last_c9 = r[0xc9]; inv.last_cb = r[0xcb]; inv.last_cf = r[0xcf];
    if (s == ST_BROWSE || s == ST_ACTION || s == ST_TARGET) inv.page_n = 0;
    Party p;
    if (open && read_party(&p)) {
        if (!inv.was_open) memset(inv.fresh, 0, sizeof(inv.fresh));
        for (int w = 0; w < p.n; w++)
            for (int k = 0; k < 4; k++) {
                int i = p.owner[w] * 4 + k, item = p.slot[w][k];
                if (!item) inv.fresh[i] = 0;
                else if (!inv.was_open && inv.seen_valid && k && item != inv.seen[i]) inv.fresh[i] = 1;
            }
        if (on_list(r) && (r[0x89] >> 2) < p.n) inv.fresh[p.owner[r[0x89] >> 2] * 4 + (r[0x89] & 3)] = 0;
    }
    if (!open && inv.was_open) {
        uint8_t cart[8192];
        if (sh_machine_battery(cart)) {
            for (int id = 0; id < 5; id++)
                for (int k = 0; k < 4; k++) inv.seen[id * 4 + k] = cart[0x255 + k * 5 + id];
            inv.seen_valid = 1;
        }
    }
    if (!open && !inv.seen_valid) {
        uint8_t cart[8192];
        if (sh_machine_battery(cart)) {
            for (int id = 0; id < 5; id++)
                for (int k = 0; k < 4; k++) inv.seen[id * 4 + k] = cart[0x255 + k * 5 + id];
            inv.seen_valid = 1;
        }
    }
    inv.was_open = open;
}

void fe_inventory_reset(void) { memset(&inv, 0, sizeof(inv)); inv.last_c9 = inv.last_cb = inv.last_cf = -1; }

/* ---- Items: categories and words of our own ---- */

enum { CAT_NONE, CAT_TOOL, CAT_WEAPON, CAT_MEDICINE, CAT_OBJECT, CAT_PAPER, CAT_LIGHT };
static int category(int item) {
    if (item >= 1 && item <= 6) return CAT_TOOL;
    if (item >= 0x34) return CAT_WEAPON;
    switch (item) {
    case 0x09: case 0x32: return CAT_MEDICINE;
    case 0x0a: case 0x0e: case 0x0f: case 0x26: case 0x2f: case 0x31: return CAT_LIGHT;
    case 0x2d: case 0x33: return CAT_PAPER;
    default: return item ? CAT_OBJECT : CAT_NONE;
    }
}
/* The signature tools' owners, for their icons: Camera Taro, Vacuum Asuka,
 * Key Emi, +Kit Akiko, Lighter Kazuo; the second Camera is Taro's too. */
static int tool_owner(int item) {
    static const int owner[7] = {-1, 2, 3, 4, 1, 0, 2};
    return item >= 1 && item <= 6 ? owner[item] : -1;
}
/* A line per item (December 6, 2026, drafted for the owner to review). The
 * names the game prints are short ("+Kit", "F-Lite", a key or blade tile after
 * a word), so the line says what the thing is; what an item does is said only
 * where it is known from the game's code or is the tool's well-known use. */
static const char *const item_lines[0x48] = {
    [0x01] = "Taro's camera, for photographing the frescoes.",
    [0x02] = "Asuka's vacuum cleaner, for dust and broken glass.",
    [0x03] = "Emi's key, for locked doors.",
    [0x04] = "Akiko's first-aid kit, for treating ailments.",
    [0x05] = "Kazuo's lighter. It sets things alight.",
    [0x06] = "Taro's camera, for photographing the frescoes.",
    [0x07] = "A worn broom.",
    [0x08] = "A length of wire.",
    [0x09] = "A bottle of pills.",
    [0x0a] = "A box of matches.",
    [0x0b] = "A plank of wood.",
    [0x0c] = "A plank of wood.",
    [0x0d] = "A coil of rope.",
    [0x0e] = "A torch.",
    [0x0f] = "A portable light.",
    [0x10] = "A wooden mallet.",
    [0x11] = "A pair of boots.",
    [0x12] = "A bow.",
    [0x13] = "A metal pail.",
    [0x14] = "A pickax.",
    [0x15] = "A heavy log.",
    [0x16] = "A length of pipe.",
    [0x17] = "A shovel.",
    [0x18] = "A gemstone.",
    [0x19] = "A jade ring.",
    [0x1a] = "A key marked Two.",
    [0x1b] = "A gold key.",
    [0x1c] = "A key marked Low.",
    [0x1d] = "A dirk, a long dagger.",
    [0x1e] = "A magnet.",
    [0x1f] = "A pulley.",
    [0x20] = "A box.",
    [0x21] = "A set of tools.",
    [0x22] = "An iron key.",
    [0x23] = "A spear from a suit of armor.",
    [0x24] = "A slide.",
    [0x25] = "A can of gas.",
    [0x27] = "A ladder.",
    [0x28] = "The key to a diary.",
    [0x29] = "A pair of gloves.",
    [0x2a] = "An ax.",
    [0x2b] = "A coffin.",
    [0x2c] = "A fire extinguisher.",
    [0x2d] = "A photograph.",
    [0x2e] = "A dress.",
    [0x2f] = "A flashlight.",
    [0x30] = "A ruby ring.",
    [0x31] = "A blue candle.",
    [0x32] = "A tonic. It restores health.",
    [0x33] = "A diary.",
    [0x34] = "A fruit knife.",
    [0x35] = "A shiv, a crude short blade.",
    [0x36] = "A gleaming knife.",
    [0x37] = "A silver knife.",
    [0x38] = "An oak spear.",
    [0x39] = "An old spear.",
    [0x3a] = "A shiny spear.",
    [0x3b] = "A spear carved with runes. It stays with whoever holds it.",
    [0x3c] = "An ax carved with runes. It stays with whoever holds it.",
    [0x3d] = "A heavy ax.",
    [0x3e] = "A cutting ax.",
    [0x3f] = "A silver ax.",
    [0x40] = "An old sword.",
    [0x41] = "A longsword.",
    [0x42] = "A silver sword.",
    [0x43] = "The Soul sword.",
    [0x44] = "A wooden club.",
    [0x45] = "A mace.",
    [0x46] = "A pitchfork.",
    [0x47] = "A fork.",
};
static const char *description(int item, int lit) {
    if (item == 0x26)
        return lit ? "Lit. Dark rooms show around the holder's group while it burns."
                   : "A wax candle. Lit, it shows dark rooms around the holder's group.";
    if (item > 0 && item < 0x48 && item_lines[item]) return item_lines[item];
    return category(item) == CAT_WEAPON ? "A weapon." : "";
}

/* ---- Drawing ---- */

static uint32_t dim(uint32_t c, float k) {
    uint32_t r = (uint32_t)((c >> 16 & 255) * k), g = (uint32_t)((c >> 8 & 255) * k), b = (uint32_t)((c & 255) * k);
    return 0xff000000u | r << 16 | g << 8 | b;
}

static const char *const cat_art[7][10] = {
    [CAT_WEAPON] = {"........==", ".......=#=", "......=#+=", ".....=#+=.", "..=.=#+=..", "..==#+=...",
                    "...=+=....", "..=+==....", ".=+=.=....", "=+=......."},
    [CAT_MEDICINE] = {"...====...", "...=##=...", "....==....", "..======..", ".=##++++=.", ".=#++#++=.",
                      ".=++###+=.", ".=+++#++=.", ".=++++++=.", "..======.."},
    [CAT_OBJECT] = {"..........", "..======..", ".=######=.", "=++++++++=", "=+==++==+=", "=++++++++=",
                    "=+++==+++=", "=++++++++=", "==========", ".........."},
    [CAT_PAPER] = {".=======..", ".=####=+=.", ".=#++++++=", ".=#=====+=", ".=+++++++=", ".=+=====+=",
                   ".=+++++++=", ".=+====++=", ".=+++++++=", ".========="},
    [CAT_LIGHT] = {"....#.....", "...#+#....", "...#+#....", "....=.....", "...====...", "...=##=...",
                   "...=#+=...", "...=#+=...", "..======..", ".========."},
};
static const uint32_t cat_color[7] = {0, 0, 0xffbcc4d0, 0xffe06060, 0xffb88048, 0xffe4d098, 0xfff0b050};

static void cat_icon(FeCanvas *c, int x, int y, int cat, float k) {
    if (cat < CAT_WEAPON || cat > CAT_LIGHT) return;
    for (int j = 0; j < 10; j++)
        for (int i = 0; i < 10; i++) {
            char ch = cat_art[cat][j][i];
            uint32_t col = ch == '#' ? 0xfffff6d8 : ch == '=' ? 0xff807568 : ch == '+' ? cat_color[cat] : 0;
            if (col && x + i >= 0 && x + i < c->w && y + j >= 0 && y + j < c->h) c->px[(y + j) * c->w + x + i] = dim(col, k);
        }
}

static void item_icon(FeCanvas *c, int x, int y, int item, float k) {
    int owner = tool_owner(item);
    if (owner >= 0) {
        if (k >= 0.99f) fe_draw_tool_icon(c, x, y, owner);
        else {   /* the tool icon, dimmed: drawn to a scratch cell first */
            uint32_t buf[100] = {0};
            FeCanvas s = {buf, 10, 10};
            fe_draw_tool_icon(&s, 0, 0, owner);
            for (int j = 0; j < 10; j++)
                for (int i = 0; i < 10; i++)
                    if (buf[j * 10 + i] && x + i < c->w && y + j < c->h) c->px[(y + j) * c->w + x + i] = dim(buf[j * 10 + i], k);
        }
        return;
    }
    cat_icon(c, x, y, category(item), k);
}

static void dotted(FeCanvas *c, int x, int y, int w, int h, uint32_t col, int dash) {
    for (int i = 0; i < w; i++)
        if ((i / dash) % 2 == 0) { fe_fill(c, x + i, y, 1, 1, col); fe_fill(c, x + i, y + h - 1, 1, 1, col); }
    for (int j = 0; j < h; j++)
        if ((j / dash) % 2 == 0) { fe_fill(c, x, y + j, 1, 1, col); fe_fill(c, x + w - 1, y + j, 1, 1, col); }
}

static const char *const swap_art[7] = {"..#....", ".###...", "#.#....", "..#.#..", "....#.#", "...###.", "....#.."};
static void swap_glyph(FeCanvas *c, int x, int y, uint32_t col) {
    for (int j = 0; j < 7; j++)
        for (int i = 0; i < 7; i++)
            if (swap_art[j][i] == '#') fe_fill(c, x + i, y + j, 1, 1, col);
}

enum { CELL_NORMAL, CELL_FOCUS, CELL_TARGET, CELL_CHOSEN, CELL_SOURCE };
static void cell(FeCanvas *c, int x, int y, int item, int row, int kind, float k, int show, int pip, int swap) {
    uint32_t white = fe_color(C_WHITE), outline = fe_color(0x2d), blue = fe_color(0x21);
    if (kind == CELL_FOCUS || kind == CELL_CHOSEN) {
        fe_fill(c, x, y, COLW, CELL_H, fe_color(C_BAND));
        fe_frame_box(c, x, y, COLW, CELL_H, white);
    } else if (kind == CELL_TARGET) fe_frame_box(c, x, y, COLW, CELL_H, blue);
    else if (kind == CELL_SOURCE) dotted(c, x, y, COLW, CELL_H, white, 3);
    else if (!item) dotted(c, x, y, COLW, CELL_H, dim(outline, k), 1);
    else fe_frame_box(c, x, y, COLW, CELL_H, dim(outline, k));
    if (!show) {
        if (row == 3) cat_icon(c, x + 4, y + 5, CAT_WEAPON, 0.3f * k);
        fe_text(c, x + 18, y + 7, "empty", kind == CELL_TARGET ? blue : dim(fe_color(C_GRAY), k));
        return;
    }
    item_icon(c, x + 4, y + 5, show, k);
    uint32_t col = kind == CELL_FOCUS || kind == CELL_CHOSEN || row ? white : fe_color(C_LIGHT);
    fe_draw_item(c, x + 18, y + 7, show, 7, dim(col, k));
    if (pip) fe_fill(c, x + COLW - 6, y + 3, 3, 3, pip == 1 ? fe_color(C_ACCENT) : fe_color(0x21));
    if (swap) swap_glyph(c, x + COLW - 11, y + 6, white);
}

static int wrap_text(const char *s, int width, char out[][64], int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        int len = (int)strlen(s), take = len < width ? len : width;
        if (take < len) { while (take > 0 && s[take] != ' ') take--; if (!take) take = width; }
        if (take > 63) take = 63;
        memcpy(out[n], s, (size_t)take);
        out[n][take] = 0;
        n++;
        s += take;
    }
    return n;
}

/* The message's tiles, wrapped at `width` characters. */
static int wrap_tiles(const uint8_t *t, int n, int width, uint8_t out[][48], int lens[], int max) {
    int count = 0, i = 0;
    if (width > 48) width = 48;
    while (i < n && count < max) {
        while (i < n && t[i] == 0xff) i++;
        if (i >= n) break;
        int take = n - i;
        if (take > width) { take = width; while (take > 0 && t[i + take] != 0xff) take--; if (!take) take = width; }
        memcpy(out[count], t + i, (size_t)take);
        lens[count++] = take;
        i += take;
    }
    return count;
}

int fe_inventory_width(void) {
    Party p;
    int n = read_party(&p) ? p.n : 3;
    int grid = n * COLW + (n - 1) * GAP;
    return grid + 2 * PAD > 352 ? grid + 2 * PAD : 352;
}
int fe_inventory_height(void) { return 216; }

static void hints(FeCanvas *c, int cx, int y, const int *nav, const char *const *label, const int *on, int count) {
    int fam = fe_family(), widths[4], total = 0;
    for (int i = 0; i < count; i++) {
        int is_pad, code = fe_hint_input(nav[i], &is_pad);
        widths[i] = fe_input_glyph_width(is_pad, code, fam) + 4 + fe_text_width(label[i]);
        total += widths[i] + (i ? 16 : 0);
    }
    int x = cx - total / 2;
    for (int i = 0; i < count; i++) {
        int is_pad, code = fe_hint_input(nav[i], &is_pad);
        int gw = fe_input_glyph(c, x, y - 2, is_pad, code, fam);
        fe_text(c, x + gw + 4, y, label[i], on[i] ? fe_color(C_WHITE) : fe_color(C_GRAY));
        x += widths[i] + 16;
    }
}

static const char *slot_word(int row) { return row == 0 ? "signature tool" : row == 3 ? "weapon slot" : "carried"; }

void fe_draw_inventory(FeCanvas *c, int x0, int y0) {
    const uint8_t *r = sh_machine_ram();
    Party p;
    if (!read_party(&p) || !p.n) return;
    int s = state(r);
    int w = fe_inventory_width(), h = fe_inventory_height();
    int grid_w = p.n * COLW + (p.n - 1) * GAP, gx = x0 + (w - grid_w) / 2;
    uint32_t white = fe_color(C_WHITE);

    fe_window(c, x0, y0, w, h);
    fe_fill(c, x0 + 12, y0, fe_text_width("Items") + 8, 8, fe_color(C_BLACK));
    fe_text(c, x0 + 16, y0, "Items", white);

    int cursor = on_list(r) || s == ST_ACTION ? (s == ST_ACTION ? (int)r[0x6f2] : (int)r[0x89]) : -1;
    if (s == ST_MESSAGE || s == ST_CLOSING) cursor = -1;
    int source = s == ST_TARGET ? r[0x6f1] : -1;
    if (cursor >= p.n * 4) cursor = -1;
    if (source >= p.n * 4) source = -1;
    int active = sh_active_actor();

    /* Headers: tool icon, name, HP. */
    for (int wi = 0; wi < p.n; wi++) {
        int cx = gx + wi * (COLW + GAP), id = p.owner[wi];
        fe_draw_tool_icon(c, cx + 1, y0 + HEAD_Y - 1, id);
        uint32_t nc = fe_color(id == active ? 0x21 : C_WHITE);
        int nw = fe_draw_name(c, cx + 14, y0 + HEAD_Y, id, nc);
        int under = s == ST_TARGET ? cursor : cursor >= 0 ? cursor : -1;
        if (under >= 0 && under >> 2 == wi) fe_fill(c, cx + 14, y0 + HEAD_Y + 9, nw, 1, s == ST_TARGET ? fe_color(0x21) : white);
        int fillw = p.max[wi] > 0 ? COLW * (p.hp[wi] > p.max[wi] ? p.max[wi] : p.hp[wi]) / p.max[wi] : 0;
        int ratio4 = p.max[wi] > 0 ? p.hp[wi] * 4 / p.max[wi] : 0;
        fe_fill(c, cx, y0 + 26, COLW, 3, fe_color(0x2d));
        fe_fill(c, cx, y0 + 26, fillw, 3, fe_color(ratio4 < 1 ? 0x16 : ratio4 < 2 ? 0x28 : 0x2a));
    }

    /* The grid. */
    int src_item = source >= 0 ? p.slot[source >> 2][source & 3] : 0;
    for (int wi = 0; wi < p.n; wi++)
        for (int row = 0; row < 4; row++) {
            int i = wi * 4 + row, cx = gx + wi * (COLW + GAP), cy = y0 + GRID_Y + row_y[row];
            int item = p.slot[wi][row], show = item, kind = CELL_NORMAL, swap = 0;
            float k = 1;
            int lit = 0;
            for (int m = 0; m < p.n; m++) lit |= item && row && p.effect[m] == item;
            int pip = lit ? 1 : inv.fresh[p.owner[wi] * 4 + row] ? 2 : 0;
            if (s == ST_TARGET && source >= 0) {
                if (i == source) {
                    kind = CELL_SOURCE;
                    show = cursor >= 0 && cursor != source && move_valid(&p, source, cursor) ? p.slot[cursor >> 2][cursor & 3] : 0;
                    k = 0.45f;
                    if (cursor == source) { show = item; k = 1; }
                } else if (i == cursor) {
                    kind = CELL_CHOSEN;
                    if (move_valid(&p, source, cursor)) { show = src_item; swap = item != 0; }
                    else k = 0.35f;
                } else if (move_valid(&p, source, i)) kind = CELL_TARGET;
                else k = 0.35f;
            } else if (i == cursor) kind = CELL_FOCUS;
            if (kind == CELL_SOURCE && k < 1) pip = 0;
            cell(c, cx, cy, item, row, kind, k, show, kind == CELL_CHOSEN ? 0 : pip, swap);
        }

    /* The detail pane: a divider with the icon and the name, the owner and
     * slot, two lines. */
    int dy = y0 + GRID_Y + GRID_H + 10;
    for (int xx = x0 + 8; xx < x0 + w - 8; xx += 8) fe_tile(c, xx, dy, 0xfc, white);
    int focus = s == ST_TARGET ? source : cursor;
    int fitem = focus >= 0 ? p.slot[focus >> 2][focus & 3] : 0;
    char line[96] = "", tag[16] = "";
    uint32_t tag_col = white;
    char body[200] = "";
    int label_x = x0 + 30;
    if (s == ST_MESSAGE) {
        /* The game's message, as it prints. */
        uint32_t scratch[8 * 64];
        FeCanvas probe = {scratch, 64, 8};
        int nw = fe_draw_name(&probe, 0, 0, active, white);
        fe_fill(c, x0 + 12, dy, nw + 8, 8, fe_color(C_BLACK));
        fe_draw_name(c, x0 + 16, dy, active, white);
        uint8_t lines[3][48];
        int lens[3], n = wrap_tiles(inv.page, inv.page_n, (w - 32) / 8, lines, lens, 3);
        for (int i = 0; i < n; i++)
            for (int k = 0; k < lens[i]; k++) fe_tile(c, x0 + 16 + 8 * k, dy + 14 + 11 * i, lines[i][k], white);
    } else if (fitem || focus >= 0) {
        int fw = focus >> 2, frow = focus & 3, owner = p.owner[fw];
        int lit = 0;
        for (int m = 0; m < p.n; m++) lit |= fitem && frow && p.effect[m] == fitem;
        int lw = 0;
        if (fitem) {
            char name[24];
            fe_item_name(fitem, name, sizeof(name));
            lw = (s == ST_TARGET ? fe_text_width("Move ") : 0) + fe_item_width(fitem);
            fe_fill(c, x0 + 12, dy, label_x - (x0 + 12) + lw + 4, 8, fe_color(C_BLACK));
            item_icon(c, x0 + 16, dy - 1, fitem, 1);
            int tx = label_x;
            if (s == ST_TARGET) tx += fe_text(c, tx, dy, "Move ", white);
            fe_draw_item(c, tx, dy, fitem, 16, white);
        } else {
            const char *label = s == ST_TARGET ? "Move" : "Empty";
            fe_fill(c, x0 + 12, dy, fe_text_width(label) + 8, 8, fe_color(C_BLACK));
            fe_text(c, x0 + 16, dy, label, white);
        }
        if (s == ST_TARGET && cursor >= 0) {
            int tw = cursor >> 2, trow = cursor & 3, titem = p.slot[tw][trow];
            int ok = move_valid(&p, source, cursor) && cursor != source;
            int ox = x0 + 16;
            ox += fe_text(c, ox, dy + 13, "To ", fe_color(C_GRAY));
            ox += fe_draw_name(c, ox, dy + 13, p.owner[tw], fe_color(C_GRAY));
            snprintf(line, sizeof(line), " - %s", slot_word(trow));
            fe_text(c, ox, dy + 13, line, fe_color(C_GRAY));
            line[0] = 0;
            if (ok && titem) { snprintf(tag, sizeof(tag), "Swap"); }
            if (!ok) snprintf(body, sizeof(body), "%s", cursor == source ? "Pick another slot."
                              : trow == 0 ? "Signature tools stay with their owners."
                              : (frow == 3) != (trow == 3) ? "Weapons fit weapon slots only."
                              : !fitem && !titem ? "Both slots are empty." : "Can't exchange.");
            else if (titem) {
                char tn[24], fnm[24];
                fe_item_name(titem, tn, sizeof(tn));
                (void)fnm;
                snprintf(body, sizeof(body), "%s comes back.%s", tn, frow == 3 ? " Weapons fit weapon slots only." : "");
            } else snprintf(body, sizeof(body), "%s", frow == 3 ? "Weapons fit weapon slots only." : "");
        } else {
            int ox = x0 + 16;
            ox += fe_draw_name(c, ox, dy + 13, owner, fe_color(C_GRAY));
            snprintf(line, sizeof(line), " - %s", slot_word(frow));
            fe_text(c, ox, dy + 13, line, fe_color(C_GRAY));
            if (lit) { snprintf(tag, sizeof(tag), "In use"); tag_col = fe_color(C_ACCENT); }
            snprintf(body, sizeof(body), "%s", fitem ? description(fitem, lit) : frow == 3 ? "An empty weapon slot." : frow ? "An empty slot. Move an item here." : "");
        }
        if (tag[0]) fe_text(c, x0 + w - 16 - fe_text_width(tag), dy + 13, tag, tag_col);
        char wrapped[2][64];
        int n = wrap_text(body, (w - 32) / 8, wrapped, 2);
        for (int i = 0; i < n; i++) fe_text(c, x0 + 16, dy + 26 + 11 * i, wrapped[i], fe_color(C_LIGHT));
    }

    /* The Use/Move popover, the game's window beside its cell. */
    if (s == ST_ACTION && cursor >= 0) {
        int cw = cursor >> 2, crow = cursor & 3, item = p.slot[cw][crow];
        int cx = gx + cw * (COLW + GAP), cy = y0 + GRID_Y + row_y[crow];
        int pw = 72, ph = 40, px = cx + COLW, py = cy - 4;
        if (px + pw > x0 + w - 4) px = cx - pw;
        fe_window(c, px, py, pw, ph);
        static const char *const rows[2] = {"Use", "Move"};
        int useless = crow == 0 ? 1 : !item ? 0 : -1;   /* the row the game ignores here */
        for (int i = 0; i < 2; i++) {
            int ry = py + 10 + 12 * i;
            if (r[0x89] == i) {
                fe_fill(c, px + 5, ry - 2, pw - 10, 11, fe_color(C_BAND));
                fe_glyph(c, px + 7, ry, G_RIGHT, white);
            }
            fe_text(c, px + 18, ry, rows[i], i == useless ? fe_color(C_GRAY) : white);
        }
    }

    /* The buttons that do something now. */
    int hy = y0 + h - 22;
    if (s == ST_TARGET) {
        static const int nav[2] = {NAV_CONFIRM, NAV_BACK};
        static const char *const lab[2] = {"Place", "Cancel"};
        int on[2] = {cursor >= 0 && source >= 0 && move_valid(&p, source, cursor) && cursor != source, 1};
        hints(c, x0 + w / 2, hy, nav, lab, on, 2);
    } else if (s == ST_ACTION) {
        static const int nav[2] = {NAV_CONFIRM, NAV_BACK};
        static const char *const lab[2] = {"Select", "Back"};
        static const int on[2] = {1, 1};
        hints(c, x0 + w / 2, hy, nav, lab, on, 2);
    } else if (s == ST_MESSAGE) {
        static const int nav[1] = {NAV_CONFIRM};
        static const char *const lab[1] = {"Next"};
        static const int on[1] = {1};
        hints(c, x0 + w / 2, hy, nav, lab, on, 1);
    } else if (s == ST_BROWSE) {
        static const int nav[2] = {NAV_CONFIRM, NAV_BACK};
        static const char *const lab[2] = {"Select", "Close"};
        static const int on[2] = {1, 1};
        hints(c, x0 + w / 2, hy, nav, lab, on, 2);
    }
}
