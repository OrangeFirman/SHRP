/* The redesigned battle screen (Wide), from the owner's mockup, December 5,
 * 2026 (docs/mockups/battle-redesign/SPEC.md; docs/wide.md, "The battle").
 *
 * In Wide with the party panels shown, a battle is one centred block: the
 * widened corridor, and under it one centre window in place of the game's
 * two battle windows, which are hidden. Life and Tool rise beside it
 * (frontend.c places them; wide.c draws them).
 *
 * The centre window shows what the game's windows would:
 *   - By default, a log of the battle's messages, newest at the bottom. Each
 *     line is taken from the game's text printer as it composes it (the line
 *     buffer at $0754 + $CF, on the frame $C9 becomes 2), so the window's
 *     scrolling and wiping never repeat or cut a line. A window's lines join
 *     into one entry until the printer starts again at the top ($CF = 0),
 *     wrapped at 36 characters. Under the log a divider
 *     names the character whose turn it is ($6179), then an action bar of the
 *     five commands. While the game waits for a command ($88 = 12, template
 *     $C2 = 21) the bar shows the game's own cursor ($89); otherwise no button
 *     is selected.
 *   - While the game shows a list (Tool's items, $88 = 10; Call's names,
 *     $88 = 15) the log's place holds that list, transcribed, with the game's
 *     cursor row, and the bar marks the command being carried out.
 *   - During Pray (template 17) the log's place shows the game's own Pray
 *     window, copied pixel for pixel.
 *   - Any other window shows the game's whole window band, copied pixel for
 *     pixel, so nothing the game shows is ever lost.
 * The enemy's name sits at the top right of the window.
 *
 * Input: the bar is one row, so while it is up Left and Right reach the game
 * as its own Up and Down (frontend.c). Those move the same cursor through the
 * same order (Attack, Tool, Call, Pray, Run). The game's cursor stops at both
 * ends, and the bar follows it rather than drive it with extra presses.
 *
 * Nothing here changes the machine. Everything is read from RAM, cartridge
 * RAM, the nametables and the finished picture. Text stays as the game's
 * tiles, so the Font setting applies. Names come from cartridge RAM: the
 * characters' at $6128, the enemy's at $602A, where $FCB8 copies it from the
 * player's ROM when the battle starts (symbols/README.md). The action icons
 * are our own drawings. */
#include <string.h>
#include "fe_internal.h"
#include "layout/layout.h"
#include "machine.h"

int fe_visible_tile_row(const ShLine *line, const uint8_t *tiles, int mirror, uint8_t row[32]);

enum { T_CORNER = 0xfb, T_HORIZ = 0xfc, T_VERT = 0xfd, T_CURSOR = 0xfe, T_BLANK = 0xff };
enum { CMD_ATTACK, CMD_TOOL, CMD_CALL, CMD_PRAY, CMD_RUN, CMD_COUNT };

#define LOG_MAX 40      /* lines kept */
#define LOG_W 36        /* characters per line */
#define LOG_SHOWN 5
#define PAGE_MAX 160
typedef struct { uint8_t t[LOG_W]; int n; } Line;

static struct {
    Line log[LOG_MAX];
    int log_n;
    uint8_t page[PAGE_MAX];   /* the window's lines so far, joined by a space */
    int page_n;
    int in_battle;
    int last_c9, last_cb, last_cf;
    int seed;                 /* a state was loaded: take the message on screen */
} b;

/* ---- The game's windows, as tiles ---- */

/* Screen tile rows 18-29 hold the battle's windows; row 18 is their top edge. */
#define ROW0 18
#define ROWS 12
typedef struct { uint8_t t[ROWS][32]; int origin; } Grid;
typedef struct { int c0, c1; } Seg;            /* a window's left and right border columns */
typedef struct { uint8_t t[32]; int n; } Text;

static void read_grid(Grid *g) {
    const ShLine *lines = sh_machine_lines();
    const uint8_t *tiles = sh_machine_ciram();
    int mirror = sh_machine_mirroring();
    for (int r = 0; r < ROWS; r++) {
        int origin = fe_visible_tile_row(&lines[(ROW0 + r) * 8 + 3], tiles, mirror, g->t[r]);
        if (!r) g->origin = origin;
    }
}

/* The windows whose top edge is row 18, left to right: the spans between
 * corner tiles. Neighbouring windows share a corner column. */
static int segments(const Grid *g, Seg *out, int max) {
    int n = 0, last = -1;
    for (int c = 0; c < 32; c++) {
        if (g->t[0][c] != T_CORNER) continue;
        if (last >= 0 && c - last >= 3 && n < max) out[n++] = (Seg){last, c};
        last = c;
    }
    return n;
}

static int is_text(int t) { return t >= 0xa0 && t < T_CORNER; }

static void trim(Text *e) {
    int start = 0;
    while (start < e->n && e->t[start] == T_BLANK) start++;
    memmove(e->t, e->t + start, (size_t)(e->n - start));
    e->n -= start;
    while (e->n && e->t[e->n - 1] == T_BLANK) e->n--;
}

/* The rows of a window that hold text, top to bottom, down to its bottom
 * edge. The game's cursor tile counts as blank. */
static int entries(const Grid *g, Seg s, Text *out, int max) {
    int n = 0;
    for (int r = 1; r < ROWS && n < max; r++) {
        int border = 0, text = 0;
        for (int c = s.c0 + 1; c < s.c1; c++) { border |= g->t[r][c] == T_HORIZ; text |= is_text(g->t[r][c]); }
        if (border) break;
        if (!text) continue;
        Text *e = &out[n++];
        e->n = 0;
        for (int c = s.c0 + 1; c < s.c1 && e->n < 32; c++) e->t[e->n++] = is_text(g->t[r][c]) ? g->t[r][c] : T_BLANK;
        trim(e);
    }
    return n;
}

/* ---- The log ---- */

static int wrap(const uint8_t *t, int n, Line *out, int max) {
    int count = 0, i = 0;
    while (i < n && count < max) {
        while (i < n && t[i] == T_BLANK) i++;
        if (i >= n) break;
        int take = n - i;
        if (take > LOG_W) {
            take = LOG_W;
            while (take > 0 && t[i + take] != T_BLANK) take--;
            if (!take) take = LOG_W;
        }
        int len = take;
        while (len && t[i + len - 1] == T_BLANK) len--;
        out[count].n = len;
        memcpy(out[count].t, t + i, (size_t)len);
        count++;
        i += take;
    }
    return count;
}

static void commit(void) {
    if (!b.page_n) return;
    Line lines[PAGE_MAX / LOG_W + 2];
    int n = wrap(b.page, b.page_n, lines, (int)(sizeof(lines) / sizeof(lines[0])));
    for (int i = 0; i < n; i++) {
        if (b.log_n == LOG_MAX) { memmove(b.log, b.log + 1, sizeof(Line) * (LOG_MAX - 1)); b.log_n--; }
        b.log[b.log_n++] = lines[i];
    }
    b.page_n = 0;
}

/* A line the printer just composed: its 20 tiles at $0754 + $CF. Tiles
 * outside the font (below $A0) and runs of blanks (names are padded to six)
 * become one blank. */
static void take_line(const uint8_t *r) {
    int cf = r[0xcf];
    if (cf > 0x800 - 0x754 - 20) return;
    if (!cf) commit();   /* the printer starts the window again */
    uint8_t line[20];
    int n = 0;
    for (int i = 0; i < 20; i++) {
        uint8_t t = r[0x754 + cf + i];
        if (t < 0xa0 || t >= T_CORNER) t = T_BLANK;
        if (t == T_BLANK && (!n || line[n - 1] == T_BLANK)) continue;
        line[n++] = t;
    }
    while (n && line[n - 1] == T_BLANK) n--;
    if (!n) return;
    if (b.page_n && b.page_n < PAGE_MAX) b.page[b.page_n++] = T_BLANK;
    for (int i = 0; i < n && b.page_n < PAGE_MAX; i++) b.page[b.page_n++] = line[i];
}

static void clear(void) {
    b.log_n = 0;
    b.page_n = 0;
    b.last_c9 = b.last_cb = b.last_cf = -1;
}

/* After a load the printer's earlier lines are gone, but the game's message
 * window still shows them: transcribe it once, so a message waiting for
 * Confirm is not a blank log. Only while the printer is idle or waiting, so
 * a line half printed is not taken twice. */
static void seed(const uint8_t *r) {
    if (r[0x88] || r[0xc2] == 17 || (r[0xc8] && r[0xc9] != 4)) return;
    Grid g;
    read_grid(&g);
    Seg s[8];
    if (!segments(&g, s, 8)) return;
    Text e[8];
    int rows = entries(&g, s[0], e, 8);
    for (int i = 0; i < rows; i++) {
        if (b.page_n && b.page_n < PAGE_MAX) b.page[b.page_n++] = T_BLANK;
        for (int k = 0; k < e[i].n && b.page_n < PAGE_MAX; k++) b.page[b.page_n++] = e[i].t[k];
    }
}

void fe_battle_reset(void) {
    clear();
    b.seed = 1;
}

void fe_battle_after_frame(void) {
    const uint8_t *r = sh_machine_ram();
    int battle = r[0x51] == 10;
    if (battle != b.in_battle) { clear(); b.in_battle = battle; }   /* a load into a battle keeps its seed */
    if (!battle) { b.seed = 0; return; }
    if (b.seed) { b.seed = 0; seed(r); }
    /* Handler 1 ($C3ED) composes a line and sets $C9 to 2; handler 2 prints
     * it on a later frame, so the composed line is seen here. */
    if (r[0xc8] && r[0xc9] == 2 && (b.last_c9 != 2 || r[0xcb] != b.last_cb || r[0xcf] != b.last_cf)) take_line(r);
    b.last_c9 = r[0xc9]; b.last_cb = r[0xcb]; b.last_cf = r[0xcf];
}

/* ---- For the tests: the log and the enemy's name as text ---- */
int fe_battle_log_line(int age, char *out, size_t len) {
    Line page[PAGE_MAX / LOG_W + 2];
    int pn = wrap(b.page, b.page_n, page, (int)(sizeof(page) / sizeof(page[0])));
    const Line *l = age < pn ? &page[pn - 1 - age] : age - pn < b.log_n ? &b.log[b.log_n - 1 - (age - pn)] : NULL;
    if (!l || !len) return 0;
    fe_tiles_text(l->t, l->n, out, len);
    return 1;
}

int fe_battle_enemy(char *out, size_t len) {
    uint8_t cart[8192], t[16];
    int n = 0;
    if (!len || !sh_machine_battery(cart)) return 0;
    for (; n < 16 && cart[0x2a + n] != 0xff; n++) t[n] = cart[0x2a + n] < 0x5f ? (uint8_t)(cart[0x2a + n] + 0xa0) : T_BLANK;
    return fe_tiles_text(t, n, out, len) > 0;
}

/* The battle's picture is up: its corridor frame, and not the field or the
 * black of the opening (the frame test alone accepts a dark room). */
int fe_battle_frame(void) { return sh_machine_ram()[0x51] == 10 && !fe_battle_intro_before() && fe_battle_guard(sh_machine_argb()); }

int fe_battle_command_open(void) {
    const uint8_t *r = sh_machine_ram();
    return r[0x51] == 10 && r[0x88] == 12 && r[0xc2] == 21;
}

/* ---- Icons: our own 16x16 drawings, solid shapes in one colour ---- */
static const char *const action_icon[CMD_COUNT][16] = {
    [CMD_ATTACK] = {
        ".............###", "............####", "...........#####", "..........#####.",
        ".........#####..", "........#####...", ".......#####....", "..##..#####.....",
        "..###.####......", "...#######......", "....#####.......", "...######.......",
        "..###..##.......", ".###............", "###.............", "##.............."},
    [CMD_CALL] = {
        "................", "..############..", ".##############.", ".##############.",
        ".##############.", ".###..#..#..###.", ".###..#..#..###.", ".##############.",
        ".##############.", "..############..", "......####......", "......###.......",
        "......##........", "......#.........", "................", "................"},
    [CMD_PRAY] = {
        ".......#........", ".......##.......", "......###.......", "......####......",
        "......####......", ".......##.......", ".......#........", ".....######.....",
        ".....######.....", ".....######.....", ".....######.....", ".....######.....",
        ".....######.....", ".....######.....", "...##########...", "...##########..."},
    [CMD_RUN] = {
        "................", ".#######........", ".#######........", ".#######........",
        ".#######...#....", ".#######...##...", ".#######.######.", ".#####.#.#######",
        ".#######.######.", ".#######...##...", ".#######...#....", ".#######........",
        ".#######........", ".#######........", "................", "................"},
};
/* The Tool button shows the character's own tool. */
static const char *const tool_icon[5][16] = {
    {   /* Kazuo: the lighter */
        ".......#........", "......###.......", "......####......", ".....#####......",
        "......###.......", "....########....", "....########....", "....##....##....",
        "....########....", "....########....", "....########....", "....########....",
        "....########....", "....########....", "....########....", "................"},
    {   /* Akiko: the first-aid kit */
        "................", "................", "......####......", ".....#....#.....",
        ".##############.", ".##############.", ".######..######.", ".######..######.",
        ".####......####.", ".####......####.", ".######..######.", ".######..######.",
        ".##############.", ".##############.", "................", "................"},
    {   /* Taro: the camera */
        "................", "................", "................", "...##..#####....",
        ".##############.", ".#####....#####.", ".####......####.", ".###..####..###.",
        ".###..####..###.", ".###..####..###.", ".####......####.", ".#####....#####.",
        ".##############.", ".##############.", "................", "................"},
    {   /* Asuka: the vacuum */
        "................", "..........###...", ".........##.##..", "........##...##.",
        "........#.....#.", ".......##.....#.", ".......#......#.", ".#####.#......#.",
        "#######.......#.", "#######.......#.", "#######.......#.", "#######......###",
        ".#####......####", "..#..#.....#####", "................", "................"},
    {   /* Emi: the key */
        "................", "................", "................", "................",
        "..####..........", ".######.........", "###..###########", "###..###########",
        ".######.....##.#", "..####......##.#", "................", "................",
        "................", "................", "................", "................"},
};

static void draw_icon16(FeCanvas *c, int x, int y, const char *const rows[16], uint32_t color) {
    for (int r = 0; r < 16; r++)
        for (int k = 0; k < 16 && rows[r][k]; k++)
            if (rows[r][k] == '#') fe_fill(c, x + k, y + r, 1, 1, color);
}

/* ---- The centre window ---- */
enum { M_LOG, M_LIST, M_PRAY, M_BAND };

static void tiles_at(FeCanvas *c, int x, int y, const uint8_t *t, int n, uint32_t color) {
    for (int i = 0; i < n; i++) fe_tile(c, x + 8 * i, y, t[i], color);
}

/* Picture pixels into the canvas, 1:1. */
static void copy_picture(FeCanvas *c, int dx, int dy, const uint32_t *pic, int sx, int sy, int w, int h) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (sx + i >= 0 && sx + i < 256 && sy + j >= 0 && sy + j < 240)
                fe_fill(c, dx + i, dy + j, 1, 1, pic[(sy + j) * 256 + sx + i] | 0xff000000u);
}

static void draw_log(FeCanvas *c, int x, int y) {
    Line shown[LOG_SHOWN + 8];
    int n = 0;
    int from = b.log_n > LOG_SHOWN ? b.log_n - LOG_SHOWN : 0;
    for (int i = from; i < b.log_n; i++) shown[n++] = b.log[i];
    Line page[PAGE_MAX / LOG_W + 2];
    int pn = wrap(b.page, b.page_n, page, (int)(sizeof(page) / sizeof(page[0])));
    for (int i = 0; i < pn && n < (int)(sizeof(shown) / sizeof(shown[0])); i++) shown[n++] = page[i];
    int first = n > LOG_SHOWN ? n - LOG_SHOWN : 0;
    for (int i = first; i < n; i++) {
        int age = n - 1 - i;   /* 0 the newest */
        uint32_t color = fe_color(age == 0 ? C_WHITE : age < 3 ? C_LIGHT : C_GRAY);
        tiles_at(c, x + 16, y + 12 + 11 * (i - first), shown[i].t, shown[i].n, color);
    }
    /* A message waiting for Confirm: its glyph after the newest line, as
     * the prompts put it on the game's dialogue box (owner report, December
     * 6, 2026: the battle seemed slow to start, held by "Grave!!"). */
    const uint8_t *r = sh_machine_ram();
    int is_pad, code;
    if (n && fe.s.prompts && r[0xc8] && r[0xc9] == 4 && !r[0x88] && (code = fe_confirm_glyph(&is_pad)) > (is_pad ? -1 : 0)) {
        int gx = x + 16 + 8 * shown[n - 1].n + 6, gy = y + 12 + 11 * (n - 1 - first) - 3;
        if (gx + fe_input_glyph_width(is_pad, code, fe_family()) <= x + FE_BATTLE_W - 12)
            fe_input_glyph(c, gx, gy, is_pad, code, fe_family());
    }
}

static void draw_list(FeCanvas *c, int x, int y, const char *title, const Text *e, int n, int cursor) {
    fe_text(c, x + 16, y + 12, title, fe_color(C_LIGHT));
    int rows = LOG_SHOWN - 1, top = 0;
    if (cursor >= rows) top = cursor - rows + 1;
    for (int i = top; i < n && i < top + rows; i++) {
        int ly = y + 12 + 11 * (i - top + 1);
        if (i == cursor) {
            fe_fill(c, x + 12, ly - 2, FE_BATTLE_W - 24, 11, fe_color(C_BAND));
            fe_glyph(c, x + 16, ly, G_RIGHT, fe_color(C_WHITE));
        }
        tiles_at(c, x + 28, ly, e[i].t, e[i].n > LOG_W - 2 ? LOG_W - 2 : e[i].n, fe_color(i == cursor ? C_WHITE : C_LIGHT));
    }
}

static void draw_enemy(FeCanvas *c, int x, int y, const uint8_t *cart) {
    uint8_t name[16];
    int n = 0;
    while (n < 16 && cart[0x2a + n] != 0xff) {
        int code = cart[0x2a + n];
        name[n++] = code < 0x5f ? (uint8_t)(code + 0xa0) : T_BLANK;
    }
    if (!n) return;
    int w = 8 * n + 8, nx = x + FE_BATTLE_W - 12 - w;
    fe_fill(c, nx, y - 1, w, 10, fe_color(0x06));
    tiles_at(c, nx + 4, y, name, n, fe_color(C_WHITE));
}

static void draw_divider(FeCanvas *c, int x, int y, int actor) {
    uint32_t white = fe_color(C_WHITE);
    int dy = y + 69;
    for (int i = x + 8; i < x + FE_BATTLE_W - 8; i += 8) fe_tile(c, i, dy, T_HORIZ, white);
    fe_tile(c, x, dy, T_VERT, white);
    fe_tile(c, x + FE_BATTLE_W - 8, dy, T_VERT, white);
    if (actor < 0 || actor > 4) return;
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return;
    int len = 6;
    while (len && cart[0x128 + actor * 6 + len - 1] == 0xff) len--;
    int icon = fe.s.tool_icons ? 12 : 0;
    fe_fill(c, x + 12, dy, icon + 8 * len + 8, 8, fe_color(C_BLACK));
    if (icon) fe_draw_tool_icon(c, x + 16, dy - 1, actor);
    fe_draw_name(c, x + 16 + icon, dy, actor, fe_color(0x21));
}

static void draw_bar(FeCanvas *c, int x, int y, int chosen, int actor) {
    static const char *const label[CMD_COUNT] = {"Attack", "Tool", "Call", "Pray", "Run"};
    int bw = 54, bh = 38, gap = 3, total = CMD_COUNT * bw + (CMD_COUNT - 1) * gap;
    int bx0 = x + (FE_BATTLE_W - total) / 2, by = y + 82;
    for (int i = 0; i < CMD_COUNT; i++) {
        int bx = bx0 + i * (bw + gap), sel = i == chosen;
        if (sel) fe_fill(c, bx, by, bw, bh, fe_color(C_BAND));
        fe_frame_box(c, bx, by, bw, bh, fe_color(sel ? C_WHITE : C_GRAY));
        const char *const *icon = i == CMD_TOOL && actor >= 0 && actor < 5 ? tool_icon[actor] : action_icon[i];
        if (icon[0]) draw_icon16(c, bx + 19, by + 5, icon, fe_color(sel ? C_WHITE : C_GRAY));
        int lw = fe_text_width(label[i]);
        fe_text(c, bx + (bw - lw) / 2 + 1, by + 26, label[i], fe_color(sel ? C_WHITE : C_LIGHT));
    }
}

void fe_draw_battle(FeCanvas *c, int x, int y, const uint32_t *pic) {
    const uint8_t *r = sh_machine_ram();
    uint8_t cart[8192];
    int have_cart = sh_machine_battery(cart);
    fe_window(c, x, y, FE_BATTLE_W, FE_BATTLE_H);
    if (have_cart) draw_enemy(c, x, y, cart);
    int actor = have_cart ? cart[0x179] : -1;
    Grid g;
    read_grid(&g);
    Seg s[8];
    int ns = segments(&g, s, 8), mode = M_LOG, chosen = -1;
    Text e[8];
    int n = 0;
    Seg list = {0, 0};
    if (fe_battle_command_open()) chosen = r[0x89] < CMD_COUNT ? r[0x89] : -1;
    else if ((r[0x88] == 10 && ns >= 2) || (r[0x88] == 15 && ns >= 1)) {
        list = r[0x88] == 10 ? s[1] : s[ns - 1];
        n = entries(&g, list, e, 8);
        mode = n ? M_LIST : M_BAND;
        chosen = r[0x88] == 10 ? CMD_TOOL : CMD_CALL;
    } else if (!r[0x88] && r[0xc2] == 17 && ns >= 1) { mode = M_PRAY; chosen = CMD_PRAY; }
    else if (r[0x88]) mode = M_BAND;
    if (mode == M_BAND) {
        /* A window this screen does not know: the game's whole window band. */
        copy_picture(c, x + (FE_BATTLE_W - 224) / 2, y + (FE_BATTLE_H - 88) / 2, pic, 16, BATTLE_WINDOWS_ROW, 224, 88);
        return;
    }
    if (mode == M_LOG) draw_log(c, x, y);
    else if (mode == M_LIST) draw_list(c, x, y, chosen == CMD_TOOL ? "Tool" : "Call", e, n, r[0x89]);
    else {
        /* Pray: the inside of the game's window, rows 19-25. */
        int w = (s[0].c1 - s[0].c0 - 1) * 8;
        if (w > FE_BATTLE_W - 16) w = FE_BATTLE_W - 16;
        copy_picture(c, x + (FE_BATTLE_W - w) / 2, y + 10, pic, g.origin + (s[0].c0 + 1) * 8, (ROW0 + 1) * 8, w, 56);
    }
    draw_divider(c, x, y, actor);
    draw_bar(c, x, y, chosen, actor);
}
