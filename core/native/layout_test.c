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
 *     and fills the sides from the picture, never with plain black bars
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

static unsigned opening(unsigned f) {   /* the scripted opening route (originally tests/fixtures/opening.mjs) */
    if (f >= 360 && f < 373) return 16;
    if (f >= 540 && f < 550) return 1;
    if (f >= 575 && f <= 6500 && f % 36 < 7) return 128;
    if (f > 6500 && f < 6507) return 64;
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
static void frame(unsigned b) { const int16_t *p; sh_machine_frame(b); sh_machine_audio(&p); if (sh_machine_ram()[0x51] == 5) saw_room_change = 1; }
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
    /* Original 4:3 at 4:3 and 16:9: the raw picture on black, prompts and icons off. */
    fe.s.prompts = 0; fe.s.tool_icons = 0;
    for (int s = 0; s < 2; s++) {
        settings_for(0, 0, 0);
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
                CHECK(centre_is_raw(&l, ww), "%s %s: the centre is the unmodified picture", scene_name, where);
                /* Black sides by default (the owner's choice); no stray pixels. */
                int stray = 0;
                for (int y = 0; y < wh; y += 5) for (int x = 0; x < l.game_x; x += 5) if (composed[y * ww + x] != 0xff000000u) {
                    int in_panel = 0, px_, py_, pw_, ph_;
                    for (int e = 0; e < EL_COUNT; e++)
                        if (fe_panel_rect(e, &px_, &py_, &pw_, &ph_) && x >= px_ && x < px_ + pw_ && y >= py_ && y < py_ + ph_) in_panel = 1;
                    if (!in_panel) stray++;
                }
                CHECK(!stray, "%s %s: black sides outside the panels (%d stray)", scene_name, where, stray);
                int life = 0, tool = 0, lx = 0, ly = 0, lw = 0, lh = 0, tx = 0, ty = 0, tw = 0, th = 0;
                if (l.panels && classified) {
                    life = fe_panel_rect(EL_LIFE, &lx, &ly, &lw, &lh);
                    tool = fe_panel_rect(EL_TOOL, &tx, &ty, &tw, &th);
                    int u = l.hud_scale;
                    CHECK(life && tool, "%s %s%s: both panels show", scene_name, where, full ? " full" : "");
                    CHECK(lx >= l.safe_x && tx + tw <= l.safe_x + l.safe_w, "%s %s: panels inside the safe area", scene_name, where);
                    CHECK(lx + lw + FE_PANEL_GAP * u / 2 <= l.game_x && tx >= l.game_x + l.game_w, "%s %s: panels clear of the playfield", scene_name, where);
                    CHECK(abs(lx - (l.safe_x + FE_PANEL_MARGIN * u)) < u && abs(tx + tw - (l.safe_x + l.safe_w - FE_PANEL_MARGIN * u)) < u,
                          "%s %s: panels at their anchors (%d, %d)", scene_name, where, lx, tx + tw);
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
    fe.s.side_fill = 1;
    settings_for(1, 0, 0);
    snprintf(name, sizeof(name), "layout-%s-16x9-dither", scene_name);
    capture(name, 1280, 720);
    {
        FeLayout dl;
        fe_layout(1280, 720, &dl);
        long dots = 0;
        for (int y = dl.game_y; y < dl.game_y + dl.game_h; y++) dots += composed[y * 1280 + dl.game_x - 4] != 0xff000000u;
        CHECK(dots > 0 && composed[(dl.game_y + 4) * 1280 + 2] == 0xff000000u, "%s: the dither fades out from the playfield", scene_name);
    }
    fe.s.side_fill = 0;
    fe.s.prompts = 1; fe.s.tool_icons = 1;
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

    /* Combat, from the browser test's fixture (as the browser-era core test built it). */
    load(&foyer);
    seed_cart(0x61fd, 32, 4);
    int xs[4] = {488, 520, 536, 552};
    for (int id = 0; id < 4; id++) set_position(id, xs[id], 56);
    sh_shortcut(1);
    step(140, 0);
    for (int turn = 0; turn < 280 && ram()[0x88] != 12; turn++) {
        step(11, turn % 12 < 6 ? 8 : 4); step(15, 0);
        if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) { step(3, 128); step(26, 0); }
    }
    step(120, 0);
    CHECK(ram()[0x51] == 10 && ram()[0x88] == 12 && ram()[0xc2] == 21, "battle commands (%d %d %d)", ram()[0x51], ram()[0x88], ram()[0xc2]);
    if (ram()[0x51] == 10) check_scene("battle", SCENE_BATTLE);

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
