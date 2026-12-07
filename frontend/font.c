/* Readable fonts for the game's text and the front end's own menus.
 *
 * The English patch's font (draw.c, read from the player's ROM) is a brushy,
 * slanted hand. The Font setting (Access tab) swaps it for one of two fonts
 * of our own drawing: Clear (bold, upright) or Thin (one-pixel strokes). The
 * owner asked for a more readable font, December 5, 2026.
 *
 * The game draws its text as background tiles $A0-$FF from the pattern table
 * at $1000. fe_font_picture() finds those tiles in the finished picture from
 * what the PPU used for each line (scroll, pattern table, mirroring), checks
 * that the pattern bytes in CHR RAM are still the patch's font and that the
 * picture shows exactly that glyph, then redraws the cell in the same two
 * colours. Pixels a sprite covers keep the sprite. It reads machine state
 * and writes only the presented picture: game state, timing and save states
 * never change.
 *
 * Every glyph below is our own drawing. Tile numbers are the only thing
 * taken from the game, and nothing here contains game bytes. Tiles that are
 * not letters (the trident $CC, item symbols $F1-$F3 and $F5-$F6, window
 * borders, the cursor) are left as the game draws them. */
#include <string.h>
#include "fe_internal.h"
#include "machine.h"

typedef struct { char ch; const char *rows[8]; } Art;
static const Art clear_art[] = {
    {'A', {"..###..", ".##.##.", "##...##", "##...##", "#######", "##...##", "##...##"}},
    {'B', {"######.", "##...##", "##...##", "######.", "##...##", "##...##", "######."}},
    {'C', {".#####.", "##...##", "##.....", "##.....", "##.....", "##...##", ".#####."}},
    {'D', {"#####..", "##..##.", "##...##", "##...##", "##...##", "##..##.", "#####.."}},
    {'E', {"#######", "##.....", "##.....", "######.", "##.....", "##.....", "#######"}},
    {'F', {"#######", "##.....", "##.....", "######.", "##.....", "##.....", "##....."}},
    {'G', {".#####.", "##...##", "##.....", "##.####", "##...##", "##...##", ".#####."}},
    {'H', {"##...##", "##...##", "##...##", "#######", "##...##", "##...##", "##...##"}},
    {'I', {"######", "..##..", "..##..", "..##..", "..##..", "..##..", "######"}},
    {'J', {"....###", ".....##", ".....##", ".....##", "##...##", "##...##", ".#####."}},
    {'K', {"##...##", "##..##.", "##.##..", "####...", "##.##..", "##..##.", "##...##"}},
    {'L', {"##.....", "##.....", "##.....", "##.....", "##.....", "##.....", "#######"}},
    {'M', {"##...##", "###.###", "#######", "##.#.##", "##...##", "##...##", "##...##"}},
    {'N', {"##...##", "###..##", "####.##", "##.####", "##..###", "##...##", "##...##"}},
    {'O', {".#####.", "##...##", "##...##", "##...##", "##...##", "##...##", ".#####."}},
    {'P', {"######.", "##...##", "##...##", "######.", "##.....", "##.....", "##....."}},
    {'Q', {".#####.", "##...##", "##...##", "##...##", "##.#.##", "##..##.", ".###.##"}},
    {'R', {"######.", "##...##", "##...##", "######.", "##.##..", "##..##.", "##...##"}},
    {'S', {".#####.", "##...##", "##.....", ".#####.", ".....##", "##...##", ".#####."}},
    {'T', {"######", "..##..", "..##..", "..##..", "..##..", "..##..", "..##.."}},
    {'U', {"##...##", "##...##", "##...##", "##...##", "##...##", "##...##", ".#####."}},
    {'V', {"##...##", "##...##", "##...##", "##...##", ".##.##.", "..###..", "...#..."}},
    {'W', {"##...##", "##...##", "##...##", "##.#.##", "#######", "###.###", "##...##"}},
    {'X', {"##...##", "##...##", ".##.##.", "..###..", ".##.##.", "##...##", "##...##"}},
    {'Y', {"##..##", "##..##", "##..##", ".####.", "..##..", "..##..", "..##.."}},
    {'Z', {"#######", ".....##", "....##.", "...##..", "..##...", ".##....", "#######"}},
    {'a', {"......", "......", ".####.", "....##", ".#####", "##..##", ".#####"}},
    {'b', {"##....", "##....", "#####.", "##..##", "##..##", "##..##", "#####."}},
    {'c', {"......", "......", ".####.", "##..##", "##....", "##..##", ".####."}},
    {'d', {"....##", "....##", ".#####", "##..##", "##..##", "##..##", ".#####"}},
    {'e', {"......", "......", ".####.", "##..##", "######", "##....", ".####."}},
    {'f', {"..###", ".##..", ".##..", "####.", ".##..", ".##..", ".##.."}},
    {'g', {"......", "......", ".#####", "##..##", "##..##", ".#####", "....##", ".####."}},
    {'h', {"##....", "##....", "#####.", "##..##", "##..##", "##..##", "##..##"}},
    {'i', {".##.", "....", "###.", ".##.", ".##.", ".##.", "####"}},
    {'j', {"...##", ".....", "..###", "...##", "...##", "...##", "##.##", ".###."}},
    {'k', {"##....", "##....", "##..##", "##.##.", "####..", "##.##.", "##..##"}},
    {'l', {"###.", ".##.", ".##.", ".##.", ".##.", ".##.", "####"}},
    {'m', {".......", ".......", "###.##.", "##.#.##", "##.#.##", "##.#.##", "##...##"}},
    {'n', {"......", "......", "#####.", "##..##", "##..##", "##..##", "##..##"}},
    {'o', {"......", "......", ".####.", "##..##", "##..##", "##..##", ".####."}},
    {'p', {"......", "......", "#####.", "##..##", "##..##", "#####.", "##....", "##...."}},
    {'q', {"......", "......", ".#####", "##..##", "##..##", ".#####", "....##", "....##"}},
    {'r', {"......", "......", "##.###", "###...", "##....", "##....", "##...."}},
    {'s', {"......", "......", ".#####", "##....", ".####.", "....##", "#####."}},
    {'t', {".##...", ".##...", "#####.", ".##...", ".##...", ".##...", "..###."}},
    {'u', {"......", "......", "##..##", "##..##", "##..##", "##..##", ".#####"}},
    {'v', {"......", "......", "##..##", "##..##", "##..##", ".####.", "..##.."}},
    {'w', {".......", ".......", "##...##", "##.#.##", "##.#.##", "##.#.##", ".##.##."}},
    {'x', {"......", "......", "##..##", ".####.", "..##..", ".####.", "##..##"}},
    {'y', {"......", "......", "##..##", "##..##", "##..##", ".#####", "....##", ".####."}},
    {'z', {"......", "......", "######", "...##.", "..##..", ".##...", "######"}},
    {'0', {".####.", "##..##", "##.###", "######", "###.##", "##..##", ".####."}},
    {'1', {"..##..", ".###..", "..##..", "..##..", "..##..", "..##..", ".####."}},
    {'2', {".####.", "##..##", "....##", "..###.", ".##...", "##....", "######"}},
    {'3', {".####.", "##..##", "....##", "..###.", "....##", "##..##", ".####."}},
    {'4', {"...###", "..####", ".##.##", "##..##", "######", "....##", "....##"}},
    {'5', {"######", "##....", "#####.", "....##", "....##", "##..##", ".####."}},
    {'6', {"..###.", ".##...", "##....", "#####.", "##..##", "##..##", ".####."}},
    {'7', {"######", "....##", "...##.", "..##..", ".##...", ".##...", ".##..."}},
    {'8', {".####.", "##..##", "##..##", ".####.", "##..##", "##..##", ".####."}},
    {'9', {".####.", "##..##", "##..##", ".#####", "....##", "...##.", ".###.."}},
    {'.', {"..", "..", "..", "..", "..", "##", "##"}},
    {',', {"..", "..", "..", "..", "..", "##", "##", "#."}},
    {':', {"..", "##", "##", "..", "..", "##", "##"}},
    {'!', {"##", "##", "##", "##", "##", "..", "##"}},
    {'?', {".####.", "##..##", "....##", "...##.", "..##..", "......", "..##.."}},
    {'-', {".....", ".....", ".....", "#####"}},
    {'/', {"....##", "...##.", "...##.", "..##..", ".##...", ".##...", "##...."}},
    {'+', {"......", "..##..", "..##..", "######", "..##..", "..##..", "......"}},
    {'\'', {"##", "##"}},
    {'~', {"........", "........", "........", "........", "........", "##.##.##", "##.##.##"}},
    {'(', {"...##", "..##.", ".##..", ".##..", ".##..", "..##.", "...##"}},
    {')', {"##...", ".##..", "..##.", "..##.", "..##.", ".##..", "##..."}},
    {0, {0}}};
static const Art clear_narrow[] = {
    {'s', {".....", ".....", ".####", "##...", ".###.", "...##", "####."}},
    {'t', {".##..", ".##..", "#####", ".##..", ".##..", ".##..", "..###"}},
    {'m', {"......", "......", "#####.", "##.#.#", "##.#.#", "##.#.#", "##.#.#"}},
    {'i', {"##", "..", "##", "##", "##", "##", "##"}},
    {'l', {"##", "##", "##", "##", "##", "##", "##"}},
    {'g', {".....", ".....", ".####", "##.##", "##.##", ".####", "...##", "####."}},
    {'h', {"##...", "##...", "####.", "##.##", "##.##", "##.##", "##.##"}},
    {'v', {".....", ".....", "##.##", "##.##", "##.##", ".###.", "..#.."}},
    {'d', {"...##", "...##", ".####", "##.##", "##.##", "##.##", ".####"}},
    {'r', {".....", ".....", "##.##", "###..", "##...", "##...", "##..."}},
    {'T', {".##.", ".##.", "####", ".##.", ".##.", ".##.", "..##"}},
    {0, {0}}};
static const Art thin_art[] = {
    {'A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}},
    {'C', {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}},
    {'D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."}},
    {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
    {'F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}},
    {'G', {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}},
    {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'J', {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."}},
    {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
    {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
    {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
    {'N', {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"}},
    {'O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}},
    {'Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}},
    {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
    {'S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
    {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
    {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}},
    {'X', {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"}},
    {'Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}},
    {'Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}},
    {'a', {".....", ".....", ".###.", "....#", ".####", "#...#", ".####"}},
    {'b', {"#....", "#....", "####.", "#...#", "#...#", "#...#", "####."}},
    {'c', {".....", ".....", ".###.", "#....", "#....", "#...#", ".###."}},
    {'d', {"....#", "....#", ".####", "#...#", "#...#", "#...#", ".####"}},
    {'e', {".....", ".....", ".###.", "#...#", "#####", "#....", ".###."}},
    {'f', {"..##", ".#..", ".#..", "###.", ".#..", ".#..", ".#.."}},
    {'g', {".....", ".....", ".####", "#...#", "#...#", ".####", "....#", ".###."}},
    {'h', {"#....", "#....", "####.", "#...#", "#...#", "#...#", "#...#"}},
    {'i', {".#.", "...", "##.", ".#.", ".#.", ".#.", "###"}},
    {'j', {"..#", "...", ".##", "..#", "..#", "..#", "#.#", ".#."}},
    {'k', {"#...", "#...", "#..#", "#.#.", "##..", "#.#.", "#..#"}},
    {'l', {"##.", ".#.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'m', {".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#...#"}},
    {'n', {".....", ".....", "####.", "#...#", "#...#", "#...#", "#...#"}},
    {'o', {".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."}},
    {'p', {".....", ".....", "####.", "#...#", "#...#", "####.", "#....", "#...."}},
    {'q', {".....", ".....", ".####", "#...#", "#...#", ".####", "....#", "....#"}},
    {'r', {".....", ".....", "#.##.", "##..#", "#....", "#....", "#...."}},
    {'s', {".....", ".....", ".####", "#....", ".###.", "....#", "####."}},
    {'t', {".#..", ".#..", "###.", ".#..", ".#..", ".#.#", "..#."}},
    {'u', {".....", ".....", "#...#", "#...#", "#...#", "#..##", ".##.#"}},
    {'v', {".....", ".....", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
    {'w', {".....", ".....", "#...#", "#...#", "#.#.#", "#.#.#", ".#.#."}},
    {'x', {".....", ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#"}},
    {'y', {".....", ".....", "#...#", "#...#", "#...#", ".####", "....#", ".###."}},
    {'z', {".....", ".....", "#####", "...#.", "..#..", ".#...", "#####"}},
    {'0', {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}},
    {'1', {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."}},
    {'2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}},
    {'3', {".###.", "#...#", "....#", "..##.", "....#", "#...#", ".###."}},
    {'4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}},
    {'5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}},
    {'6', {"..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."}},
    {'7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}},
    {'8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}},
    {'9', {".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."}},
    {'.', {".", ".", ".", ".", ".", ".", "#"}},
    {',', {"..", "..", "..", "..", "..", ".#", ".#", "#."}},
    {':', {".", ".", "#", ".", ".", "#", "."}},
    {'!', {"#", "#", "#", "#", "#", ".", "#"}},
    {'?', {".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.."}},
    {'-', {"....", "....", "....", "####"}},
    {'/', {"....#", "....#", "...#.", "..#..", ".#...", "#....", "#...."}},
    {'+', {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."}},
    {'\'', {"#", "#"}},
    {'~', {".....", ".....", ".....", ".....", ".....", ".....", "#.#.#"}},
    {'(', {"..#", ".#.", "#..", "#..", "#..", ".#.", "..#"}},
    {')', {"#..", ".#.", "..#", "..#", "..#", ".#.", "#.."}},
    {0, {0}}};
static const Art thin_narrow[] = {
    {'i', {"#", ".", "#", "#", "#", "#", "#"}},
    {'l', {"#", "#", "#", "#", "#", "#", "#"}},
    {'t', {".#..", ".#..", "###.", ".#..", ".#..", ".#.#", "..#."}},
    {'T', {".#..", ".#..", "###.", ".#..", ".#..", ".#.#", "..#."}},
    {0, {0}}};

/* Tiles $A0-$FF: the character each one shows, or 0 (a two-letter tile, or
 * not a letter). '~' is the three-dot ellipsis. $CD is the patch's "i" that
 * joins the "ght" pair ($F9 $FA), as in "Lighter". JMN and TheSiege's
 * translation keeps this layout but for two tiles: $D9 and $F7 together
 * draw "chi" (Taguchi's name, the only text that uses them), where Patch
 * 1.00 has '.' and '+'; build() changes them for it. */
static char single[96] = {
    'A', 'B', 'C', 'D', '.', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',     /* $A0 */
    'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'E', 'a', 'b', 'c', 'd', 'e', 'f',     /* $B0 */
    'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 0, 'i', '?', '!',       /* $C0 */
    's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '~', '.', ',', 0, ':', 0, 0, 0,             /* $D0 */
    0, 0, 0, 0, '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '-', 0,               /* $E0 */
    'Z', 0, 0, 0, '/', 0, 0, '+', 0, 0, 0, 0, 0, 0, 0, 0,                               /* $F0 */
};

static uint8_t glyph[3][96][8], replaced[96], ui[3][G_COUNT][8], has_ui[G_COUNT];
static int built, built_siege;

/* The game runs JMN and TheSiege's translation (roms/manifest.json, a
 * version whose id ends in "-siege"), not Patch 1.00. */
int fe_siege(void) {
    const ShVersion *v = sh_machine_version();
    size_t n = v ? strlen(v->id) : 0;
    return n > 6 && !strcmp(v->id + n - 6, "-siege");
}
static void build(void);

static const Art *find(const Art *set, char ch) {
    for (; set->ch; set++)
        if (set->ch == ch) return set;
    return NULL;
}

static int art_width(const Art *a) {
    int w = 0;
    for (int r = 0; r < 8 && a->rows[r]; r++)
        if ((int)strlen(a->rows[r]) > w) w = (int)strlen(a->rows[r]);
    return w;
}

/* Rows of a 16 px field, so "ght" can span two tiles. */
static void stamp(uint16_t rows[8], const Art *a, int x) {
    for (int r = 0; r < 8 && a->rows[r]; r++)
        for (int b = 0; a->rows[r][b]; b++)
            if (a->rows[r][b] == '#' && x + b >= 0 && x + b < 16) rows[r] |= (uint16_t)(0x8000u >> (x + b));
}

static void store(uint8_t out[8], const uint16_t rows[8], int right_half) {
    for (int r = 0; r < 8; r++) out[r] = (uint8_t)(right_half ? rows[r] & 0xff : rows[r] >> 8);
}

static void centered(uint8_t out[8], const Art *a) {
    uint16_t rows[8] = {0};
    stamp(rows, a, (8 - art_width(a)) / 2);
    store(out, rows, 0);
}

int fe_tiles_text(const uint8_t *tiles, int n, char *out, size_t len) {
    static const struct { uint8_t tile; const char *text; } pairs[] = {
        {0xdb, "'s"}, {0xdd, "'v"}, {0xde, "'m"}, {0xdf, "'d"}, {0xe0, "'r"}, {0xe1, "'l"}, {0xe2, "ll"},
        {0xe3, "'t"}, {0xef, "it"}, {0xf8, "il"}, {0xf9, "gh"}, {0xfa, "t"}, {0xff, " "}};
    size_t k = 0;
    if (!len) return 0;
    build();
    int siege = built_siege;
    for (int i = 0; i < n; i++) {
        uint8_t t = tiles[i];
        char one[2] = {t >= 0xa0 ? single[t - 0xa0] : 0, 0};
        const char *add = one[0] ? one : "?";
        for (size_t p = 0; p < sizeof(pairs) / sizeof(pairs[0]); p++) if (pairs[p].tile == t) add = pairs[p].text;
        if (siege && t == 0xd9) add = "ch";
        if (siege && t == 0xf7) add = "i";
        for (; *add && k + 1 < len; add++) out[k++] = *add;
    }
    out[k] = 0;
    return (int)k;
}

static void build_style(int s) {
    const Art *full = s == 1 ? clear_art : thin_art, *narrow = s == 1 ? clear_narrow : thin_narrow;
#define F(c) find(full, c)
#define N(c) (find(narrow, c) ? find(narrow, c) : find(full, c))
    for (int t = 0; t < 96; t++)
        if (single[t]) { centered(glyph[s][t], F(single[t])); replaced[t] = 1; }
    /* An apostrophe and a letter: 's 'v 'm 'd 'r 'l 't. */
    static const struct { int tile; char ch; } apos[] = {
        {0xdb, 's'}, {0xdd, 'v'}, {0xde, 'm'}, {0xdf, 'd'}, {0xe0, 'r'}, {0xe1, 'l'}, {0xe3, 't'}};
    const Art *ap = F('\'');
    int aw = art_width(ap);
    for (size_t k = 0; k < sizeof(apos) / sizeof(apos[0]); k++) {
        const Art *g = N(apos[k].ch);
        int x = 8 - art_width(g) < aw + 1 ? 8 - art_width(g) : aw + 1;
        uint16_t rows[8] = {0};
        stamp(rows, ap, 0);
        stamp(rows, g, x);
        store(glyph[s][apos[k].tile - 0xa0], rows, 0);
        replaced[apos[k].tile - 0xa0] = 1;
    }
    /* ll, it, il, and "ght" over two tiles. */
    const Art *i = N('i'), *l = N('l');
    int iw = art_width(i), ix = s == 1 ? 0 : 1;
    uint16_t ll[8] = {0}, it[8] = {0}, il[8] = {0}, ght[8] = {0};
    stamp(ll, l, s == 1 ? 1 : 2); stamp(ll, l, 5);
    stamp(it, i, ix); stamp(it, N('t'), ix + iw + 1);
    stamp(il, i, 1); stamp(il, l, 1 + iw + 2);
    const Art *g = N('g'), *h = N('h'), *t = N('T');
    stamp(ght, g, 0); stamp(ght, h, art_width(g) + 1); stamp(ght, t, 16 - art_width(t));
    static const int pairs[] = {0xe2, 0xef, 0xf8, 0xf9, 0xfa};
    store(glyph[s][0xe2 - 0xa0], ll, 0);
    store(glyph[s][0xef - 0xa0], it, 0);
    store(glyph[s][0xf8 - 0xa0], il, 0);
    store(glyph[s][0xf9 - 0xa0], ght, 0);
    store(glyph[s][0xfa - 0xa0], ght, 1);
    for (size_t k = 0; k < sizeof(pairs) / sizeof(pairs[0]); k++) replaced[pairs[k] - 0xa0] = 1;
    if (built_siege) {   /* JMN and TheSiege's "chi" over two tiles, as "ght" */
        const Art *c = N('c'), *hh = N('h');
        uint16_t chi[8] = {0};
        int total = art_width(c) + 1 + art_width(hh) + 1 + iw, x = (16 - total) / 2;
        if (x < 0) x = 0;
        stamp(chi, c, x); x += art_width(c) + 1;
        stamp(chi, hh, x); x += art_width(hh) + 1;
        stamp(chi, i, x);
        store(glyph[s][0xd9 - 0xa0], chi, 0);
        store(glyph[s][0xf7 - 0xa0], chi, 1);
        replaced[0xd9 - 0xa0] = replaced[0xf7 - 0xa0] = 1;
    }
    /* The front end's own punctuation (draw.c), in the same style. */
    static const struct { int glyph; char ch; } own[] = {
        {G_APOSTROPHE, '\''}, {G_DASH, '-'}, {G_LPAREN, '('}, {G_RPAREN, ')'}, {G_PLUS, '+'}};
    for (size_t k = 0; k < sizeof(own) / sizeof(own[0]); k++) {
        centered(ui[s][own[k].glyph], F(own[k].ch));
        has_ui[own[k].glyph] = 1;
    }
#undef F
#undef N
}

static void build(void) {
    int siege = fe_siege();
    if (built && built_siege == siege) return;
    built_siege = siege;
    single[0xd9 - 0xa0] = siege ? 0 : '.';
    single[0xf7 - 0xa0] = siege ? 0 : '+';
    memset(replaced, 0, sizeof(replaced));
    build_style(1);
    build_style(2);
    built = 1;
}

const uint8_t *fe_font_glyph(int style, int tile) {
    if (style < 1 || style > 2 || tile < 0xa0 || tile > 0xff) return NULL;
    build();
    return replaced[tile - 0xa0] ? glyph[style][tile - 0xa0] : NULL;
}

const uint8_t *fe_font_ui_glyph(int style, int g) {
    if (style < 1 || style > 2 || g < 0 || g >= G_COUNT) return NULL;
    build();
    return has_ui[g] ? ui[style][g] : NULL;
}

/* ---- The game's text in the picture ---- */

typedef struct { int16_t y, x; uint8_t tile, fy; uint16_t cell; } Segment;
typedef struct { uint32_t color[2][4]; uint16_t votes[2][4]; uint32_t on, off; uint8_t touched, bad; } Cell;
static Segment segment[240 * 32];
static Cell cell[2048];
static uint16_t touched[2048];

static void vote(Cell *c, int bit, uint32_t color) {
    for (int k = 0; k < 4; k++) {
        if (c->votes[bit][k] && c->color[bit][k] == color) { c->votes[bit][k]++; return; }
        if (!c->votes[bit][k]) { c->color[bit][k] = color; c->votes[bit][k] = 1; return; }
    }
}

static uint32_t winner(const Cell *c, int bit, int *found) {
    int best = -1;
    for (int k = 0; k < 4; k++)
        if (c->votes[bit][k] && (best < 0 || c->votes[bit][k] > c->votes[bit][best])) best = k;
    *found = best >= 0;
    return best >= 0 ? c->color[bit][best] : 0;
}

int fe_font_picture(uint32_t *picture, int style) {
    if (style < 1 || style > 2) return 0;
    build();
    /* Which font tiles CHR RAM holds now: the patch's bytes in the low plane
     * at $1A00-$1FFF with the high plane zero. Other screens (the title, the
     * ending) load other art there. */
    uint8_t live[96];
    int any = 0;
    for (int t = 0; t < 96; t++) {
        const uint8_t *orig = fe_font_original(0xa0 + t);
        live[t] = 0;
        if (!replaced[t] || !orig) continue;
        int same = 1;
        for (int r = 0; r < 8 && same; r++) {
            unsigned a = 0x1000u + (0xa0u + (unsigned)t) * 16u + (unsigned)r;
            same = sh_machine_chr(a) == orig[r] && !sh_machine_chr(a + 8);
        }
        live[t] = (uint8_t)same;
        any |= same;
    }
    if (!any) return 0;
    const ShLine *lines = sh_machine_lines();
    const uint8_t *tiles = sh_machine_ciram();
    int mirror = sh_machine_mirroring(), n = 0, cells = 0;
    for (int y = 0; y < 240; y++) {
        const ShLine *line = &lines[y];
        if (!(line->mask & 8) || !(line->ctrl & 0x10)) continue;   /* background on, from $1000 */
        int v = line->v, fine = line->fine_x;
        int scroll = ((v >> 5) & 32) + (v & 31) - 2 + (fine ? 1 : 0);
        int base = ((v >> 5) & 31) * 32, origin = (8 - fine) & 7, fy = (v >> 12) & 7;
        for (int col = 0; col < 32; col++) {
            int x0 = origin + 8 * col;
            if (x0 + 8 > 256 || (x0 < 8 && !(line->mask & 2))) continue;
            int x = (scroll + col) & 63;
            int page = mirror == 0 ? (v >> 11) & 1 : mirror == 1 ? x >> 5 : mirror - 2;
            int at = page * 1024 + base + (x & 31), tile = tiles[at];
            if (tile < 0xa0 || !live[tile - 0xa0]) continue;
            Cell *c = &cell[at];
            if (!c->touched) { memset(c, 0, sizeof(*c)); c->touched = 1; touched[cells++] = (uint16_t)at; }
            const uint8_t *orig = fe_font_original(tile);
            for (int b = 0; b < 8; b++) vote(c, (orig[fy] >> (7 - b)) & 1, picture[y * 256 + x0 + b]);
            segment[n++] = (Segment){(int16_t)y, (int16_t)x0, (uint8_t)tile, (uint8_t)fy, (uint16_t)at};
        }
    }
    /* A cell is redrawn only when the picture shows the patch's glyph in two
     * colours; a third colour is a sprite over it and stays. A cell whose
     * tile changed after the PPU drew it shows ink where the glyph has none,
     * or the reverse, and is left alone. */
    for (int k = 0; k < cells; k++) {
        Cell *c = &cell[touched[k]];
        int has_on, has_off;
        c->on = winner(c, 1, &has_on);
        c->off = winner(c, 0, &has_off);
        c->bad = !has_on || !has_off || c->on == c->off;
    }
    for (int k = 0; k < n; k++) {
        const Segment *s = &segment[k];
        Cell *c = &cell[s->cell];
        const uint8_t *orig = fe_font_original(s->tile);
        for (int b = 0; b < 8 && !c->bad; b++) {
            uint32_t p = picture[s->y * 256 + s->x + b];
            if (p == ((orig[s->fy] >> (7 - b)) & 1 ? c->off : c->on)) c->bad = 1;
        }
    }
    int drawn = 0;
    for (int k = 0; k < n; k++) {
        const Segment *s = &segment[k];
        const Cell *c = &cell[s->cell];
        if (c->bad) continue;
        uint8_t row = glyph[style][s->tile - 0xa0][s->fy];
        uint32_t *p = &picture[s->y * 256 + s->x];
        for (int b = 0; b < 8; b++)
            if (p[b] == c->on || p[b] == c->off) p[b] = (row >> (7 - b)) & 1 ? c->on : c->off;
        drawn++;
    }
    for (int k = 0; k < cells; k++) cell[touched[k]].touched = 0;
    return drawn;
}
