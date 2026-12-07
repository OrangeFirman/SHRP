/* Drawing for the menu, prompts and notices.
 *
 * Letters, digits, punctuation, the window border and the cursor are the
 * game's own font tiles, read at runtime from the player's patched PRG
 * (symbols/README.md, "Font"). Nothing here contains game bytes. The few
 * shapes the game's font lacks (arrows, a dash, slider segments, PlayStation
 * button symbols) are our own 8x8 drawings below. With the Font setting on
 * Clear or Thin, letters and punctuation come from our fonts instead (font.c). */
#include <string.h>
#include "fe_internal.h"

/* The English patch's 1-bit font: tiles $A0-$FF, 8 bytes each, at this PRG
 * offset. The game copies it into the background pattern table at $1A00. */
#define FONT_PRG_OFFSET 0x2F900
#define FONT_FIRST 0xA0
static uint8_t font[96][8];
static int font_ready;

extern uint32_t hw_palette_argb[512];
uint32_t fe_color(int nes_index) { return 0xff000000u | hw_palette_argb[nes_index & 63]; }

void fe_font_load(const uint8_t *image, size_t len) {
    if (len < 16 + FONT_PRG_OFFSET + sizeof(font)) return;
    memcpy(font, image + 16 + FONT_PRG_OFFSET, sizeof(font));
    font_ready = 1;
}

const uint8_t *fe_font_original(int tile) {
    return font_ready && tile >= FONT_FIRST && tile <= 0xff ? font[tile - FONT_FIRST] : NULL;
}

static const uint8_t own[G_COUNT][8] = {
    [G_LEFT] = {0x02, 0x06, 0x0e, 0x1e, 0x0e, 0x06, 0x02, 0},
    [G_RIGHT] = {0x40, 0x60, 0x70, 0x78, 0x70, 0x60, 0x40, 0},
    [G_UP] = {0, 0x10, 0x38, 0x7c, 0xfe, 0, 0, 0},
    [G_DOWN] = {0, 0, 0xfe, 0x7c, 0x38, 0x10, 0, 0},
    [G_APOSTROPHE] = {0x30, 0x30, 0x10, 0x20, 0, 0, 0, 0},
    [G_DASH] = {0, 0, 0, 0x7c, 0x7c, 0, 0, 0},
    [G_LPAREN] = {0x0c, 0x18, 0x30, 0x30, 0x30, 0x18, 0x0c, 0},
    [G_RPAREN] = {0x30, 0x18, 0x0c, 0x0c, 0x0c, 0x18, 0x30, 0},
    [G_PLUS] = {0, 0x18, 0x18, 0x7e, 0x18, 0x18, 0, 0},   /* JMN and TheSiege's translation has no '+' tile */
    [G_SEGMENT] = {0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0},
    [G_SEGMENT_EMPTY] = {0xfc, 0x84, 0x84, 0x84, 0x84, 0x84, 0xfc, 0},
    [G_CROSS] = {0, 0x44, 0x28, 0x10, 0x28, 0x44, 0, 0},
    [G_CIRCLE] = {0, 0x38, 0x44, 0x44, 0x44, 0x38, 0, 0},
    [G_SQUARE] = {0, 0x7c, 0x44, 0x44, 0x44, 0x7c, 0, 0},
    [G_TRIANGLE] = {0, 0x10, 0x28, 0x28, 0x44, 0x7c, 0, 0},
};

static void put(FeCanvas *c, int x, int y, uint32_t argb) {
    if ((unsigned)x < (unsigned)c->w && (unsigned)y < (unsigned)c->h) c->px[y * c->w + x] = argb;
}

static void bits(FeCanvas *c, int x, int y, const uint8_t rows[8], uint32_t color) {
    for (int r = 0; r < 8; r++)
        for (int b = 0; b < 8; b++)
            if (rows[r] & (0x80 >> b)) put(c, x + b, y + r, color);
}

void fe_fill(FeCanvas *c, int x, int y, int w, int h, uint32_t argb) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < c->h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < c->w; i++) c->px[j * c->w + i] = argb;
}

void fe_blend(FeCanvas *c, int x, int y, int w, int h, uint32_t argb) {
    unsigned a = argb >> 24, r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
    for (int j = y < 0 ? 0 : y; j < y + h && j < c->h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < c->w; i++) {
            uint32_t d = c->px[j * c->w + i];
            unsigned da = d >> 24, dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
            unsigned oa = a + da * (255 - a) / 255;
            if (!oa) { c->px[j * c->w + i] = 0; continue; }
            unsigned or_ = (r * a + dr * da * (255 - a) / 255) / oa;
            unsigned og = (g * a + dg * da * (255 - a) / 255) / oa;
            unsigned ob = (b * a + db * da * (255 - a) / 255) / oa;
            c->px[j * c->w + i] = (oa << 24) | (or_ << 16) | (og << 8) | ob;
        }
}

void fe_frame_box(FeCanvas *c, int x, int y, int w, int h, uint32_t color) {
    fe_fill(c, x + 1, y, w - 2, 1, color);
    fe_fill(c, x + 1, y + h - 1, w - 2, 1, color);
    fe_fill(c, x, y + 1, 1, h - 2, color);
    fe_fill(c, x + w - 1, y + 1, 1, h - 2, color);
}

void fe_tile(FeCanvas *c, int x, int y, int tile, uint32_t color) {
    if (!font_ready || tile < FONT_FIRST || tile > 0xff) return;
    const uint8_t *own_font = fe_font_glyph(fe.s.font, tile);
    bits(c, x, y, own_font ? own_font : font[tile - FONT_FIRST], color);
}

void fe_glyph(FeCanvas *c, int x, int y, int glyph, uint32_t color) {
    if (glyph < 0 || glyph >= G_COUNT) return;
    const uint8_t *styled = fe_font_ui_glyph(fe.s.font, glyph);
    bits(c, x, y, styled ? styled : own[glyph], color);
}

/* ASCII to the patched font's tile numbers. Negative values are our glyphs.
 * JMN and TheSiege's translation has "cl" and "ri" at $D9 and $F7: its
 * period is $A4, and '+' is our own glyph. */
static int tile_for(unsigned char ch) {
    if (fe_siege() && ch == '.') return 0xa4;
    if (fe_siege() && ch == '+') return -1 - G_PLUS;
    if (ch == 'E') return 0xb9;
    if (ch == 'Z') return 0xf0;
    if (ch >= 'A' && ch <= 'Y') return 0xa0 + (ch - 'A');
    if (ch >= 'a' && ch <= 'r') return 0xba + (ch - 'a');
    if (ch >= 's' && ch <= 'z') return 0xd0 + (ch - 's');
    if (ch >= '0' && ch <= '9') return 0xe4 + (ch - '0');
    switch (ch) {
    case '.': return 0xd9;
    case ',': return 0xda;
    case ':': return 0xdc;
    case '?': return 0xce;
    case '!': return 0xcf;
    case '+': return 0xf7;
    case '/': return 0xf4;
    case ' ': return 0xff;
    case 1: return -1 - G_LEFT;
    case 2: return -1 - G_RIGHT;
    case 3: return -1 - G_UP;
    case 4: return -1 - G_DOWN;
    case 5: case '-': return -1 - G_DASH;
    case '\'': return -1 - G_APOSTROPHE;
    case '(': return -1 - G_LPAREN;
    case ')': return -1 - G_RPAREN;
    default: return 0xff;
    }
}

int fe_text_width(const char *text) { return 8 * (int)strlen(text); }

int fe_text(FeCanvas *c, int x, int y, const char *text, uint32_t color) {
    int start = x;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++, x += 8) {
        int t = tile_for(*p);
        if (t < 0) fe_glyph(c, x, y, -1 - t, color);
        else fe_tile(c, x, y, t, color);
    }
    return x - start;
}

void fe_window(FeCanvas *c, int x, int y, int w, int h) {
    uint32_t ink = fe_color(C_WHITE);
    fe_fill(c, x, y, w, h, fe_color(C_BLACK));
    for (int i = x + 8; i < x + w - 8; i += 8) { fe_tile(c, i, y, 0xfc, ink); fe_tile(c, i, y + h - 8, 0xfc, ink); }
    for (int j = y + 8; j < y + h - 8; j += 8) { fe_tile(c, x, j, 0xfd, ink); fe_tile(c, x + w - 8, j, 0xfd, ink); }
    fe_tile(c, x, y, 0xfb, ink);
    fe_tile(c, x + w - 8, y, 0xfb, ink);
    fe_tile(c, x, y + h - 8, 0xfb, ink);
    fe_tile(c, x + w - 8, y + h - 8, 0xfb, ink);
}

static int face_button(int is_pad, int code) {
    return is_pad && code >= FE_PAD_A && code <= FE_PAD_Y;
}

int fe_input_glyph_width(int is_pad, int code, int family) {
    if (face_button(is_pad, code)) return 12;
    const char *name = is_pad ? fe_pad_name(code, family) : fe_key_name(code);
    if (!name[0]) name = "?";
    return fe_text_width(name) + 5;
}

/* Glyphs are 12 px tall: a disc for face buttons, a filled pill for other
 * gamepad inputs, an outlined key cap for keys. */
int fe_input_glyph(FeCanvas *c, int x, int y, int is_pad, int code, int family) {
    uint32_t white = fe_color(C_WHITE), black = fe_color(C_BLACK);
    if (face_button(is_pad, code)) {
        static const uint16_t disc[12] = {0x0f0, 0x3fc, 0x7fe, 0x7fe, 0xfff, 0xfff, 0xfff, 0xfff, 0x7fe, 0x7fe, 0x3fc, 0x0f0};
        for (int r = 0; r < 12; r++)
            for (int b = 0; b < 12; b++)
                if (disc[r] & (0x800 >> b)) put(c, x + b, y + r, white);
        if (family == FE_FAMILY_PLAYSTATION) {
            static const int shapes[4] = {G_CROSS, G_CIRCLE, G_SQUARE, G_TRIANGLE};
            fe_glyph(c, x + 2, y + 2, shapes[code], black);
        } else fe_text(c, x + 2, y + 2, fe_pad_name(code, family), black);
        return 12;
    }
    const char *name = is_pad ? fe_pad_name(code, family) : fe_key_name(code);
    if (!name[0]) name = "?";
    int w = fe_text_width(name) + 5;
    if (is_pad) {
        fe_fill(c, x + 1, y, w - 2, 12, white);
        fe_fill(c, x, y + 1, w, 10, white);
        fe_text(c, x + 3, y + 2, name, black);
    } else {
        fe_fill(c, x, y, w, 12, black);
        fe_frame_box(c, x, y, w, 12, white);
        fe_text(c, x + 3, y + 2, name, white);
    }
    return w;
}

void fe_canvas_from(FeCanvas *c, uint32_t *px, int w, int h) { c->px = px; c->w = w; c->h = h; }
