/* Wide display and UI layout tests (Phase 6).
 *
 *   sweet-home-layout-test.exe --rom <file.nes> --ips <SH100.IPS> --data-dir <empty scratch folder>
 *       [--captures <folder>] [--fixture <file> [--update-fixture]]
 *
 * Builds one state per scene and checks, for each window shape (4:3, 16:9,
 * 21:9, 32:9) and UI scale:
 *   - classification against the scene table (frontend/layout/scenes.c)
 *   - Original 4:3 is the raw picture, pixel for pixel, on black
 *   - Wide keeps the picture unmodified in the centre (no stretch or crop)
 *     with black sides; in a battle the corridor widens across the frame
 *     (its walls move out, the pillars' faces continue toward the edges and
 *     fade) while the enemy's middle stays as drawn, and the redesigned
 *     battle replaces the game's windows with one centre window
 *   - classified scenes show both panels at their anchors inside the safe
 *     area and clear of the playfield; unclassified scenes show none, with
 *     the same playfield size
 *   - changing layout settings mid-game changes no game state or timing
 * Captures are hashed into the fixture (no pixels are committed). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cartridge.h"
#include "machine.h"
#include "persist.h"
#include "utf8_path.h"
#include "recomp_mod/sha256.h"
#include "../../frontend/fe.h"
#include "../../frontend/fe_internal.h"
#include "../../frontend/layout/layout.h"

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* JMN and TheSiege's translation reaches the idle field at frame 5720 on this
 * route; from there its Confirm presses would open and close the field's
 * menus in another rhythm, so they stop, and so does the Back that closes
 * them (the other versions are unchanged). */
static int route_siege(void) {
    const ShVersion *v = sh_machine_version();
    return v && strstr(v->id, "-siege") != NULL;
}
static unsigned opening(unsigned f) {   /* the scripted opening route (originally tests/fixtures/opening.mjs) */
    if (f >= 360 && f < 373) return 16;
    if (f >= 540 && f < 550) return 1;
    if (f >= 575 && f <= 6500 && f % 36 < 7 && !(f >= 5720 && route_siege())) return 128;
    if (f > 6500 && f < 6507 && !route_siege()) return 64;
    if (f >= 6600 && f < 6640) return 8;
    if (f >= 6680 && f < 6710) return 2;
    if (f >= 6740 && f < 6746) return 128;
    if (f >= 6800 && f < 6806) return 4;
    return 0;
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = sh_fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = malloc(size > 0 ? (size_t)size : 1);
    if (data && fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); data = NULL; }
    fclose(f);
    *len = data ? (size_t)size : 0;
    return data;
}

/* ---- Machine helpers ---- */
static const uint8_t *ram(void) { return sh_machine_ram(); }
static int saw_room_change;
static void frame(unsigned b) { const int16_t *p; sh_machine_frame(b); sh_machine_audio(&p); fe_battle_after_frame(); if (sh_machine_ram()[0x51] == 5) saw_room_change = 1; }
static void step(int n, unsigned b) { for (int i = 0; i < n; i++) frame(b); }
static void tap(unsigned b) { step(3, b); step(32, 0); }
static void settle(void) {
    int idle = 0;
    for (int f = 0; f < 3000 && idle < 40; f++) {
        const uint8_t *r = ram();
        if (r[0xc8] && r[0xc9] == 4 && !r[0xe7]) { tap(128); idle = 0; continue; }
        frame(0);
        idle = r[0x51] == 2 && !r[0x88] && !r[0xc8] ? idle + 1 : 0;
    }
}
typedef struct { uint8_t *bytes; size_t len; } State;
static State save(void) { State s; char e[256]; sh_machine_save(&s.bytes, &s.len, e, sizeof(e)); return s; }
static void load(const State *s) { char e[256]; if (!sh_machine_restore(s->bytes, s->len, e, sizeof(e))) { printf("restore: %s\n", e); exit(1); } }
/* Test fixtures only, as the browser-era core test did: edit cartridge RAM inside a
 * state, and place characters in CPU RAM at a frame boundary. */
static void seed_cart(unsigned addr, uint8_t value, int count) {
    uint8_t cart[8192];
    sh_machine_battery(cart);
    State s = save();
    uint8_t *at = NULL;
    for (size_t i = 0; i + 8192 <= s.len; i++)
        if (!memcmp(s.bytes + i, cart, 8192)) { if (at) { printf("cartridge RAM not unique in the state\n"); exit(1); } at = s.bytes + i; }
    if (!at) { printf("cartridge RAM not found in the state\n"); exit(1); }
    memset(at + (addr - 0x6000), value, (size_t)count);
    load(&s);
    free(s.bytes);
}
static void set_position(int id, int x, int y) {
    uint8_t *r = (uint8_t *)sh_machine_ram();
    r[0x451 + id] = (uint8_t)(x >> 8); r[0x46c + id] = (uint8_t)x;
    r[0x4a2 + id] = (uint8_t)(y >> 8); r[0x4bd + id] = (uint8_t)y;
}

/* ---- Captures ---- */
static const char *capture_dir, *fixture_path;
static int update_fixture, captures, mismatches;
static char fixture_out[65536], *fixture_in;
static size_t fixture_len;

static void png_write(const char *path, const uint32_t *argb, int w, int h) {
    size_t raw_len = (size_t)(w * 3 + 1) * h, blocks = (raw_len + 65534) / 65535;
    uint8_t *raw = malloc(raw_len), *z = malloc(2 + raw_len + blocks * 5 + 4);
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * (w * 3 + 1);
        row[0] = 0;
        for (int x = 0; x < w; x++) { uint32_t p = argb[y * w + x]; row[1 + x * 3] = (uint8_t)(p >> 16); row[2 + x * 3] = (uint8_t)(p >> 8); row[3 + x * 3] = (uint8_t)p; }
    }
    size_t o = 0, done = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    while (done < raw_len) {
        size_t n = raw_len - done > 65535 ? 65535 : raw_len - done;
        z[o++] = done + n == raw_len; z[o++] = (uint8_t)n; z[o++] = (uint8_t)(n >> 8); z[o++] = (uint8_t)~n; z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, raw + done, n); o += n; done += n;
    }
    uint32_t adler = (b << 16) | a;
    z[o++] = (uint8_t)(adler >> 24); z[o++] = (uint8_t)(adler >> 16); z[o++] = (uint8_t)(adler >> 8); z[o++] = (uint8_t)adler;
    static uint32_t table[256];
    if (!table[1]) for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; table[n] = c; }
    FILE *f = sh_fopen(path, "wb");
    if (f) {
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 2, 0, 0, 0};
        const struct { const char *type; const uint8_t *data; size_t len; } ch[3] = {{"IHDR", ihdr, 13}, {"IDAT", z, o}, {"IEND", NULL, 0}};
        for (int i = 0; i < 3; i++) {
            uint8_t len[4] = {(uint8_t)(ch[i].len >> 24), (uint8_t)(ch[i].len >> 16), (uint8_t)(ch[i].len >> 8), (uint8_t)ch[i].len};
            uint32_t crc = ~0u;
            for (int k = 0; k < 4; k++) crc = table[(crc ^ (uint8_t)ch[i].type[k]) & 255] ^ (crc >> 8);
            for (size_t k = 0; k < ch[i].len; k++) crc = table[(crc ^ ch[i].data[k]) & 255] ^ (crc >> 8);
            crc = ~crc;
            uint8_t c4[4] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc};
            fwrite(len, 1, 4, f); fwrite(ch[i].type, 1, 4, f);
            if (ch[i].len) fwrite(ch[i].data, 1, ch[i].len, f);
            fwrite(c4, 1, 4, f);
        }
        fclose(f);
    }
    free(raw); free(z);
}

static uint32_t *composed;
static void compose(int w, int h) { fe_compose(w, h, composed); }

/* How much of the plain picture's light the lit picture (composed) keeps. */
static double kept_light(const uint32_t *plain, int w, int h) {
    double a = 0, b = 0;
    for (long i = 0; i < (long)w * h; i++) {
        uint32_t p = plain[i], q = composed[i];
        a += (p >> 16 & 255) + (p >> 8 & 255) + (p & 255);
        b += (q >> 16 & 255) + (q >> 8 & 255) + (q & 255);
    }
    return a > 0 ? b / a : 1;
}
static void capture(const char *name, int w, int h) {
    compose(w, h);
    uint8_t digest[32];
    char hex[65];
    rmod_sha256_compute((const uint8_t *)composed, (size_t)w * h * 4, digest);
    sh_hex(digest, 32, hex);
    captures++;
    fixture_len += (size_t)snprintf(fixture_out + fixture_len, sizeof(fixture_out) - fixture_len, "%s %s\n", name, hex);
    if (fixture_in && !update_fixture) {
        char needle[200];
        snprintf(needle, sizeof(needle), "%s %s\n", name, hex);
        if (!strstr(fixture_in, needle)) { mismatches++; printf("Capture differs: %s\n", name); }
    }
    if (capture_dir) { char path[1200]; snprintf(path, sizeof(path), "%s/%s.png", capture_dir, name); png_write(path, composed, w, h); }
}

/* The picture's rectangle holds the raw frame in rows y0..y1 and columns
 * x0..x1 (picture pixels). */
static int region_is_raw(const FeLayout *l, int ww, int x0, int x1, int y0, int y1) {
    const uint32_t *raw = sh_machine_argb();
    for (int y = 0; y < l->game_h; y += 3) {
        int py = y * 240 / l->game_h;
        if (py < y0 || py >= y1) continue;
        for (int x = 0; x < l->game_w; x += 3) {
            int px = x * 256 / l->game_w;
            if (px >= x0 && px < x1 && composed[(l->game_y + y) * ww + l->game_x + x] != raw[py * 256 + px]) return 0;
        }
    }
    return 1;
}

/* ---- Layout checks for one scene ---- */
static const struct { const char *name; int w, h; } shapes[] = {
    {"4x3", 960, 720}, {"16x9", 1280, 720}, {"21x9", 1680, 720}, {"32x9", 2560, 720}};

static void settings_for(int mode, int ui, int full) {
    fe.s.display_mode = mode; fe.s.ui_large = ui; fe.s.safe_full = full;
    fe.s.integer_scale = 1; fe.s.tv_aspect = 0; fe.s.party_panels = 1;
}

/* The picture's rectangle holds the raw frame, nearest-scaled, unmodified. */
static int centre_is_raw(const FeLayout *l, int ww) {
    const uint32_t *raw = sh_machine_argb();
    for (int y = 0; y < l->game_h; y += 3)
        for (int x = 0; x < l->game_w; x += 3)
            if (composed[(l->game_y + y) * ww + l->game_x + x] != raw[(y * 240 / l->game_h) * 256 + x * 256 / l->game_w]) return 0;
    return 1;
}

static void check_scene(const char *scene_name, int expect_scene) {
    char name[160];
    int scene = fe_current_scene();
    CHECK(scene == expect_scene, "%s classifies as %s (got %s)", scene_name, fe_scene_layout(expect_scene)->id, fe_scene_layout(scene)->id);
    int classified = fe_scene_layout(scene)->rule_count > 0;
    fe.s.wide_rooms = 0;   /* the composition without Wide rooms; they are checked in the hall */
    /* Original 4:3 at 4:3 and 16:9: the raw picture on black, with prompts, icons
     * and our font off (the reference presentation). */
    fe.s.prompts = 0; fe.s.tool_icons = 0; fe.s.font = 0;
    for (int s = 0; s < 2; s++) {
        settings_for(0, 0, 0);
        fe.s.party_panels = 0;   /* Classic: no panels beside the 4:3 picture */
        FeLayout l;
        fe_layout(shapes[s].w, shapes[s].h, &l);
        compose(shapes[s].w, shapes[s].h);
        int black = 1;
        for (int x = 0; x < l.game_x; x++) for (int y = 0; y < shapes[s].h; y += 7) if (composed[y * shapes[s].w + x] != 0xff000000u) black = 0;
        CHECK(centre_is_raw(&l, shapes[s].w) && black && !fe_hud(&l), "%s: Original at %s is the raw picture on black", scene_name, shapes[s].name);
        snprintf(name, sizeof(name), "layout-%s-%s-original", scene_name, shapes[s].name);
        capture(name, shapes[s].w, shapes[s].h);
    }
    /* Wide at every shape and UI scale. */
    for (int s = 0; s < 4; s++)
        for (int ui = 0; ui < 2; ui++)
            for (int full = 0; full < (s == 3 ? 2 : 1); full++) {
                int ww = shapes[s].w, wh = shapes[s].h;
                settings_for(1, ui, full);
                FeLayout l;
                fe_layout(ww, wh, &l);
                compose(ww, wh);
                const char *where = shapes[s].name;
                CHECK(l.game_w * 240 == l.game_h * 256, "%s %s: no stretch", scene_name, where);
                CHECK(l.game_x >= 0 && l.game_x + l.game_w <= ww && l.game_y >= 0 && l.game_y + l.game_h <= wh, "%s %s: no crop", scene_name, where);
                int battle = scene == SCENE_BATTLE;
                if (battle && l.battle) {
                    /* The redesigned battle: above the corridor and its middle
                     * are the game's pixels; the walls moved out and fade to
                     * black at the window's edges; the game's windows are gone
                     * (the centre window shows them); the corridor and the
                     * centre window are centred together. */
                    const uint32_t *raw = sh_machine_argb();
                    CHECK(region_is_raw(&l, ww, 0, 256, 0, BATTLE_VIEW_TOP) && region_is_raw(&l, ww, 96, 160, BATTLE_VIEW_TOP, BATTLE_VIEW_BOTTOM),
                          "%s %s: above and the middle of the corridor are the unmodified picture", scene_name, where);
                    int row = l.game_y + 90 * l.game_h / 240, sx = l.game_w / 256, u = l.hud_scale;
                    uint32_t face = raw[90 * 256 + 36];
                    CHECK(composed[row * ww + l.game_x + 40 * sx] != face && composed[row * ww + l.game_x + 70 * sx] == 0xff000000u,
                          "%s %s: the walls moved outward and the dark gap widened", scene_name, where);
                    int lit = 0;
                    for (int x = 0; x < l.game_x - 100 * sx; x++) lit += composed[row * ww + x] != 0xff000000u;
                    CHECK(composed[row * ww + 1] == 0xff000000u && composed[row * ww + ww - 2] == 0xff000000u && lit > 0,
                          "%s %s: the wall fades to black at the window's edges", scene_name, where);
                    int cx, cy, cw, ch;
                    int centre = fe_panel_rect(EL_BATTLE, &cx, &cy, &cw, &ch);
                    int view_top = l.game_y + BATTLE_VIEW_TOP * l.game_h / 240, view_bottom = l.game_y + BATTLE_VIEW_BOTTOM * l.game_h / 240;
                    CHECK(centre && cw == FE_BATTLE_W * u && ch == FE_BATTLE_H * u && abs(cy - (view_bottom + 8 * u)) <= u &&
                          abs((cx + cw / 2) - ww / 2) <= u,
                          "%s %s: the centre window under the corridor (%d,%d %dx%d)", scene_name, where, cx, cy, cw, ch);
                    CHECK(abs(view_top - (wh - (cy + ch))) <= 2 * u, "%s %s: the corridor and the centre window are centred together (%d, %d)",
                          scene_name, where, view_top, wh - (cy + ch));
                    /* The gap above the centre window would show the game's
                     * window tops; it holds the backdrop. */
                    int hidden = cy > view_bottom;
                    int lx_, ly_, lw_, lh_, tx_, ty_, tw_, th_;
                    fe_panel_rect(EL_LIFE, &lx_, &ly_, &lw_, &lh_);
                    fe_panel_rect(EL_TOOL, &tx_, &ty_, &tw_, &th_);
                    for (int y = view_bottom; y < cy - u; y += 2)   /* the enemy tag overhangs the top by one UI pixel */
                        for (int x = l.game_x; x < l.game_x + l.game_w; x += 5)
                            if (x >= lx_ + lw_ && x < tx_) hidden &= composed[y * ww + x] == (raw[0] | 0xff000000u);
                    CHECK(hidden, "%s %s: the game's battle windows are hidden", scene_name, where);
                } else if (battle) {
                    /* The corridor widens: above it, the windows below it and
                     * the middle of the view (where the enemy stands) are the
                     * game's own pixels; the walls moved out; the pillars'
                     * faces reach both window edges; the sides elsewhere take
                     * the backdrop colour. */
                    const uint32_t *raw = sh_machine_argb();
                    CHECK(region_is_raw(&l, ww, 0, 256, 0, BATTLE_VIEW_TOP) && region_is_raw(&l, ww, 0, 256, BATTLE_WINDOWS_ROW, 240)
                          && region_is_raw(&l, ww, 96, 160, BATTLE_VIEW_TOP, BATTLE_VIEW_BOTTOM),
                          "%s %s: above, below and the middle of the corridor are the unmodified picture", scene_name, where);
                    int row = l.game_y + 90 * l.game_h / 240, sx = l.game_w / 256;
                    uint32_t face = raw[90 * 256 + 36];
                    CHECK(composed[row * ww + 1] != 0xff000000u && composed[row * ww + ww - 2] != 0xff000000u,
                          "%s %s: the corridor's walls reach both window edges", scene_name, where);
                    CHECK(composed[row * ww + l.game_x + 40 * sx] != face && composed[row * ww + l.game_x + 70 * sx] == 0xff000000u,
                          "%s %s: the walls moved outward and the dark gap widened", scene_name, where);
                    CHECK(composed[(l.game_y + 8 * l.game_h / 240) * ww + 1] == (raw[0] | 0xff000000u),
                          "%s %s: the sides take the backdrop colour", scene_name, where);
                } else {
                CHECK(centre_is_raw(&l, ww), "%s %s: the centre is the unmodified picture", scene_name, where);
                }
                /* Black sides by default (the owner's choice); no stray pixels. */
                int stray = 0;
                for (int y = 0; y < wh && !battle; y += 5) for (int x = 0; x < l.game_x; x += 5) if (composed[y * ww + x] != 0xff000000u) {
                    int in_panel = 0, px_, py_, pw_, ph_;
                    for (int e = 0; e < EL_COUNT; e++)
                        if (fe_panel_rect(e, &px_, &py_, &pw_, &ph_) && x >= px_ && x < px_ + pw_ && y >= py_ && y < py_ + ph_) in_panel = 1;
                    if (!in_panel) stray++;
                }
                CHECK(!stray, "%s %s: black sides outside the panels (%d stray)", scene_name, where, stray);
                if (battle) {
                    /* It needs 640 UI pixels across the safe area and the
                     * corridor plus the centre window in the height; at the
                     * world UI scale that holds from 16:9 up. */
                    int u_ = l.hud_scale ? l.hud_scale : 1;
                    int fits = l.wide && l.panels && l.safe_w / u_ >= 2 * (FE_PANEL_MARGIN + FE_PANEL_W + 8) + FE_BATTLE_W &&
                               BATTLE_VIEW_ROWS * l.game_h / 240 + (8 + FE_BATTLE_H) * u_ <= wh - 2 * u_;
                    CHECK(l.battle == fits && (ui || full || s < 1 || l.battle), "%s %s: the redesigned battle where it fits (%d, UI %d)",
                          scene_name, where, l.battle, ui);
                }
                int life = 0, tool = 0, lx = 0, ly = 0, lw = 0, lh = 0, tx = 0, ty = 0, tw = 0, th = 0;
                if (l.panels && classified) {
                    life = fe_panel_rect(EL_LIFE, &lx, &ly, &lw, &lh);
                    tool = fe_panel_rect(EL_TOOL, &tx, &ty, &tw, &th);
                    int u = l.hud_scale;
                    CHECK(life && tool, "%s %s%s: both panels show", scene_name, where, full ? " full" : "");
                    CHECK(lx >= l.safe_x && tx + tw <= l.safe_x + l.safe_w, "%s %s: panels inside the safe area", scene_name, where);
                    if (!(battle && l.battle))
                    CHECK(lx + lw + FE_PANEL_GAP * u / 2 <= l.game_x && tx >= l.game_x + l.game_w, "%s %s: panels clear of the playfield", scene_name, where);
                    CHECK(abs(lx - (l.safe_x + FE_PANEL_MARGIN * u)) < u && abs(tx + tw - (l.safe_x + l.safe_w - FE_PANEL_MARGIN * u)) < u,
                          "%s %s: panels at their anchors (%d, %d)", scene_name, where, lx, tx + tw);
                    if (battle && l.battle) {
                        int view_bottom = l.game_y + BATTLE_VIEW_BOTTOM * l.game_h / 240, cx, cy, cw, ch;
                        fe_panel_rect(EL_BATTLE, &cx, &cy, &cw, &ch);
                        CHECK(abs(ly - (view_bottom - FE_BATTLE_RAISE * u)) <= u && ty == ly,
                              "%s %s: Life and Tool raised over the wall's bottom rows (%d, %d, %d)", scene_name, where, ly, ty, view_bottom);
                        CHECK(lx + lw + 8 * u <= cx && cx + cw + 8 * u <= tx && ty + th <= wh - 8 * u + u,
                              "%s %s: the centre window between the panels, Tool inside the frame", scene_name, where);
                        CHECK(!fe_panel_rect(EL_HINTS, &tx, &ty, &tw, &th), "%s %s: no field shortcut hints in a battle", scene_name, where);
                    } else if (battle) {
                        int windows = l.game_y + BATTLE_WINDOWS_ROW * l.game_h / 240;
                        CHECK((abs(ly - windows) <= u || ly + lh <= l.hud_y + l.hud_h * u - 8 * u) && ly >= windows - lh && abs(ty - windows) <= u,
                              "%s %s: Life and Tool beside the battle windows (%d, %d, %d)", scene_name, where, ly, ty, windows);
                        CHECK(!fe_panel_rect(EL_HINTS, &tx, &ty, &tw, &th), "%s %s: no field shortcut hints in a battle", scene_name, where);
                    } else
                    CHECK(abs(ly - l.game_y) <= u || ly == l.hud_y + 8 * u, "%s %s: Life level with the playfield's top (%d, %d)", scene_name, where, ly, l.game_y);
                    int hx, hy, hw, hh;
                    if (fe_panel_rect(EL_HINTS, &hx, &hy, &hw, &hh)) {
                        CHECK(abs(hy + hh - (l.game_y + l.game_h)) <= u && hy >= ly + lh, "%s %s: control hints under Life, level with the playfield's bottom", scene_name, where);
                        CHECK(hx == lx, "%s %s: hints in Life's column", scene_name, where);
                    }
                    CHECK(u == (int)(l.game_w / 256) + ui || (ui && u == (int)(l.game_w / 256)),
                          "%s %s: UI scale matches the world scale%s", scene_name, where, ui ? ", plus one where it fits" : "");
                    if (ui && s == 3 && full) CHECK(u == (int)(l.game_w / 256) + 1, "32:9 full width has room for Large");
                    if (s == 3 && !full) CHECK(l.safe_w == wh * 16 / 9, "32:9: the safe area is the centred 16:9 region");
                    if (s == 3 && full) CHECK(l.safe_w == ww, "32:9 full width: the safe area is the frame");
                } else {
                    CHECK(!fe_panel_rect(EL_LIFE, &lx, &ly, &lw, &lh), "%s %s: no panels here", scene_name, where);
                }
                if (s >= 1) CHECK(l.panels, "%s %s: the panels fit from 16:9 up", scene_name, where);
                snprintf(name, sizeof(name), "layout-%s-%s-%s%s", scene_name, where, ui ? "large" : "default", full ? "-full" : "");
                capture(name, ww, wh);
            }
    fe.s.prompts = 1; fe.s.tool_icons = 1; fe.s.font = 1;
    settings_for(1, 0, 0);
    snprintf(name, sizeof(name), "layout-%s-16x9-icons-prompts", scene_name);
    capture(name, 1280, 720);
}

int main(int argc, char **argv) {
    sh_utf8_argv(&argc, &argv);
    const char *miss_path = NULL;
    const char *rom_path = NULL, *ips_path = NULL, *data = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom_path = argv[++i];
        else if (!strcmp(argv[i], "--ips") && i + 1 < argc) ips_path = argv[++i];
        else if (!strcmp(argv[i], "--data-dir") && i + 1 < argc) data = argv[++i];
        else if (!strcmp(argv[i], "--captures") && i + 1 < argc) capture_dir = argv[++i];
        else if (!strcmp(argv[i], "--fixture") && i + 1 < argc) fixture_path = argv[++i];
        else if (!strcmp(argv[i], "--update-fixture")) update_fixture = 1;
        else if (!strcmp(argv[i], "--miss-log") && i + 1 < argc) miss_path = argv[++i];
    }
    if (!rom_path || !ips_path || !data) { fprintf(stderr, "usage: --rom --ips --data-dir [--captures dir] [--fixture file [--update-fixture]]\n"); return 2; }
    if (capture_dir) sh_mkdir(capture_dir);
    composed = malloc((size_t)2560 * 720 * 4);
    size_t rl, il;
    uint8_t *rom = read_file(rom_path, &rl), *ips = read_file(ips_path, &il);
    static ShCartridge cart;
    char error[512], data_dir[1024];
    if (!rom || !ips || !sh_prepare(rom, rl, ips, il, &cart)) { fprintf(stderr, "Cannot prepare the cartridge.\n"); return 1; }
    static char versioned[1024];
    if (fixture_path) { sh_version_file(cart.version, fixture_path, versioned, sizeof(versioned)); fixture_path = versioned; }
    if (fixture_path && !update_fixture) { size_t n; fixture_in = (char *)read_file(fixture_path, &n); if (fixture_in) { fixture_in = realloc(fixture_in, n + 1); fixture_in[n] = 0; } }
    CHECK(!fixture_path || update_fixture || fixture_in, "cannot read %s", fixture_path);
    if (!sh_data_dir(data, data_dir, sizeof(data_dir), error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    if (!sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    if (miss_path) sh_machine_miss_start();
    FeConfig config = {data_dir, NULL, cart.image, sizeof(cart.image), NULL, NULL};
    CHECK(fe_init(&config, error, sizeof(error)), "fe_init: %s", error);
    fe_update(1000);

    /* Scenes along the opening route. */
    for (unsigned f = 1; f <= 300; f++) frame(opening(f));
    check_scene("title", SCENE_UNCLASSIFIED);
    for (unsigned f = 301; f <= 740; f++) frame(opening(f));
    check_scene("narration", SCENE_UNCLASSIFIED);
    for (unsigned f = 741; f <= 6590; f++) frame(opening(f));
    State foyer = save();
    check_scene("foyer", SCENE_FIELD);
    for (unsigned f = 6591; f <= 6775; f++) frame(opening(f));
    check_scene("command", SCENE_FIELD_WINDOW);
    load(&foyer);
    sh_shortcut(4);
    for (int f = 0; f < 400 && !(ram()[0xc8] && ram()[0xc9] == 4); f++) frame(0);
    check_scene("look", SCENE_FIELD_WINDOW);
    load(&foyer);
    tap(64);
    CHECK(ram()[0x88] == 14, "Back in the field opens Life");
    check_scene("life", SCENE_FIELD_WINDOW);
    /* Tool icons: beside the names in the game's Life list, nowhere in the field. */
    {
        fe.s.tool_icons = 0; uint32_t *off = malloc(256 * 240 * 4); memcpy(off, fe_picture(), 256 * 240 * 4);
        fe.s.tool_icons = 1; const uint32_t *on = fe_picture();
        int changed = 0;
        for (int i = 0; i < 256 * 240; i++) changed += on[i] != off[i];
        CHECK(changed > 100, "tool icons appear in the Life list (%d pixels)", changed);
        load(&foyer);
        fe.s.tool_icons = 0; memcpy(off, fe_picture(), 256 * 240 * 4);
        fe.s.tool_icons = 1; on = fe_picture();
        changed = 0;
        for (int i = 0; i < 256 * 240; i++) changed += on[i] != off[i];
        CHECK(changed == 0, "no tool icons in the field with no window open");
        free(off);
    }

    /* The inventory (frontend/inventory.c): in Widescreen the game's Item
     * windows give way to one panel drawn from game state; the game's own
     * cursor is its focus, and nothing it shows changes the machine. */
    {
        load(&foyer);
        settings_for(1, 0, 0);
        /* The Controls hints have a setting of their own: without the party
         * panels they still show beside the playfield where they fit. */
        {
            int hx, hy, hw, hh, hints = fe.s.control_hints;
            fe.s.party_panels = 0; fe.s.control_hints = 1;
            compose(1680, 720);
            CHECK(fe_panel_rect(EL_HINTS, &hx, &hy, &hw, &hh) && !fe_panel_rect(EL_LIFE, &hx, &hy, &hw, &hh),
                  "without the party panels the Controls hints still show");
            compose(960, 720);
            CHECK(!fe_panel_rect(EL_HINTS, &hx, &hy, &hw, &hh), "...but not over the playfield where they do not fit");
            fe.s.party_panels = 1; fe.s.control_hints = hints;
        }
        fe.s.item_menu = 1;
        sh_shortcut(2);   /* Items */
        for (int f = 0; f < 200 && !(ram()[0x88] == 5 && ram()[0x54] == 1); f++) fe_frame();   /* one window: 5 */
        for (int f = 0; f < 10; f++) fe_frame();
        State items = save();
        CHECK(fe_inventory_state() == 1, "Items opens the inventory's browse state (%d)", fe_inventory_state());
        compose(1280, 720);
        int x, y, w, h;
        CHECK(fe_panel_rect(EL_INVENTORY, &x, &y, &w, &h) && x + w / 2 == 640 && y + h / 2 == 360,
              "the inventory panel is centred at 16:9 (%d,%d %dx%d)", x, y, w, h);
        CHECK(!fe_panel_rect(EL_LIFE, &x, &y, &w, &h), "the party panels step back while it is up");
        capture("inventory-browse-16x9", 1280, 720);
        /* Without the party panels it keeps the world's scale (it was drawn
         * at one window pixel per UI pixel). */
        fe.s.party_panels = 0;
        compose(1680, 720);
        CHECK(fe_panel_rect(EL_INVENTORY, &x, &y, &w, &h) && w == fe_inventory_width() * 3,
              "without the party panels the inventory follows the world's scale (%d wide)", w);
        fe.s.party_panels = 1;
        fe.s.item_menu = 0;
        compose(1280, 720);
        CHECK(!fe_panel_rect(EL_INVENTORY, &x, &y, &w, &h), "Item menu Classic keeps the game's windows");
        fe.s.item_menu = 1;
        settings_for(0, 0, 0);
        compose(960, 720);
        CHECK(!fe_panel_rect(EL_INVENTORY, &x, &y, &w, &h), "4:3 keeps the game's windows");
        settings_for(1, 0, 0);

        /* Down on a column's last row stays there. */
        for (int i = 0; i < 4; i++) { fe_key(81, 1, 0); fe_frame(); fe_key(81, 0, 0); for (int k = 0; k < 8; k++) fe_frame(); }
        CHECK(ram()[0x89] == 3, "Down stops at a column's last row (cursor %u)", ram()[0x89]);
        CHECK(fe_inventory_block_down(), "the panel follows the game's list on a lone character's window 5 ($88 %u)", ram()[0x88]);

        /* The same keys with the panel on and off reach the same state:
         * Right, Down to a carried slot, Confirm, Move, Confirm, Left,
         * Confirm (a refused or made exchange), Confirm. */
        static const int keys[] = {79, 81, 8, 81, 8, 80, 8, 8, 8};
        uint64_t hash[2];
        for (int pass = 0; pass < 2; pass++) {
            load(&items);
            fe.s.item_menu = pass;
            for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
                fe_key(keys[i], 1, 0); fe_frame(); fe_key(keys[i], 0, 0);
                for (int k = 0; k < 30; k++) fe_frame();
                compose(1280, 720);
                if (pass && i == 2) capture("inventory-action-16x9", 1280, 720);
                if (pass && i == 4) {
                    /* Akiko is alone in the foyer: the game refuses, and its
                     * message shows in the panel. */
                    CHECK(fe_inventory_state() == 3 || fe_inventory_state() == 4, "Move asks for a target or says why not (%d)", fe_inventory_state());
                    capture("inventory-move-16x9", 1280, 720);
                }
            }
            for (int k = 0; k < 120; k++) fe_frame();
            hash[pass] = sh_machine_memory_hash();
        }
        CHECK(hash[0] == hash[1], "the inventory changes nothing in the machine");
        fe.s.item_menu = 1;
        free(items.bytes);
    }

    /* The main hall, scrolled (the browser-era session route). */
    load(&foyer);
    for (int i = 0; i < 5; i++) tap((unsigned[]){128, 128, 4, 4, 128}[i]);
    for (int i = 0; i < 8; i++) { tap((unsigned[]){8, 8, 1, 8, 8, 1, 8, 2}[i]); settle(); }
    for (int i = 0; i < 5; i++) tap((unsigned[]){128, 4, 128, 128, 128}[i]);
    step(100, 0); settle();
    tap(2); settle(); tap(2); settle();
    /* The room change into the hall (game mode 5): the reference runs it
     * untouched; the skip presses Confirm when it starts and runs it at the
     * front end's skip speed. Both must arrive at the same state. */
    int skipped = 0;
    for (int i = 0; i <= 13; i++) {
        State before = save();
        saw_room_change = 0;
        tap(8); settle();
        if (saw_room_change && !skipped) {
            skipped = 1;
            State after = save();
            load(&before);
            int steps = 0;
            for (; steps < 3 || ram()[0x51] != 5; steps++) frame(steps < 3 ? 8 : 0);
            State at_start = save();
            int mode5 = 0;
            while (ram()[0x51] == 5) { frame(0); mode5++; }
            step(60, 0);
            uint64_t reference = sh_machine_memory_hash();
            load(&at_start);
            fe_key(8, 1, 0); fe_key(8, 0, 0);   /* E: Confirm */
            int speed = fe_speed(), ran = 0;
            while (ram()[0x51] == 5 && ran < 1000) { fe_frame(); const int16_t *s; fe_audio(&s); ran++; }
            step(60, 0);
            CHECK(speed > 1, "Confirm in a room change speeds it up (%dx over %d frames)", speed, mode5);
            CHECK(ran == mode5 && sh_machine_memory_hash() == reference, "a skipped room change ends in the same state (%d of %d frames)", ran, mode5);
            CHECK(fe_speed() == 1, "the skip ends with the room change");
            load(&after);
            free(at_start.bytes); free(after.bytes);
        }
        free(before.bytes);
    }
    CHECK(skipped, "found a room change on the way to the hall");
    CHECK(ram()[0x4b] == 0, "main hall");
    check_scene("hall", SCENE_FIELD);

    /* Wide rooms (frontend/room.c): the hall is three screens wide, so in
     * Wide the rest of it is drawn from the ROM and the camera follows the
     * leader; the game's own picture sits where its camera puts it. */
    {
        uint64_t hash0 = sh_machine_memory_hash();
        char name_buf[96];
        static uint32_t alone[256 * 240];
        int camera_x = ram()[0xab] << 8 | ram()[0xac], same = 0, total = 0;
        CHECK(fe_room_draw(alone, 256, camera_x), "the hall can be drawn from the ROM");
        const uint32_t *raw = sh_machine_argb();
        for (int y = 0; y < 240; y++)
            for (int x = 8; x < 256; x++) { total++; same += alone[y * 256 + x] == (raw[y * 256 + x] | 0xff000000u); }
        CHECK(same * 100 >= total * 97, "the drawn hall matches the game's picture at its camera (%d of %d pixels; the rest are sprites)", same, total);
        fe.s.wide_rooms = 1;
        fe.s.prompts = 0; fe.s.tool_icons = 0; fe.s.font = 0;
        for (int s = 1; s < 4; s++) {
            int ww = shapes[s].w, wh = shapes[s].h;
            settings_for(1, 0, 0);
            fe.s.party_panels = 0; fe.s.control_hints = 0;
            FeLayout l;
            fe_layout(ww, wh, &l);
            compose(ww, wh);
            int shift = fe_room_shift(), sx = l.game_w / 256, raw_ok = 1, room_px = 0, side_px = 0;
            for (int y = 0; y < 240; y += 3)
                for (int x = 8; x < 256; x += 3) {
                    int wx = l.game_x + (shift + x) * sx, wy = l.game_y + y * l.game_h / 240;
                    if (wx >= 0 && wx < ww) raw_ok &= composed[wy * ww + wx] == (raw[y * 256 + x] | 0xff000000u);
                }
            for (int y = l.game_y; y < l.game_y + l.game_h; y += 4)
                for (int x = 0; x < ww; x += 4) {
                    int c = (x - l.game_x) / sx - shift;
                    if (c >= -8 && c < 264) continue;
                    side_px++;
                    room_px += composed[y * ww + x] != 0xff000000u;
                }
            CHECK(raw_ok, "Wide rooms %s: the game's picture, unmodified, %d columns from the centre", shapes[s].name, shift);
            CHECK(room_px * 4 >= side_px, "Wide rooms %s: the room continues beside it (%d of %d samples)", shapes[s].name, room_px, side_px);
            snprintf(name_buf, sizeof(name_buf), "layout-hall-%s-rooms", shapes[s].name);
            capture(name_buf, ww, wh);
        }
        /* Walking the hall: every frame of the scrolling draws the room
         * (the game's camera and its picture never disagree). */
        State hall_state = save();
        static const unsigned walk[4] = {2, 1, 4, 8};   /* left, right, down, up */
        int frames = 0, drawn = 0, moved = 0, centred = 0, last_shift = fe_room_shift(), stale_v = 0, stale_h = 0;
        settings_for(1, 0, 0);
        FeLayout wl;
        fe_layout(shapes[2].w, shapes[2].h, &wl);
        for (int d = 0; d < 4; d++)
            for (int f = 0; f < 70; f++) {
                frame(walk[d]);
                compose(shapes[2].w, shapes[2].h);
                frames++;
                drawn += fe_room_drawn();
                if (fe_room_stale_lines()) { if (d < 2) stale_h++; else stale_v++; }
                moved += fe_room_shift() != last_shift;
                last_shift = fe_room_shift();
                /* The leader in the middle, unless the game's 256 pixels
                 * would leave the frame. */
                uint8_t cart[8192];
                sh_machine_battery(cart);
                int id = cart[0x179] < 5 ? cart[0x179] : 0, at = wl.pic_e + fe_room_shift();
                int lx = ram()[0x451 + id] << 8 | ram()[0x46c + id], cam = ram()[0xab] << 8 | ram()[0xac];
                int col = at + lx - cam, off = col - wl.pic_w / 2;
                centred += (off >= -4 && off <= 4) || at == 0 || at == wl.pic_w - 256;
            }
        CHECK(drawn == frames && moved > 0, "Wide rooms while walking the hall: drawn on %d of %d frames, the view moved on %d", drawn, frames, moved);
        CHECK(centred == frames, "Wide rooms keep the leader in the middle of the frame (%d of %d frames)", centred, frames);
        /* Scrolling up or down, the game writes the new row of tiles a few
         * frames late into its top or bottom lines; those lines keep the
         * drawing (owner report, December 6, 2026: flicker at the edges). */
        CHECK(stale_v > 0 && stale_h == 0, "Wide rooms cover the game's late rows while scrolling vertically (%d frames; %d while walking sideways)", stale_v, stale_h);
        /* The command window moves, whole, to the middle of the frame, and the
         * room is drawn where it was. */
        frame(0x80);
        for (int f = 0; f < 30; f++) frame(0);
        compose(shapes[2].w, shapes[2].h);
        FeBox boxes[8];
        int wdx = 0, wn = fe_room_windows(boxes, &wdx);
        int u0 = 256, u1 = 0;
        for (int i = 0; i < wn; i++) {
            if (boxes[i].x < u0) u0 = boxes[i].x;
            if (boxes[i].x + boxes[i].w > u1) u1 = boxes[i].x + boxes[i].w;
        }
        int mid = wl.pic_e + fe_room_shift() + wdx + (u0 + u1) / 2;
        CHECK(ram()[0x88] && wn >= 1 && mid >= wl.pic_w / 2 - 8 && mid <= wl.pic_w / 2 + 8,
              "Wide rooms: the command window, %d box(es), centred at column %d of %d", wn, mid, wl.pic_w);
        capture("layout-hall-21x9-window", shapes[2].w, shapes[2].h);
        load(&hall_state);
        free(hall_state.bytes);
        fe.s.wide_rooms = 0;
        compose(shapes[2].w, shapes[2].h);
        CHECK(fe_room_shift() == 0, "with Wide rooms off the picture stays centred");
        fe.s.wide_rooms = 1;
        CHECK(sh_machine_memory_hash() == hash0, "Wide rooms change nothing in the machine");
        fe.s.party_panels = 1; fe.s.control_hints = 1;
    }

    /* Lighting (frontend/light.c): presentation only. In the hall it shades
     * the picture; a fresco room is graded brighter than the hall; in room
     * $01, which the game keeps dark, it leaves the dark alone without the
     * candle and lights a circle around the holder with it. */
    {
        int ww = shapes[2].w, wh = shapes[2].h;
        uint64_t hash0 = sh_machine_memory_hash();
        settings_for(1, 0, 0);
        fe.s.wide_rooms = 1; fe.s.lighting = 0;
        size_t bytes = (size_t)ww * wh * 4;
        uint32_t *plain = malloc(bytes);
        compose(ww, wh);
        memcpy(plain, composed, bytes);
        fe.s.lighting = 1;
        compose(ww, wh);
        CHECK(memcmp(plain, composed, bytes) != 0 && !fe_light_dark_room, "Lighting shades the hall (not a dark room)");
        /* Occlusion: the hall's floor darkens against its walls (owner
         * request, December 6, 2026). */
        CHECK(fe_light_occluded > 500, "occlusion shades the floor along the hall's walls (%d pixels)", fe_light_occluded);
        capture("layout-hall-21x9-lighting", ww, wh);
        CHECK(sh_machine_memory_hash() == hash0, "Lighting changes nothing in the machine");
        double hall_kept = kept_light(plain, ww, wh);

        /* The fresco rooms share the cozy look; every other room the cold one
         * (owner, December 6, 2026). */
        static const int frescoes[] = {0x1a, 0x1e, 0x1f, 0x25, 0x2f, 0x3a, 0x41, 0x42, 0x46, 0x47};
        int cozy = 0, cold = 0, real = 0;
        for (size_t i = 0; i < sizeof(frescoes) / sizeof(frescoes[0]); i++) cozy += fe_light_look(frescoes[i]) == fe_light_look_cozy();
        for (int r = 0; r < 0x60; r++)
            if (fe_map_room_real(r)) { real++; cold += fe_light_look(r) == fe_light_look(0x00); }
        CHECK(cozy == 10 && fe_light_look(0x00) != fe_light_look_cozy() && cold == real - 10, "room looks: %d of 10 fresco rooms cozy, %d of %d other rooms cold", cozy, cold, real - 10);

        State hall_state = save();
        CHECK(sh_cheat_warp(0x1a), "teleport to the fresco room $1A");
        for (int f = 0; f < 400 && !(ram()[0x51] == 2 && ram()[0x4b] == 0x1a); f++) step(1, 0);
        step(30, 0);
        fe.s.lighting = 0;
        compose(ww, wh);
        memcpy(plain, composed, bytes);
        fe.s.lighting = 1;
        compose(ww, wh);
        double cozy_kept = kept_light(plain, ww, wh);
        CHECK(ram()[0x4b] == 0x1a && cozy_kept > hall_kept + 0.12, "the fresco room keeps more light than the hall (%.2f, hall %.2f)", cozy_kept, hall_kept);
        capture("layout-fresco-21x9-lighting", ww, wh);
        load(&foyer);
        seed_cart(0x61fd, 1, 4);
        for (int id = 0; id < 4; id++) set_position(id, 200 + 16 * id, 200);
        sh_shortcut(1);
        step(140, 0);
        CHECK(ram()[0x4b] == 1, "room $01 (got %02X)", ram()[0x4b]);
        fe.s.lighting = 0;
        compose(ww, wh);
        memcpy(plain, composed, bytes);
        fe.s.lighting = 1;
        compose(ww, wh);
        CHECK(fe_light_dark_room && !memcmp(plain, composed, bytes), "room $01 is dark, and without the candle Lighting leaves it as the game draws it");
        uint8_t cart0[8192];
        sh_machine_battery(cart0);
        int leader = cart0[0x179] < 5 ? cart0[0x179] : 0;
        sh_machine_poke(0x627d + leader, 0x26);
        step(30, 0);
        compose(ww, wh);
        FeLayout l;
        fe_layout(ww, wh, &l);
        long lit_near = 0, lit_far = 0, near_n = 0, far_n = 0;
        int cx = l.game_x + l.game_w / 2, cy = l.game_y + l.game_h / 2;
        for (int y = l.game_y; y < l.game_y + l.game_h; y += 3)
            for (int x = 0; x < ww; x += 3) {
                int dx = x - cx, dy = y - cy, on = (composed[y * ww + x] & 0xffffff) != 0;
                long d2 = (long)dx * dx + (long)dy * dy, r = l.game_w / 256 * 40;
                if (d2 < r * r) { near_n++; lit_near += on; }
                else if (d2 > 9 * r * r) { far_n++; lit_far += on; }
            }
        CHECK(lit_near * 2 > near_n && lit_far * 10 < far_n, "with the candle a lit circle: %ld of %ld near, %ld of %ld far (the room hint panel)", lit_near, near_n, lit_far, far_n);
        capture("layout-dark-21x9-candle", ww, wh);
        load(&hall_state);
        free(hall_state.bytes);
        free(plain);
        fe.s.lighting = 0;
    }

    /* Combat, from the browser test's fixture (as the browser-era core test built it). */
    load(&foyer);
    seed_cart(0x61fd, 32, 4);
    int xs[4] = {488, 520, 536, 552};
    for (int id = 0; id < 4; id++) set_position(id, xs[id], 56);
    sh_shortcut(1);
    step(140, 0);
    /* The battle's opening (owner report, December 6, 2026: the effects
     * dropped as a battle began): the field's layout stays while the game
     * still shows the field and the black after it, and the battle's layout
     * comes with the battle's picture, never back again. */
    int opening_frames = 0, opening_field = 0, opening_back = 0, opening_seen_battle = 0;
    fe_battle_intro_reset();
    for (int turn = 0; turn < 280 && ram()[0x88] != 12; turn++) {
        for (int f = 0; f < 26; f++) {
            frame(f < 11 ? (turn % 12 < 6 ? 8 : 4) : 0);
            fe_battle_intro();   /* the game window does this every frame (fe_speed) */
            if (ram()[0x51] != 10) continue;
            int sc = fe_current_scene();
            if (sc == SCENE_BATTLE) opening_seen_battle = 1;
            else if (opening_seen_battle) opening_back = 1;
            else { opening_frames++; opening_field += sc == SCENE_FIELD; }
        }
        if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) { step(3, 128); step(26, 0); }
    }
    CHECK(opening_frames > 200 && opening_field == opening_frames && opening_seen_battle && !opening_back,
          "a battle's opening keeps the field's layout until the battle's picture (%d of %d frames, then battle %d, back %d)",
          opening_field, opening_frames, opening_seen_battle, opening_back);
    step(120, 0);
    CHECK(ram()[0x51] == 10 && ram()[0x88] == 12 && ram()[0xc2] == 21, "battle commands (%d %d %d)", ram()[0x51], ram()[0x88], ram()[0xc2]);
    if (ram()[0x51] == 10) check_scene("battle", SCENE_BATTLE);
    if (ram()[0x51] == 10) {
        /* The redesigned battle's log, the enemy's name and the bar. */
        /* The encounter differs by version (a Wisp on the mapper 2 build). */
        char line[64], enemy[32], first[40];
        CHECK(fe_battle_enemy(enemy, sizeof(enemy)) && enemy[0], "the centre window names the enemy (%s)", enemy);
        snprintf(first, sizeof(first), "%s!!", enemy);
        CHECK(fe_battle_log_line(0, line, sizeof(line)) && !strcmp(line, first) && !fe_battle_log_line(1, line, sizeof(line)),
              "the log holds the battle's first message, the enemy's name (%s)", line);
        State commands = save();
        FeLayout bl;
        /* Wide with the panels: Right reaches the game as Down (the next
         * command); the cursor stops at Run as the game's does. */
        settings_for(1, 0, 0);
        fe_layout(1280, 720, &bl);
        int order_ok = bl.battle;
        for (int i = 0; i < 6; i++) {
            for (int f = 0; f < 3; f++) fe_frame();
            fe_pad_button(FE_PAD_RIGHT, 1);
            for (int f = 0; f < 4; f++) fe_frame();
            fe_pad_button(FE_PAD_RIGHT, 0);
            for (int f = 0; f < 12; f++) fe_frame();
            order_ok &= ram()[0x89] == (i < 4 ? i + 1 : 4);
        }
        fe_pad_button(FE_PAD_LEFT, 1);
        for (int f = 0; f < 4; f++) fe_frame();
        fe_pad_button(FE_PAD_LEFT, 0);
        for (int f = 0; f < 12; f++) fe_frame();
        CHECK(order_ok && ram()[0x89] == 3, "Wide battle: Left and Right step the game's cursor along the bar (%d)", ram()[0x89]);
        /* Original keeps the game's own grid: Right goes to Pray. */
        load(&commands);
        settings_for(0, 0, 0);
        fe_layout(1280, 720, &bl);
        for (int f = 0; f < 3; f++) fe_frame();
        fe_pad_button(FE_PAD_RIGHT, 1);
        for (int f = 0; f < 4; f++) fe_frame();
        fe_pad_button(FE_PAD_RIGHT, 0);
        for (int f = 0; f < 12; f++) fe_frame();
        CHECK(!bl.battle && ram()[0x89] == 3, "Original battle: Right moves the game's cursor as it always did (%d)", ram()[0x89]);
        /* The centre window follows the game: Tool's item list, then a message. */
        load(&commands);
        settings_for(1, 0, 0);
        step(3, 4); step(12, 0); step(3, 128); step(30, 0);
        CHECK(ram()[0x88] == 10, "Tool opens the game's item list (%d)", ram()[0x88]);
        capture("battle-16x9-tool-list", 1280, 720);
        load(&commands);
        step(3, 128);
        for (int f = 0; f < 120 && !(ram()[0xc8] && ram()[0xc9] == 4); f++) frame(0);
        CHECK(fe_battle_log_line(0, line, sizeof(line)) && strstr(line, "attacks"), "an attack's message reaches the log (%s)", line);
        capture("battle-16x9-attack-message", 1280, 720);
        free(commands.bytes);
    }

    /* Music under effects (music.c, owner report, December 6, 2026: getting
     * hurt cut into the music). In room $4C, placed as in the owner's save,
     * an effect takes a pulse channel from the music within 300 frames. The
     * layer puts the music back under it, adds nothing before the first
     * effect and leaves the machine alone. */
    {
        load(&foyer);
        CHECK(sh_cheat_warp(0x4c), "teleport to room $4C");
        for (int f = 0; f < 400 && !(ram()[0x51] == 2 && ram()[0x4b] == 0x4c); f++) step(1, 0);
        static const int at[5][2] = {{152, 136}, {88, 120}, {360, 328}, {456, 360}, {216, 120}};   /* as in the owner's save */
        for (int id = 0; id < 5; id++) set_position(id, at[id][0], at[id][1]);
        step(2, 0);
        State cold = save();
        enum { FRAMES = 300 };
        static int16_t pcm[2][FRAMES][2048];
        static size_t pcm_n[2][FRAMES];
        uint64_t end[2];
        int effects = 0, layered = 0, first = -1, masks = 0;
        for (int run = 0; run < 2; run++) {
            load(&cold);
            fe.s.layered_sound = !run;
            fe_sound_reset();
            for (int f = 0; f < FRAMES; f++) {
                fe_sound_before();
                sh_machine_frame(0);
                const int16_t *p;
                size_t n = sh_machine_audio(&p);
                if (n > 2048) n = 2048;
                memcpy(pcm[run][f], p, n * sizeof(int16_t));
                pcm_n[run][f] = n;
                fe_sound_after(pcm[run][f], n);
                if (!run && (ram()[0x0f] & 15)) { effects++; masks |= ram()[0x0f] & 15; if (first < 0) first = f; }
                if (!run && fe_sound_layered()) layered++;
            }
            end[run] = sh_machine_memory_hash();
        }
        int before_same = 1, differ = 0;
        for (int f = 0; f < FRAMES; f++) {
            int same = pcm_n[0][f] == pcm_n[1][f] && !memcmp(pcm[0][f], pcm[1][f], pcm_n[0][f] * sizeof(int16_t));
            if (f < first && !same) before_same = 0;
            if (!same) differ++;
        }
        CHECK(ram()[0x4b] == 0x4c && effects >= 10 && layered >= effects && before_same && differ * 4 >= effects * 3 && end[0] == end[1],
              "music under effects: %d effect frames (channels %x) from frame %d, layered %d, %d frames changed, none before, machine unchanged %d",
              effects, masks, first, layered, differ, end[0] == end[1]);
        fe.s.layered_sound = 1;
        free(cold.bytes);
    }

    /* Layout settings mid-game change no game state or timing. */
    load(&foyer);
    uint64_t reference[240];
    for (int i = 0; i < 240; i++) { frame(i % 60 < 12 ? 1 : 0); reference[i] = sh_machine_memory_hash(); }
    load(&foyer);
    int same = 1;
    for (int i = 0; i < 240; i++) {
        if (i % 20 == 0) {
            fe.s.display_mode = (i / 20) & 1; fe.s.safe_full = (i / 40) & 1; fe.s.party_panels = !((i / 60) & 1);
            fe.s.tool_icons = (i / 20) % 3 != 0; fe.s.ui_large = (i / 80) & 1;
            compose(shapes[(i / 20) % 4].w, shapes[(i / 20) % 4].h);
        }
        frame(i % 60 < 12 ? 1 : 0);
        if (sh_machine_memory_hash() != reference[i]) same = 0;
    }
    CHECK(same, "toggling layout settings mid-game leaves every frame's state unchanged");
    /* The fill depends only on the frame: two compositions are identical. */
    settings_for(1, 0, 0);
    compose(1680, 720);
    uint8_t a[32], b[32];
    rmod_sha256_compute((const uint8_t *)composed, 1680 * 720 * 4, a);
    compose(1680, 720);
    rmod_sha256_compute((const uint8_t *)composed, 1680 * 720 * 4, b);
    CHECK(!memcmp(a, b, 32), "the composition is deterministic");
    /* A narrow window keeps the full playfield and hides the panels. */
    FeLayout l;
    fe_layout(960, 720, &l);
    CHECK(!l.panels && l.game_h == 720, "4:3 in Wide: panels give way, full-size playfield (%d)", l.game_h);
    fe_layout(1920, 1080, &l);
    CHECK(l.panels && l.game_h == 720 && l.hud_scale == 3, "1920x1080: 3x playfield with panels at 3x (%d, %d)", l.game_h, l.hud_scale);

    if (fixture_path && update_fixture) {
        FILE *f = sh_fopen(fixture_path, "wb");
        if (f) { fwrite(fixture_out, 1, fixture_len, f); fclose(f); printf("Wrote %d capture hashes to %s\n", captures, fixture_path); }
    } else if (fixture_in) CHECK(!mismatches, "%d of %d captures differ from %s", mismatches, captures, fixture_path);
    fe_shutdown();
    if (miss_path) {
        int n = sh_machine_miss_write(miss_path);
        CHECK(n >= 0, "cannot write %s", miss_path);
        printf("Interpreted ROM addresses: %d (%s).\n", n, miss_path);
    }
    printf("%d checks, %d failures, %d captures\n", checks, failures, captures);
    return failures ? 1 : 0;
}
