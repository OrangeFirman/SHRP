/* Front-end tests (Phase 4): the in-game menu driven by gamepad input only,
 * the keyboard path, prompts, settings files, save slots, and the promise
 * that the menu never changes game state or frame timing.
 *
 *   sweet-home-frontend-test.exe --rom <file.nes> --ips <SH100.IPS> --data-dir <empty scratch folder>
 *       [--captures <folder>]          write PNG captures (local QA only: they contain game pixels)
 *       [--fixture <file>]             compare capture hashes with this file
 *       [--update-fixture]             rewrite it instead
 *
 * Runs without a window. The fixture holds SHA-256 hashes only. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "cartridge.h"
#include "machine.h"
#include "persist.h"
#include "utf8_path.h"
#include "recomp_mod/sha256.h"
#include "../../frontend/fe.h"
#include "../../frontend/fe_internal.h"
#include "../../frontend/layout/layout.h"
int fe_wheel_open(void);
int fe_wheel_selection(void);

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

static double now_ms;
static void tick(double ms) { now_ms += ms; fe_update(now_ms); }
static void pad(int b) { fe_pad_button(b, 1); tick(16); fe_pad_button(b, 0); tick(16); }
static void key(int sc) { fe_key(sc, 1, 0); tick(16); fe_key(sc, 0, 0); tick(16); }
static uint64_t hash(void) { return sh_machine_memory_hash(); }
/* A host loop iteration: frames only when the front end allows them. */
static int host(int iterations) {
    int ran = 0;
    for (int i = 0; i < iterations; i++) {
        tick(16.7);
        if (fe_running()) { fe_frame(); const int16_t *s; fe_audio(&s); ran++; }
    }
    return ran;
}
static const char *page(void) { return fe_menu_page_name(); }
static const char *label(void) { return fe_menu_focus_label(); }
static int down_to(const char *want, int max) {
    for (int i = 0; i < max; i++) { if (!strcmp(label(), want)) return 1; pad(FE_PAD_DOWN); }
    return !strcmp(label(), want);
}
static int key_down_to(const char *want, int max) {
    for (int i = 0; i < max; i++) { if (!strcmp(label(), want)) return 1; key(81); }
    return !strcmp(label(), want);
}
static void pad_tab(int want) { for (int i = 0; i < 5 && fe_menu_tab() != want; i++) pad(FE_PAD_RB); }

/* ---- Captures ---- */
static const char *capture_dir, *fixture_path;
static int update_fixture;
static char fixture_out[65536];
static size_t fixture_len;
static char *fixture_in;
static int captures, capture_mismatches;

static void png_write(const char *path, const uint32_t *argb, int w, int h) {
    /* Stored (uncompressed) deflate blocks: no zlib needed. */
    size_t raw_len = (size_t)(w * 3 + 1) * h, blocks = (raw_len + 65534) / 65535;
    size_t z_len = 2 + raw_len + blocks * 5 + 4;
    uint8_t *raw = malloc(raw_len), *z = malloc(z_len);
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * (w * 3 + 1);
        row[0] = 0;
        for (int x = 0; x < w; x++) {
            uint32_t p = argb[y * w + x];
            row[1 + x * 3] = (uint8_t)(p >> 16); row[2 + x * 3] = (uint8_t)(p >> 8); row[3 + x * 3] = (uint8_t)p;
        }
    }
    size_t o = 0, done = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    while (done < raw_len) {
        size_t n = raw_len - done > 65535 ? 65535 : raw_len - done;
        z[o++] = done + n == raw_len; z[o++] = (uint8_t)n; z[o++] = (uint8_t)(n >> 8);
        z[o++] = (uint8_t)~n; z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, raw + done, n); o += n; done += n;
    }
    uint32_t adler = (b << 16) | a;
    z[o++] = (uint8_t)(adler >> 24); z[o++] = (uint8_t)(adler >> 16); z[o++] = (uint8_t)(adler >> 8); z[o++] = (uint8_t)adler;
    static uint32_t table[256];
    if (!table[1]) for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; table[n] = c; }
    FILE *f = sh_fopen(path, "wb");
    if (!f) { free(raw); free(z); return; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                        (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 2, 0, 0, 0};
    const struct { const char *type; const uint8_t *data; size_t len; } chunks[3] = {{"IHDR", ihdr, 13}, {"IDAT", z, o}, {"IEND", NULL, 0}};
    for (int i = 0; i < 3; i++) {
        uint8_t len[4] = {(uint8_t)(chunks[i].len >> 24), (uint8_t)(chunks[i].len >> 16), (uint8_t)(chunks[i].len >> 8), (uint8_t)chunks[i].len};
        uint32_t crc = ~0u;
        for (int k = 0; k < 4; k++) crc = table[(crc ^ (uint8_t)chunks[i].type[k]) & 255] ^ (crc >> 8);
        for (size_t k = 0; k < chunks[i].len; k++) crc = table[(crc ^ chunks[i].data[k]) & 255] ^ (crc >> 8);
        crc = ~crc;
        uint8_t c[4] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc};
        fwrite(len, 1, 4, f); fwrite(chunks[i].type, 1, 4, f);
        if (chunks[i].len) fwrite(chunks[i].data, 1, chunks[i].len, f);
        fwrite(c, 1, 4, f);
    }
    fclose(f);
    free(raw); free(z);
}

static void capture(const char *name, int w, int h) {
    uint32_t *px = malloc((size_t)w * h * 4);
    fe_compose(w, h, px);
    uint8_t digest[32];
    char hex[65];
    rmod_sha256_compute((const uint8_t *)px, (size_t)w * h * 4, digest);
    sh_hex(digest, 32, hex);
    captures++;
    fixture_len += (size_t)snprintf(fixture_out + fixture_len, sizeof(fixture_out) - fixture_len, "%s %s\n", name, hex);
    if (fixture_in && !update_fixture) {
        char needle[160];
        snprintf(needle, sizeof(needle), "%s %s\n", name, hex);
        if (!strstr(fixture_in, needle)) { capture_mismatches++; printf("Capture differs: %s\n", name); }
    }
    if (capture_dir) {
        char path[1200];
        snprintf(path, sizeof(path), "%s/%s.png", capture_dir, name);
        png_write(path, px, w, h);
    }
    free(px);
}

static const struct { const char *name; int w, h; } sizes[] = {{"4x3", 960, 720}, {"16x9", 1280, 720}, {"21x9", 1680, 720}};
static void capture_set(const char *page_name) {
    for (int s = 0; s < 3; s++)
        for (int ui = 0; ui < 2; ui++)
            for (int fam = 1; fam <= 3; fam++) {
                fe.s.ui_large = ui;
                fe.s.labels = fam;
                char name[96];
                snprintf(name, sizeof(name), "%s-%s-%s-%s", page_name, sizes[s].name, ui ? "large" : "default",
                         fam == 1 ? "xbox" : fam == 2 ? "playstation" : "switch");
                capture(name, sizes[s].w, sizes[s].h);
            }
    fe.s.ui_large = 0;
    fe.s.labels = 0;
    /* Keyboard glyphs at 16:9. */
    int was_pad = fe.last_pad;
    fe.last_pad = 0;
    char name[96];
    snprintf(name, sizeof(name), "%s-16x9-default-keyboard", page_name);
    capture(name, 1280, 720);
    fe.last_pad = was_pad;
}

/* Compares a picture region with a glyph drawn the same way the prompt is. */
static int prompt_matches(int is_pad, int code, int family) {
    int x, y, w, h;
    if (!fe_prompt_rect(&x, &y, &w, &h)) return 0;
    uint32_t expect[40 * 14];
    FeCanvas c;
    int gw = fe_input_glyph_width(is_pad, code, family);
    if (gw + 2 != w) return 0;
    fe_canvas_from(&c, expect, w, 14);
    fe_fill(&c, 0, 0, w, 14, fe_color(C_BLACK));
    fe_input_glyph(&c, 1, 1, is_pad, code, family);
    const uint32_t *pic = fe_picture();
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (pic[(y + j) * 256 + x + i] != expect[j * w + i]) return 0;
    return 1;
}

static int pace(FePacing *p, double dt) {   /* one pass of the window's loop, presenting */
    int n = fe_pacing_frames(p, dt);
    fe_pacing_presented(p, dt);
    return n;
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
        else { fprintf(stderr, "Unknown argument %s\n", argv[i]); return 2; }
    }
    if (!rom_path || !ips_path || !data) { fprintf(stderr, "usage: --rom --ips --data-dir [--captures dir] [--fixture file [--update-fixture]]\n"); return 2; }
    if (capture_dir) sh_mkdir(capture_dir);
    fe_test_clock = 1796083200;   /* 2026-12-01 00:00 UTC */
    size_t rom_len, ips_len;
    uint8_t *rom = read_file(rom_path, &rom_len), *ips = read_file(ips_path, &ips_len);
    static ShCartridge cart;
    char error[512], data_dir[1024];
    if (!rom || !ips || !sh_prepare(rom, rom_len, ips, ips_len, &cart)) { fprintf(stderr, "Cannot prepare the cartridge.\n"); return 1; }
    static char versioned[1024];
    if (fixture_path) { sh_version_file(cart.version, fixture_path, versioned, sizeof(versioned)); fixture_path = versioned; }
    if (fixture_path && !update_fixture) { size_t n; fixture_in = (char *)read_file(fixture_path, &n); if (fixture_in) fixture_in = realloc(fixture_in, n + 1), fixture_in[n] = 0; }
    CHECK(!fixture_path || update_fixture || fixture_in, "cannot read %s", fixture_path);
    if (!sh_data_dir(data, data_dir, sizeof(data_dir), error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }

    /* ---- Units: display filters (filter.c) ---- */
    {
        enum { W = 16, H = 12 };
        static uint32_t src[W * H], white[W * H], black[W * H];
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                src[y * W + x] = x + y < 12 ? 0xff102030u : 0xffe0c080u;   /* a staircase edge */
                white[y * W + x] = 0xffffffffu;
                black[y * W + x] = 0xff000000u;
            }
        CHECK(fe_filter(FE_FILTER_SHARP, src, W, H, 1) == src && fe_filter_scale(FE_FILTER_SHARP, 256, 960) == 1
              && !fe_filter_linear(FE_FILTER_SHARP) && fe_filter_linear(FE_FILTER_CRT), "CRT off uses the picture itself, drawn nearest");
        fe.s.crt = 0;
        CHECK(fe_filter_mode() == FE_FILTER_SHARP, "the CRT setting is off by default");
        fe.s.crt = 1;
        CHECK(fe_filter_mode() == FE_FILTER_CRT, "the CRT setting turns the filter on");
        fe.s.crt = 0;
        int k = fe_filter_scale(FE_FILTER_CRT, 256, 960);
        CHECK(k == 4 && fe_filter_scale(FE_FILTER_CRT, 256, 240) == 3 && (long)fe_filter_scale(FE_FILTER_CRT, 1200, 2160) * 1200 * 240
              * fe_filter_scale(FE_FILTER_CRT, 1200, 2160) <= 4500000L, "CRT scales by the window, within its pixel budget");
        const uint32_t *b = fe_filter(FE_FILTER_CRT, black, W, H, 4);
        int dark = b != NULL;
        for (int i = 0; dark && i < W * 4 * H * 4; i++) dark &= (b[i] & 0xffffff) == 0;
        CHECK(dark, "CRT keeps black black");
        const uint32_t *wt = fe_filter(FE_FILTER_CRT, white, W, H, 4);
        /* Green, in the middle of the picture: a line's centre row against
         * the row between two lines, on a green stripe of the mask. */
        int gx = 9 * 4 + (1 - (9 * 4) % 3 + 3) % 3, mid = 6 * 4;
        unsigned centre = wt ? (wt[(mid + 1) * W * 4 + gx] >> 8 & 255) : 0, edge = wt ? (wt[mid * W * 4 + gx] >> 8 & 255) : 0;
        static uint32_t grey[W * H];
        for (int i = 0; i < W * H; i++) grey[i] = 0xff404040u;
        const uint32_t *g = fe_filter(FE_FILTER_CRT, grey, W, H, 4);
        unsigned g_centre = g ? (g[(mid + 1) * W * 4 + gx] >> 8 & 255) : 0, g_edge = g ? (g[mid * W * 4 + gx] >> 8 & 255) : 0;
        unsigned off = wt ? (wt[(mid + 1) * W * 4 + gx + 1] >> 8 & 255) : 0;
        CHECK(centre >= 200 && g_edge * 10 < g_centre * 8 && edge * 10 >= centre * 6 && off * 10 < centre * 8,
              "CRT: dark lines thin between lines (%u of %u), white lines stay wide (%u of %u), the mask dims other stripes (%u)", g_edge, g_centre, edge, centre, off);
        const uint32_t *corner = fe_filter(FE_FILTER_CRT, white, W, H, 4);
        CHECK(corner && (corner[0] & 0xffffff) == 0, "CRT rounds the corners");
    }

    /* ---- Units: frame pacing with VSync (pacing.c) ---- */
    {
        FePacing p;
        int total = 0, most = 0, ok = 1;
        fe_pacing_init(&p, 60);
        for (int i = 0; i < 600; i++) { int n = pace(&p, 1 / 60.0); ok &= n == 1; }
        CHECK(p.mode == FE_PACE_LOCKSTEP && ok, "60 Hz: one frame every refresh");
        fe_pacing_init(&p, 59.94);
        CHECK(p.mode == FE_PACE_LOCKSTEP && p.every == 1 && fabs(fe_pacing_audio_ratio(&p, 0.05, 0.05) - 60.0988 / 59.94) < 1e-9,
              "59.94 Hz: lockstep, audio stretched by %.5f", fe_pacing_audio_ratio(&p, 0.05, 0.05));
        fe_pacing_init(&p, 120);
        ok = 1;
        for (int i = 0; i < 600; i++) { int n = pace(&p, 1 / 120.0); ok &= n == (i & 1); total += n; }
        CHECK(p.every == 2 && ok && total == 300, "120 Hz: a frame every second refresh");
        double rates[] = {144, 75, 165};
        for (int r = 0; r < 3; r++) {
            fe_pacing_init(&p, rates[r]);
            total = most = 0;
            for (int i = 0; i < (int)rates[r] * 10; i++) { int n = pace(&p, 1 / rates[r]); total += n; if (n > most) most = n; }
            CHECK(p.mode == FE_PACE_TIMER && total >= 600 && total <= 601 && most == 1,
                  "%.0f Hz: %d frames in 10 s, never two in one refresh", rates[r], total);
        }
        /* A 144 Hz display that misses some refreshes: the game speed holds. */
        fe_pacing_init(&p, 144);
        total = 0;
        double clock = 0;
        for (int i = 0; clock < 60; i++) { double dt = (i % 7 == 3 ? 2 : 1) / 144.0; clock += dt; total += pace(&p, dt); }
        CHECK(abs(total - 3606) <= 2, "144 Hz with missed refreshes: %d frames in 60 s", total);
        /* A display that says 60 Hz and refreshes at 144, with the window's
         * own rule: present every pass in lockstep, otherwise after a frame. */
        fe_pacing_init(&p, 60);
        total = 0;
        int later = 0;
        double since = 0;
        for (int i = 0; i < 2160; i++) {
            int n = fe_pacing_frames(&p, 1 / 144.0);
            since += 1 / 144.0;
            if (n || p.mode == FE_PACE_LOCKSTEP) { fe_pacing_presented(&p, since); since = 0; }
            if (i < 1440) total += n; else later += n;
        }
        CHECK(p.mode == FE_PACE_TIMER && total < 630 && later >= 300 && later <= 301,
              "a misreported 144 Hz display paces by time: %d frames in the first 10 s, %d in the next 5", total, later);
        /* VSync ignored by the driver: presents every millisecond. */
        fe_pacing_init(&p, 60);
        total = most = 0;
        for (int i = 0; i < 10000; i++) { int n = pace(&p, 0.001); total += n; if (n > most) most = n; }
        CHECK(p.mode == FE_PACE_TIMER && total >= 600 && total <= 640, "without VSync, time paces frames: %d in 10 s", total);
        fe_pacing_init(&p, 60);
        ok = 1;
        for (int i = 0; i < 600; i++) ok &= pace(&p, i % 25 == 20 ? 0.05 : 1 / 60.0) == 1;
        CHECK(p.mode == FE_PACE_LOCKSTEP && ok, "lockstep again when the host starts over, and hitches do not end it");
        CHECK(pace(&p, 0.5) <= 1, "a stall is not caught up (lockstep)");
        fe_pacing_init(&p, 144);
        CHECK(pace(&p, 0.5) <= 3 && pace(&p, 1 / 144.0) <= 1, "a stall is not caught up (144 Hz)");
        fe_pacing_init(&p, 0);
        CHECK(p.mode == FE_PACE_TIMER && pace(&p, 0.5) <= 3, "a stall is not caught up (no refresh rate)");

        static int16_t in[1600], out[4096];
        for (int i = 0; i < 1600; i++) in[i] = (int16_t)(i * 37 % 20000 - 10000);
        FeResampler rs = {0};
        size_t a1 = fe_resample(&rs, in, 800, 1.0, out, 4096), a2 = fe_resample(&rs, in + 800, 800, 1.0, out + a1, 4096 - a1);
        CHECK(a1 == 800 && a2 == 800 && !memcmp(in, out, sizeof(in)), "the resampler at 1:1 gives its input back");
        memset(&rs, 0, sizeof(rs));
        size_t made = 0;
        for (int i = 0; i < 60; i++) made += fe_resample(&rs, in, 799, 60.0988 / 59.94, out, 4096);
        CHECK(fabs(made - 799 * 60 * 60.0988 / 59.94) <= 1.5, "the resampler stretches by its ratio: %zu samples", made);

        /* The audio queue over a minute of play: the display reports 60 Hz
         * and refreshes at 59.94; the device plays 48 kHz. */
        fe_pacing_init(&p, 60);
        memset(&rs, 0, sizeof(rs));
        double queue = 2400, lo = 1e9, hi = 0, owed = 0;
        const double target = 2400;
        for (int i = 0; i < 59.94 * 60; i++) {
            int n = fe_pacing_frames(&p, 1 / 59.94);
            for (int k = 0; k < n; k++) {
                owed += 48000 / 60.0988;
                int count = (int)owed;
                owed -= count;
                queue += fe_resample(&rs, in, count, fe_pacing_audio_ratio(&p, queue / 48000, target / 48000), out, 4096);
            }
            queue -= 48000 / 59.94;
            if (i > 60) { if (queue < lo) lo = queue; if (queue > hi) hi = queue; }
        }
        CHECK(lo >= target / 2 && hi <= target * 2, "the audio queue holds between %.0f and %.0f samples (target %.0f)", lo, hi, target);
    }

    /* ---- Units: bindings and settings files ---- */
    FeSettings a, b;
    char message[200], path[1200];
    fe_settings_default(&a);
    CHECK(fe_bindings_valid(a.bind), "default bindings are conflict-free");
    CHECK(a.bind[ACT_CONFIRM].key[0] == 8 && a.bind[ACT_CONFIRM].pad == FE_PAD_A, "Confirm is E and south");
    CHECK(a.bind[ACT_BACK].key[0] == 20 && a.bind[ACT_BACK].key[1] == 43 && a.bind[ACT_BACK].pad == FE_PAD_B, "Back is Q, Tab and east");
    CHECK(a.bind[ACT_START].key[0] == 44 && a.bind[ACT_PAUSE].key[0] == 23 && a.bind[ACT_MENU].key[0] == 41, "Space, T, Escape");
    CHECK(a.bind[ACT_MENU].pad == FE_PAD_START && a.bind[ACT_PAUSE].pad == FE_PAD_BACK && a.bind[ACT_LOOK].pad == FE_PAD_Y &&
          a.bind[ACT_ITEMS].pad == FE_PAD_X && a.bind[ACT_SWITCH].pad == FE_PAD_LB && a.bind[ACT_INVITE].pad == FE_PAD_RB,
          "gamepad: Start menu, View pause, Y Look, X Items, LB switch, RB Invite");
    CHECK(a.bind[ACT_SELECT].key[0] == 10 && a.bind[ACT_QUICK_LOAD].key[0] == 60, "keyboard: G is Select, F3 quick load");
    CHECK(a.bind[ACT_UP].key[0] == 82 && a.bind[ACT_UP].key[1] == 26 && a.bind[ACT_UP].pad == FE_PAD_UP, "Up is arrow, W and D-pad");
    CHECK(!fe_key_bindable(41) && !fe_key_bindable(68) && fe_key_bindable(8), "Escape and F11 stay fixed");
    snprintf(path, sizeof(path), "%s/unit.ini", data_dir);
    a.volume = 3; a.labels = 2; a.bind[ACT_LOOK].key[0] = 15; a.bind[ACT_LOOK].pad = FE_PAD_P2;
    CHECK(fe_settings_save(path, &a, error, sizeof(error)), "settings save: %s", error);
    CHECK(fe_settings_load(path, &b, message, sizeof(message)) == 1 && !memcmp(&a, &b, sizeof(a)), "settings round trip");
    FILE *f = sh_fopen(path, "wb");
    fputs("bindings=2\nvolume=99\nkey.look=8\nkey.confirm=8\n", f);
    fclose(f);
    CHECK(fe_settings_load(path, &b, message, sizeof(message)) == -1 && b.volume == 7 && b.bind[ACT_LOOK].key[0] == 9 && message[0],
          "invalid values and conflicting keys reset with a message");
    CHECK(fe_settings_load("missing/nothing.ini", &b, message, sizeof(message)) == 0, "a missing file gives defaults");
    /* A file from before an action existed: the new action yields where its defaults are taken. */
    fe_settings_default(&a);
    a.bind[ACT_ITEMS].key[0] = 225; a.bind[ACT_ITEMS].pad = FE_PAD_RT;
    a.bind[ACT_FAST_FORWARD].key[0] = 0; a.bind[ACT_FAST_FORWARD].pad = -1;
    fe_settings_save(path, &a, error, sizeof(error));
    {
        size_t n; char *old = (char *)read_file(path, &n), *keep = malloc(n + 1), *w = keep;
        old = realloc(old, n + 1); old[n] = 0;
        for (char *line = strtok(old, "\n"); line; line = strtok(NULL, "\n"))
            if (!strstr(line, "fast_forward")) w += sprintf(w, "%s\n", line);
        f = sh_fopen(path, "wb"); fputs(keep, f); fclose(f); free(old); free(keep);
    }
    CHECK(fe_settings_load(path, &b, message, sizeof(message)) == 1 && b.bind[ACT_ITEMS].key[0] == 225 &&
          b.bind[ACT_ITEMS].pad == FE_PAD_RT && !b.bind[ACT_FAST_FORWARD].key[0] && b.bind[ACT_FAST_FORWARD].pad == -1,
          "an older file keeps its bindings; Fast-forward gives way");
    /* A version 1 file: old defaults move to the new ones, a player's own choice stays. */
    {
        FeSettings v1;
        fe_settings_default(&v1);
        memcpy(v1.bind, fe_defaults_v1, sizeof(v1.bind));
        v1.bind[ACT_LOOK].key[0] = 15;   /* L: the player's own */
        fe_settings_save(path, &v1, error, sizeof(error));
        size_t n; char *old = (char *)read_file(path, &n), *keep = malloc(n + 1), *w = keep;
        old = realloc(old, n + 1); old[n] = 0;
        for (char *line = strtok(old, "\n"); line; line = strtok(NULL, "\n"))
            if (strncmp(line, "bindings=", 9)) w += sprintf(w, "%s\n", line);
        f = sh_fopen(path, "wb"); fputs(keep, f); fclose(f); free(old); free(keep);
        fe_settings_load(path, &b, message, sizeof(message));
        CHECK(b.bind[ACT_MENU].pad == FE_PAD_START && b.bind[ACT_LOOK].pad == FE_PAD_Y && b.bind[ACT_LOOK].key[0] == 15 &&
              b.bind[ACT_QUICK_LOAD].key[0] == 60 && fe_bindings_valid(b.bind), "version 1 defaults upgrade, own choices stay");
    }

    /* ---- Boot to the foyer ---- */
    if (!sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    if (miss_path) sh_machine_miss_start();
    char battery_path[1100];
    sh_battery_path(data_dir, battery_path, sizeof(battery_path));
    FeConfig config = {data_dir, "C:/nowhere/SweetHomeLauncher.exe", cart.image, sizeof(cart.image), battery_path, NULL};
    CHECK(fe_init(&config, error, sizeof(error)), "fe_init: %s", error);
    /* The title screen answers only the game's Start; Confirm starts it too. */
    for (unsigned fr = 1; fr <= 355; fr++) sh_machine_frame(opening(fr));
    {
        uint8_t *title; size_t title_len;
        sh_machine_save(&title, &title_len, error, sizeof(error));
        fe_pad_button(FE_PAD_A, 1); host(13); fe_pad_button(FE_PAD_A, 0); host(60);
        CHECK(sh_machine_ram()[0x51] >= 2, "A starts the game from the title (mode %d)", sh_machine_ram()[0x51]);

        /* The title menu (owner request, December 6, 2026): over the waiting
         * title, which keeps running; the game gets no input behind it. */
        sh_machine_restore(title, title_len, error, sizeof(error));
        host(2);
        CHECK(fe_menu_title() && !strcmp(page(), "title") && fe_running(), "the title menu opens over the running title");
        const char *first = fe_title_newest_slot() >= 0 ? "Continue" : "New game";
        CHECK(!strcmp(label(), first), "it opens on %s, got %s", first, label());
        fe_pad_button(FE_PAD_START, 1); host(20); fe_pad_button(FE_PAD_START, 0); host(20);
        CHECK(fe_menu_title() && sh_machine_ram()[0x51] == 1 && sh_machine_ram()[0x52] == 1, "the game waits behind it (Start held)");
        pad(FE_PAD_B);
        CHECK(fe_menu_title(), "Back keeps the title menu");
        CHECK(down_to("Options", 6), "reach Options");
        pad(FE_PAD_A);
        CHECK(!strcmp(page(), "settings") && fe_running(), "Options opens Settings; the title keeps running");
        pad(FE_PAD_B);
        CHECK(!strcmp(page(), "title"), "Back returns to the title menu");
        CHECK(down_to("New game", 6), "reach New game");
        pad(FE_PAD_A);
        CHECK(!fe_menu_open() && !fe_title_game_save(), "New game with no game save starts at once");
        host(60);
        CHECK(sh_machine_ram()[0x50] == 0 && sh_machine_ram()[0x51] >= 2, "New game: the game's own start (mode %d)", sh_machine_ram()[0x51]);

        /* A game save as the game's Save command writes it ($DA9A): the flag
         * $617B, the save area $7100-$7FFF with the signature from the ROM
         * ($05:AB44) and the sum of $7100-$7FFD in $7FFE/$7FFF. */
        sh_machine_restore(title, title_len, error, sizeof(error));
        uint8_t bat[8192];
        sh_machine_battery(bat);
        bat[0x17b] = 1;
        for (int a = 0x100; a < 0x1000; a++) bat[0x1000 + a] = bat[a];
        for (int i = 0; i < 3; i++) bat[0x1ffb + i] = cart.image[16 + 5 * 0x4000 + 0x2b44 + i];
        unsigned sum = 0;
        for (int a = 0x1100; a < 0x1ffe; a++) sum += bat[a];
        bat[0x1ffe] = (uint8_t)sum; bat[0x1fff] = (uint8_t)(sum >> 8);
        for (int a = 0; a < 8192; a++) sh_machine_poke(0x6000 + a, bat[a]);
        uint8_t *saved; size_t saved_len;
        sh_machine_save(&saved, &saved_len, error, sizeof(error));
        host(2);
        CHECK(fe_menu_title() && fe_title_game_save() && !strcmp(label(), "Continue"), "with a game save the menu opens on Continue");
        tick(1000);
        capture_set("title");
        pad(FE_PAD_A);
        host(90);
        CHECK(!fe_menu_open() && sh_machine_ram()[0x50] == 1, "Continue: the game continues its save ($50=%d)", sh_machine_ram()[0x50]);

        sh_machine_restore(saved, saved_len, error, sizeof(error));
        host(2);
        CHECK(down_to("New game", 6), "reach New game");
        pad(FE_PAD_A);
        CHECK(fe_menu_focus() == 100, "New game over a save asks first, focus on Cancel");
        pad(FE_PAD_B);
        CHECK(fe_menu_title() && fe_title_game_save(), "Cancel keeps the save");
        pad(FE_PAD_A); pad(FE_PAD_RIGHT); pad(FE_PAD_A);
        CHECK(!fe_menu_open(), "New game confirmed");
        host(200);
        sh_machine_battery(bat);
        CHECK(sh_machine_ram()[0x50] == 0 && sh_machine_ram()[0x51] >= 2 && !bat[0x17b] && !bat[0x117b],
              "New game: the game's name entry, its save replaced (mode %d)", sh_machine_ram()[0x51]);

        /* Off: the plain title, where Confirm starts the game. */
        sh_machine_restore(title, title_len, error, sizeof(error));
        fe.s.title_menu = 0;
        host(5);
        CHECK(!fe_menu_open(), "Title menu off: the plain title");
        fe.s.title_menu = 1;
        sh_machine_restore(title, title_len, error, sizeof(error));
        free(saved);
        free(title);
        fe_menu_hide();
    }
    int prologue_items = 0;
    for (unsigned fr = 356; fr <= 6590; fr++) {
        sh_machine_frame(opening(fr));
        if (sh_machine_ram()[0x50] == 0 && fe_inventory_state() != 0) prologue_items++;
    }
    /* The prologue runs mode 4 too, with $53 = 1 as one of its own steps. */
    CHECK(!prologue_items, "the item panel stays shut through the prologue (%d frames)", prologue_items);
    {
        uint8_t bat[8192], text[64] = {0};
        char name[32];
        int len = 0;
        sh_machine_battery(bat);
        while (len < 6 && bat[0x128 + 2 * 6 + len] != 0xff) { text[len] = bat[0x128 + 2 * 6 + len]; len++; }
        fe_tiles_text(text, len, name, sizeof(name));
        if (route_siege()) CHECK(!strcmp(name, "Taguchi"), "TheSiege's two-tile \"chi\": the third name reads %s", name);
    }

    uint8_t *foyer;
    size_t foyer_len;
    sh_machine_save(&foyer, &foyer_len, error, sizeof(error));
    uint64_t h0 = hash();

    /* ---- Gamepad only: open, every row, every value, back to Resume ---- */
    fe_pad_connected(1, FE_FAMILY_XBOX);
    tick(16);
    CHECK(fe_running(), "the game runs before the menu");
    pad(FE_PAD_START);
    CHECK(fe_menu_open() && !strcmp(page(), "pause") && !strcmp(label(), "Resume"), "Start opens the pause list on Resume");
    CHECK(host(120) == 0 && hash() == h0, "no frame runs while the menu is open");
    static const char *const pause_rows[] = {"Resume", "Save state", "Load state", "Settings", "Controls", "Reset", "Quit to launcher"};
    for (int i = 0; i < 7; i++) { CHECK(!strcmp(label(), pause_rows[i]), "pause row %d is %s, got %s", i, pause_rows[i], label()); pad(FE_PAD_DOWN); }
    CHECK(!strcmp(label(), "Resume"), "focus wraps to Resume");
    pad(FE_PAD_UP);
    CHECK(!strcmp(label(), "Quit to launcher"), "focus wraps upward");
    tick(200);
    capture_set("pause");

    /* Settings: every tab, every row, every value. */
    CHECK(down_to("Settings", 8), "reach Settings");
    pad(FE_PAD_A);
    CHECK(!strcmp(page(), "settings") && fe_menu_tab() == 0, "Settings opens on Display");
    static const struct { int tab; const char *label, *key; int count; } rows[] = {
        {0, "Preset", "preset", 2}, {0, "Aspect ratio", "aspect", 3}, {0, "Window", "fullscreen", 2}, {0, "VSync", "vsync", 2},
        {0, "Lighting", "lighting", 2}, {0, "CRT", "crt", 2}, {0, "Party panels", "party_panels", 2}, {0, "Map panel", "map_panel", 2},
        {0, "Tool icons", "tool_icons", 2},
        {1, "Volume", "volume", 11}, {1, "Mute", "mute", 2}, {1, "Music under effects", "layered_sound", 2}, {1, "Menu sounds", "ui_sounds", 2},
        {2, "Button labels", "labels", 4}, {3, "Text speed", "fast_text", 2}, {3, "Pause unfocused", "focus_pause", 2},
        {3, "Room hints", "room_hints", 2}, {3, "Fast-forward", "ff_toggle", 2}, {3, "Forward speed", "ff_speed", 4}, {3, "Cheats", "cheats_menu", 2},
        {4, "Button prompts", "prompts", 2}, {4, "Control hints", "control_hints", 2}, {4, "UI scale", "ui_large", 2}, {4, "Font", "font", 3},
    };
    static const char *const tab_captures[5] = {"settings-display", "settings-audio", "settings-controls", "settings-gameplay", "settings-access"};
    for (int t = 0; t < 5; t++) {
        CHECK(fe_menu_tab() == t, "tab %d", t);
        tick(200);
        capture_set(tab_captures[t]);
        for (unsigned r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
            if (rows[r].tab != t) continue;
            CHECK(down_to(rows[r].label, 10), "reach %s", rows[r].label);
            for (int step = 0; step < rows[r].count; step++) {   /* every value */
                int before = fe_setting(rows[r].key);
                /* Choices wrap, so Right visits every value; the slider stops at its ends. */
                int dir = FE_PAD_RIGHT;
                if (rows[r].count == 11 && (step >= 5 || before == 10)) dir = FE_PAD_LEFT;
                pad(dir);
                CHECK(fe_setting(rows[r].key) != before, "%s changes with %s", rows[r].label, dir == FE_PAD_LEFT ? "Left" : "Right");
            }
            int fallback = -1;
            for (int i = 0; i < fe_setting_field_count; i++) if (!strcmp(fe_setting_fields[i].key, rows[r].key)) fallback = fe_setting_fields[i].fallback;
            if (fallback < 0) {   /* Preset and Aspect ratio stand for other settings */
                fe_settings_default(&fe.s);
                fe_settings_changed();
                continue;
            }
            pad(FE_PAD_Y);
            CHECK(fe_setting(rows[r].key) == fallback, "%s resets to its default with Y", rows[r].label);
        }
        pad(FE_PAD_RB);
    }
    CHECK(fe_menu_tab() == 0, "RB wraps to Display");
    pad(FE_PAD_LB);
    CHECK(fe_menu_tab() == 4, "LB wraps to Accessibility");
    CHECK(hash() == h0 && host(30) == 0, "settings never touched the game");

    /* Remapping, swaps, the menu-button guard, timeout and reset. */
    pad(FE_PAD_LB); pad(FE_PAD_LB);
    CHECK(fe_menu_tab() == 2 && down_to("Remap controls", 4), "reach Remap controls");
    pad(FE_PAD_A);
    CHECK(!strcmp(page(), "remap") && !strcmp(label(), "Reset all"), "Remap opens on Reset all");
    tick(200);
    capture_set("remap");
    CHECK(down_to("Look", 30), "reach Look");
    pad(FE_PAD_A);
    CHECK(!strcmp(label(), "capture"), "Confirm starts capture");
    tick(200);
    capture_set("capture");
    pad(FE_PAD_X);
    CHECK(fe_menu_focus() == 100, "a conflict asks to swap, focus on Cancel");
    capture_set("confirm-swap");
    pad(FE_PAD_A);
    CHECK(fe_binding("look", 1, 0) == FE_PAD_Y && fe_binding("items", 1, 0) == FE_PAD_X, "Cancel keeps both bindings");
    pad(FE_PAD_A); pad(FE_PAD_X); pad(FE_PAD_RIGHT); pad(FE_PAD_A);
    CHECK(fe_binding("look", 1, 0) == FE_PAD_X && fe_binding("items", 1, 0) == FE_PAD_Y, "Swap exchanges the buttons");
    pad(FE_PAD_Y);
    CHECK(fe_binding("look", 1, 0) == FE_PAD_Y && fe_binding("items", 1, 0) == FE_PAD_X, "Y restores Look and Items");
    pad(FE_PAD_A);
    tick(5100);
    CHECK(!strcmp(label(), "Look") && strstr(fe_last_notice(), "Timed out"), "capture times out visibly");
    CHECK(down_to("Quick save", 30), "reach Quick save");
    pad(FE_PAD_A); pad(FE_PAD_START); pad(FE_PAD_RIGHT); pad(FE_PAD_A);
    CHECK(fe_binding("menu", 1, 0) == FE_PAD_START && fe_binding("quick_save", 1, 0) == -1 && strstr(fe_last_notice(), "button for Menu"),
          "a swap that would strand the menu is refused");
    /* A bad remap: Confirm and Back moved to the back paddles. A and B still drive the menu. */
    CHECK(down_to("Confirm", 30), "reach Confirm");
    pad(FE_PAD_A); pad(FE_PAD_P3);
    CHECK(fe_binding("confirm", 1, 0) == FE_PAD_P3, "Confirm moved to a back paddle");
    pad(FE_PAD_DOWN);
    pad(FE_PAD_A); pad(FE_PAD_P4);
    CHECK(fe_binding("back", 1, 0) == FE_PAD_P4, "Back moved to another paddle");
    for (int i = 0; i < 40 && strcmp(label(), "Reset all"); i++) pad(FE_PAD_UP);
    CHECK(!strcmp(label(), "Reset all"), "reset stays reachable");
    pad(FE_PAD_A);
    CHECK(fe_menu_focus() == 100, "reset asks first");
    pad(FE_PAD_RIGHT); pad(FE_PAD_A);
    CHECK(fe_binding("confirm", 1, 0) == FE_PAD_A && fe_binding("back", 1, 0) == FE_PAD_B, "Reset all restores defaults");
    pad(FE_PAD_B);
    CHECK(!strcmp(page(), "settings") && fe_menu_tab() == 2 && !strcmp(label(), "Remap controls"), "Back returns to the same row");
    CHECK(down_to("Reset controls", 4), "reach Reset controls");
    pad(FE_PAD_A);
    CHECK(fe_menu_focus() == 100, "Reset controls asks first");
    pad(FE_PAD_A);
    CHECK(fe_menu_focus() != 100, "Cancel closes the question");
    pad(FE_PAD_B);
    CHECK(!strcmp(page(), "pause") && !strcmp(label(), "Settings"), "Back returns to Settings in the pause list");

    /* Controls legend. */
    pad(FE_PAD_DOWN);
    pad(FE_PAD_A);
    CHECK(!strcmp(page(), "legend") && !strcmp(label(), "Confirm"), "Controls lists actions");
    tick(200);
    capture_set("legend");
    CHECK(down_to("Character 5", 30), "the legend scrolls to its end");
    pad(FE_PAD_DOWN);
    CHECK(!strcmp(label(), "Confirm"), "the legend wraps");
    pad(FE_PAD_B);

    /* Save and load slots. */
    for (int i = 0; i < 8 && strcmp(label(), "Save state"); i++) pad(FE_PAD_UP);
    pad(FE_PAD_A);
    CHECK(!strcmp(page(), "save") && !strcmp(label(), "Quick"), "Save state opens on the quick slot");
    pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "Saved to Quick") != NULL, "an empty slot saves directly: %s", fe_last_notice());
    pad(FE_PAD_DOWN);
    pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "Saved to Slot 1") != NULL, "Slot 1 saved");
    pad(FE_PAD_A);
    CHECK(fe_menu_focus() == 100, "overwriting asks first, focus on Cancel");
    capture_set("confirm-overwrite");
    pad(FE_PAD_RIGHT); pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "Saved to Slot 1") != NULL && fe_menu_focus() != 100, "Overwrite saves again");
    tick(3000);
    capture_set("save");
    CHECK(hash() == h0, "saving never touched the game");
    pad(FE_PAD_B);
    pad(FE_PAD_DOWN);
    pad(FE_PAD_A);
    CHECK(!strcmp(page(), "load") && !strcmp(label(), "Quick"), "Load lists the used slots");
    tick(3000);
    capture_set("load");
    pad(FE_PAD_DOWN);
    CHECK(!strcmp(label(), "Slot 1"), "Slot 1 is listed");
    pad(FE_PAD_B);

    /* Quit asks first; Cancel keeps the game. */
    CHECK(down_to("Quit to launcher", 8), "reach Quit");
    pad(FE_PAD_A);
    CHECK(fe_menu_focus() == 100, "Quit asks first, focus on Cancel");
    capture_set("confirm-quit");
    pad(FE_PAD_A);
    CHECK(fe_menu_open() && !(fe_take_requests() & (FE_REQ_QUIT | FE_REQ_LAUNCHER)), "Cancel keeps playing");
    pad(FE_PAD_A); pad(FE_PAD_LEFT); pad(FE_PAD_A);
    CHECK(fe_take_requests() & FE_REQ_LAUNCHER, "Quit asks the host to start the launcher");

    /* Reset (the game's Save ends with "Hold RESET"): back to the title with
     * the battery-backed RAM kept, and the title menu. */
    {
        uint8_t before_bat[8192], after_bat[8192];
        sh_machine_battery(before_bat);
        CHECK(down_to("Reset", 8), "reach Reset");
        pad(FE_PAD_A);
        CHECK(fe_menu_focus() == 100, "Reset asks first, focus on Cancel");
        pad(FE_PAD_RIGHT); pad(FE_PAD_A);
        CHECK(!fe_menu_open(), "Reset closes the menu");
        sh_machine_battery(after_bat);
        CHECK(!memcmp(before_bat, after_bat, sizeof(before_bat)), "Reset keeps the battery RAM");
        host(400);
        CHECK(fe_menu_title() && sh_machine_ram()[0x50] == 0 && sh_machine_ram()[0x51] == 1, "Reset reaches the title and its menu");
        char quick_msg[160];
        CHECK(fe_slot_load(0, quick_msg, sizeof(quick_msg)) && !fe_menu_open(), "a quick load at the title closes the title menu: %s", quick_msg);
        fe_menu_hide();
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        pad(FE_PAD_START);
    }

    /* Back to Resume, and the game continues from where it stopped. */
    for (int i = 0; i < 8 && strcmp(label(), "Resume"); i++) pad(FE_PAD_DOWN);
    fe_pad_button(FE_PAD_A, 1); tick(16);
    CHECK(!fe_menu_open() && fe_running(), "Resume closes the menu");
    CHECK(hash() == h0, "the whole gamepad session left the game unchanged");
    host(3);
    fe_pad_button(FE_PAD_A, 0); tick(16);
    uint64_t after_resume = hash();
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    for (int i = 0; i < 3; i++) sh_machine_frame(0);
    CHECK(hash() == after_resume, "the A that closed the menu never reached the game");

    /* ---- Frame timing: menu, focus loss, resize and settings mid-game ---- */
    uint64_t reference[300];
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    for (int i = 0; i < 300; i++) { sh_machine_frame(i % 50 < 10 ? 1 : 0); reference[i] = hash(); }
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    int same = 1;
    for (int i = 0; i < 300; i++) {
        if (i == 60) { pad(FE_PAD_START); pad(FE_PAD_DOWN); host(40); pad(FE_PAD_START); }
        if (i == 120) { fe_focus(0); CHECK(fe_menu_open(), "focus loss opens the menu"); host(20); fe_focus(1); key(41); }
        if (i == 180) { uint32_t *px = malloc(1680 * 720 * 4); fe_compose(1680, 720, px); fe_compose(333, 251, px); free(px); }
        if (i == 230) { fe_key(225, 1, 0); CHECK(fe_speed() == 4, "Shift held: fast-forward at 4x"); }
        if (i == 240) {
            fe_key(225, 0, 0); CHECK(fe_speed() == 1, "release: normal speed");
            fe_pad_axis(5, 30000); CHECK(fe_speed() == 4, "RT held: fast-forward");
            pad(FE_PAD_START); CHECK(fe_speed() == 1, "no fast-forward with the menu open"); pad(FE_PAD_START);
            fe_pad_axis(5, 0); CHECK(fe_speed() == 1, "RT released");
            fe.s.ff_toggle = 1; fe.s.ff_speed = 3;
            key(225); CHECK(fe_speed() == 8, "toggle mode: one press turns it on at 8x");
            key(225); CHECK(fe_speed() == 1, "a second press turns it off");
            fe.s.ff_toggle = 0; fe.s.ff_speed = 2;
        }
        if (i == 200) { key(23); CHECK(fe_paused() && fe_map_open() && host(30) == 0, "the map (View, T) stops frames"); tick(200); key(23); }
        if (i % 50 < 10) fe_key(7, 1, 0); else fe_key(7, 0, 0);   /* D held: Right */
        CHECK(fe_running(), "running at frame %d", i);
        fe_frame();
        const int16_t *s;
        fe_audio(&s);
        if (hash() != reference[i]) same = 0;
    }
    fe_key(7, 0, 0);
    CHECK(same, "frames with the menu, focus loss, resize and pause in between match an uninterrupted run");

    /* ---- Keyboard ---- */
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    key(41);
    CHECK(fe_menu_open() && !fe_last_device_is_pad(), "Escape opens the menu");
    key(81); key(81); key(81);
    CHECK(!strcmp(label(), "Settings"), "arrows move");
    key(8);
    CHECK(!strcmp(page(), "settings"), "E confirms");
    int t0 = fe_menu_tab();
    key(6); key(6);
    CHECK(fe_menu_tab() == (t0 + 2) % 5, "C moves to the next tab");
    key(29);
    CHECK(fe_menu_tab() == (t0 + 1) % 5, "Z moves to the previous tab");
    for (int i = 0; i < 5 && fe_menu_tab() != 2; i++) key(6);
    CHECK(key_down_to("Remap controls", 4), "reach Remap controls by keyboard");
    key(40);
    CHECK(!strcmp(page(), "remap"), "Enter confirms");
    CHECK(key_down_to("Confirm", 30), "reach Confirm");
    key(40); key(14);   /* K */
    CHECK(fe_binding("confirm", 0, 0) == 14, "Confirm is K");
    key(40); key(41);
    CHECK(!strcmp(label(), "Confirm") && strstr(fe_last_notice(), "cancelled"), "Escape cancels a capture");
    key(8);   /* E no longer confirms; Enter still does */
    CHECK(!strcmp(label(), "Confirm"), "E is unbound now");
    key(21);
    CHECK(fe_binding("confirm", 0, 0) == 8, "R restores Confirm to E");
    key(20);
    CHECK(!strcmp(page(), "settings"), "Q goes back");
    key(68);
    CHECK(fe_setting("fullscreen") == 1, "F11 toggles fullscreen");
    key(68);
    key(41);
    CHECK(!fe_menu_open(), "Escape closes the menu");
    CHECK(hash() == h0, "the keyboard session left the game unchanged");

    /* ---- Prompts ---- */
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    fe_picture();
    int px, py, pw, ph;
    CHECK(!fe_prompt_rect(&px, &py, &pw, &ph), "no prompt in the field");
    for (unsigned fr = 6591; fr <= 6775; fr++) sh_machine_frame(opening(fr));
    key(19);   /* P: unbound, marks the keyboard as the last device */
    fe_picture();
    CHECK(fe_prompt_rect(&px, &py, &pw, &ph) && px == 239 && py == 29, "command prompt beside Party (%d,%d)", px, py);
    CHECK(prompt_matches(0, 8, 0), "keyboard prompt shows E");
    capture("prompt-command-keyboard", 960, 720);
    for (unsigned fr = 6776; fr <= 6830; fr++) sh_machine_frame(opening(fr));
    fe_picture();
    CHECK(fe_prompt_rect(&px, &py, &pw, &ph) && py == 45, "the prompt follows the selected row (%d)", py);
    pad(FE_PAD_P1);   /* unbound: marks the gamepad */
    static const char *const fams[3] = {"xbox", "playstation", "switch"};
    for (int fam = 0; fam < 3; fam++) {
        fe.s.labels = fam + 1;
        fe_picture();
        CHECK(prompt_matches(1, FE_PAD_A, fam), "gamepad prompt for %s", fams[fam]);
        char name[64];
        snprintf(name, sizeof(name), "prompt-command-%s", fams[fam]);
        capture(name, 960, 720);
    }
    fe.s.labels = 0;
    fe.s.ui_large = 1;
    fe_picture();
    CHECK(fe_prompt_rect(&px, &py, &pw, &ph) && ph == 28, "large UI doubles the prompt");
    capture("prompt-command-large", 960, 720);
    fe.s.ui_large = 0;
    fe.s.prompts = 0;
    fe_picture();
    CHECK(!fe_prompt_rect(&px, &py, &pw, &ph), "prompts can be turned off");
    fe.s.prompts = 1;
    /* Rebind Confirm to X: the prompt shows X, and X is what works. */
    uint8_t *command;
    size_t command_len;
    sh_machine_save(&command, &command_len, error, sizeof(error));
    pad(FE_PAD_START); pad(FE_PAD_DOWN); pad(FE_PAD_DOWN); pad(FE_PAD_DOWN); pad(FE_PAD_A);
    pad_tab(2);
    down_to("Remap controls", 4); pad(FE_PAD_A);
    down_to("Confirm", 30); pad(FE_PAD_A); pad(FE_PAD_X); pad(FE_PAD_RIGHT); pad(FE_PAD_A);
    CHECK(fe_binding("confirm", 1, 0) == FE_PAD_X, "Confirm is X (Items takes A)");
    pad(FE_PAD_START);
    fe_picture();
    CHECK(prompt_matches(1, FE_PAD_X, 0), "the prompt shows the new binding");
    uint8_t window_before = sh_machine_ram()[0x88];
    fe_pad_button(FE_PAD_X, 1); host(20); fe_pad_button(FE_PAD_X, 0); host(30);
    CHECK(sh_machine_ram()[0x88] != window_before || sh_machine_ram()[0x51] != 4 || sh_machine_ram()[0xc8],
          "X runs the command");
    sh_machine_restore(command, command_len, error, sizeof(error));
    fe_pad_button(FE_PAD_A, 1); host(20); fe_pad_button(FE_PAD_A, 0); host(30);
    CHECK(sh_machine_ram()[0x88] == window_before, "A no longer confirms");
    free(command);
    fe_default_bindings(fe.s.bind);
    fe_settings_changed();
    /* Dialogue waiting for input: Look from the foyer. */
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    for (unsigned fr = 6591; fr <= 6720; fr++) sh_machine_frame(opening(fr));
    key(9);   /* F: Look */
    int seen = 0, printing_clear = 1, printing_shot = 0;
    for (int i = 0; i < 600 && !seen; i++) {
        fe_frame();
        const int16_t *s;
        fe_audio(&s);
        fe_picture();
        const uint8_t *r = sh_machine_ram();
        if (fe_prompt_rect(&px, &py, &pw, &ph) && py > 150) seen = 1;
        else if (r[0xc8] && r[0xc9] == 2 && !printing_shot++) capture("prompt-dialogue-printing", 960, 720);
        if (r[0xc8] && r[0xc9] == 2 && fe_prompt_rect(&px, &py, &pw, &ph)) printing_clear = 0;
    }
    CHECK(seen && py == 214 && px + pw == 196, "dialogue prompt at the box's footer (%d,%d %d)", px, py, pw);
    CHECK(printing_clear, "no prompt while text prints");
    capture("prompt-dialogue-waiting", 960, 720);

    /* ---- Font: the game's text redrawn in our fonts, presentation only ---- */
    {
        uint64_t hash = sh_machine_memory_hash();
        int saved_font = fe.s.font, saved_icons = fe.s.tool_icons, saved_prompts = fe.s.prompts;
        int diff[3] = {0}, elsewhere = 0;
        fe.s.tool_icons = fe.s.prompts = 0;
        for (int style = 0; style < 3; style++) {
            fe.s.font = style;
            const uint32_t *pic = fe_picture();
            const uint32_t *machine = fe.s.steady_sprites ? sh_machine_field_argb() : sh_machine_argb();
            for (int i = 0; i < 256 * 240; i++)
                if (pic[i] != machine[i]) { diff[style]++; if (i / 256 < 140) elsewhere++; }
            capture(style == 0 ? "font-original" : style == 1 ? "font-clear" : "font-thin", 960, 720);
        }
        fe.s.font = saved_font; fe.s.tool_icons = saved_icons; fe.s.prompts = saved_prompts;
        CHECK(!diff[0], "Original font leaves the picture as the machine drew it (%d px differ)", diff[0]);
        CHECK(diff[1] > 0 && diff[2] > 0 && diff[1] != diff[2], "Clear and Thin redraw the dialogue (%d, %d px)", diff[1], diff[2]);
        CHECK(!elsewhere, "only the dialogue box's text changes (%d px above it)", elsewhere);
        CHECK(sh_machine_memory_hash() == hash, "the font setting never changes machine state");
        CHECK(fe_setting("font") == 1, "Clear is the default font");
    }

    /* ---- Next character: tap, hold for the wheel ---- */
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    fe_settings_default(&fe.s);
    unsigned first = sh_active_actor();
    fe_pad_button(FE_PAD_LB, 1); tick(100); fe_pad_button(FE_PAD_LB, 0); tick(16);
    CHECK(!fe_wheel_open(), "a tap does not open the wheel");
    host(90);
    CHECK(sh_active_actor() != first, "a tap of LB switches to the next character");
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    fe_pad_button(FE_PAD_LB, 1); tick(150); tick(200);
    CHECK(fe_wheel_open() && !fe_running() && fe_wheel_selection() == (int)first, "holding LB opens the wheel on the active character and pauses");
    capture("wheel-16x9", 1280, 720);
    uint64_t at_wheel = hash();
    fe_pad_axis(0, 0); fe_pad_axis(1, 30000);   /* stick down: the seats at the bottom */
    int picked = fe_wheel_selection();
    CHECK(picked == 2 || picked == 3, "the stick points at a seat (%d)", picked);
    fe_pad_axis(1, 0);
    CHECK(host(30) == 0 && hash() == at_wheel, "no frame runs while the wheel is open");
    fe_pad_button(FE_PAD_LB, 0); tick(16);
    host(120);
    CHECK(!fe_wheel_open() && (int)sh_active_actor() == picked, "releasing LB takes the chosen character");
    sh_machine_restore(foyer, foyer_len, error, sizeof(error));
    fe_key(27, 1, 0); tick(400);   /* X held */
    CHECK(fe_wheel_open(), "holding X opens the wheel");
    key(32);   /* 3: Taro */
    CHECK(fe_wheel_selection() == 2, "a digit picks a seat");
    fe_key(20, 1, 0); fe_key(20, 0, 0);   /* Q cancels */
    fe_key(27, 0, 0); tick(16);
    host(60);
    CHECK(!fe_wheel_open() && sh_active_actor() == first, "Back cancels the wheel; the release does nothing");

    /* ---- The explored-rooms map (docs/map.md) ---- */
    {
        char why[200];
        CHECK(fe_map_check_layout(why, sizeof(why)) == 77, "layout: every room with doors placed once, every door on its outline: %s", why);
        CHECK(!fe_map_room_placed(0x36) && fe_map_room_placed(0x00) && fe_map_room_placed(0x55), "room $36 has no door to it and is not placed");
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        fe_settings_default(&fe.s);
        uint8_t cart0[8192];
        sh_machine_battery(cart0);
        /* Door states come from the ROM's tiles and the game's switch flags (symbols/rooms.md). */
        CHECK(fe_map_door(0x00, 3) == 1 && fe_map_door(0x00, 0) == 1, "room $00: stairs and a plain door are open");
        int locked = fe_map_door(0x00, 1);
        CHECK(locked == 2 || (cart0[0x2ed] & 0x40), "room $00 door 1 is locked until flag $62ED.6 is set (%d)", locked);
        sh_machine_poke(0x62ed, (uint8_t)(cart0[0x2ed] | 0x40));
        CHECK(fe_map_door(0x00, 1) == 1, "setting its flag unlocks it");
        sh_machine_poke(0x62c7, (uint8_t)(cart0[0x2c7] | 0x80));
        CHECK(fe_map_door(0x3d, 3) == 0, "a door whose alternate tile is a wall stops being a door");
        CHECK(fe_map_door(0x05, 1) == 0 && fe_map_door(0x00, 99) == -1, "a wall tile in the door list is no door; no such door");
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));

        /* Teammates where they stand: the live object table in the room on
         * screen, the game's position record ($69CA...) elsewhere, so a group
         * left by a door shows by that door, not in the middle of the room. */
        {
            const uint8_t *r = sh_machine_ram();
            int room, x, y, here = r[0x4b], ok = 1;
            for (int id = 0; id < 5; id++)
                if (cart0[0x1fd + id] == here && r[0x400 + id] && !(r[0x400 + id] & 0x80))
                    ok &= fe_map_member_position(id, &room, &x, &y) == 1 && room == here
                          && x == (r[0x451 + id] << 8 | r[0x46c + id]) && y == (r[0x4a2 + id] << 8 | r[0x4bd + id]);
            CHECK(ok, "in the room on screen, the live positions");
            sh_machine_poke(0x6201, 0x20);   /* Emi in the east corridor, by its west door (80,128) */
            sh_machine_poke(0x69ce, 0); sh_machine_poke(0x6a3c, 80); sh_machine_poke(0x6aaa, 0); sh_machine_poke(0x6b18, 112);
            CHECK(fe_map_member_position(4, &room, &x, &y) == 1 && room == 0x20 && x == 80 && y == 112,
                  "in another room, the game's position record (%02X %d,%d)", room, x, y);
            sh_machine_poke(0x6b18, 0xf0);
            CHECK(fe_map_member_position(4, &room, &x, &y) == 0, "a position outside the room is only a guess");
            sh_machine_poke(0x6194 + 4, 0xff); sh_machine_poke(0x6199 + 4, 0xff);
            CHECK(fe_map_member_position(4, &room, &x, &y) == -1, "no marker for the dead");
        }
        /* The Wide panel: a room that fits is centred; a larger one follows
         * the active character and stops at the explored floor's edges (owner report,
         * December 5, 2026). A 6 px area makes the foyer "larger". */
        {
            int here = sh_machine_ram()[0x4b], rx, ry, ax, ay, cx, cy, ex, ey;
            int fits = fe_map_panel_center(here, 0, 0, 4000, 4000, &rx, &ry) && fe_map_panel_center(here, 900, -900, 4000, 4000, &ax, &ay);
            CHECK(fits && rx == ax && ry == ay, "a room that fits the panel stays centred (%d,%d)", rx, ry);
            fe_map_panel_center(here, rx + 5, ry - 3, 6, 6, &cx, &cy);
            CHECK(cx == rx + 5 && cy == ry - 3, "a larger room follows the character (%d,%d)", cx, cy);
            fe_map_panel_center(here, -2000, -2000, 6, 6, &cx, &cy);
            fe_map_panel_center(here, -4000, -4000, 6, 6, &ex, &ey);
            CHECK(cx > -2000 && cx < rx && cy > -2000 && cy < ry && cx == ex && cy == ey, "and stops at the floor's edge (%d,%d)", cx, cy);
            int fx, fy;
            fe_map_panel_center(here, 4000, 4000, 6, 6, &ex, &ey);
            fe_map_panel_center(here, 8000, 8000, 6, 6, &fx, &fy);
            CHECK(ex > rx && ey > ry && ex < 4000 && ey < 4000 && ex == fx && ey == fy, "on every side (%d,%d)", ex, ey);
        }
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));

        /* Visited: the room the player is in, once frames run through the front end. */
        int foyer_room = sh_machine_ram()[0x4b];
        fe_map_record_set((const uint8_t[FE_MAP_RECORD]){0});
        CHECK(!fe_map_visited(foyer_room), "an empty record");
        host(2);
        CHECK(fe_map_visited(foyer_room) && fe_map_room_placed(foyer_room), "the foyer (room %02X) is visited after a frame", foyer_room);
        uint64_t at_map = hash();

        /* The game's save: $6100-$6FFF copied to $7100-$7FFF. */
        uint8_t cart[8192];
        sh_machine_battery(cart);
        for (int a = 0x100; a < 0x1000; a++) sh_machine_poke(0x7000 + a, cart[a]);
        host(1);
        CHECK(fe_map_saved(foyer_room), "a game save keeps the record as saved");
        /* Rooms visited after the save, then Continue: back to the saved record. */
        uint8_t rec[FE_MAP_RECORD];
        fe_map_record_get(rec);
        rec[0x22 >> 3] |= 1u << (0x22 & 7);
        fe_map_record_set(rec);
        CHECK(fe_map_visited(0x22) && !fe_map_saved(0x22), "a room seen after the save");
        sh_machine_battery(cart);
        sh_machine_poke(0x61fd, 0x10); sh_machine_poke(0x61fe, 0x10);   /* the working state moves on */
        host(1);
        CHECK(fe_map_visited(0x22), "ordinary play is no load");
        for (int a = 0x100; a < 0x1000; a++) sh_machine_poke(0x6000 + a, cart[0x1000 + a]);
        host(1);
        CHECK(!fe_map_visited(0x22) && fe_map_visited(foyer_room), "Continue returns the record to the save's");
        /* A new game rewrites the save and loads it in the same frame: everything is forgotten. */
        sh_machine_battery(cart);
        for (int a = 0x1fd; a <= 0x201; a++) cart[0x1000 + a] = 0x00;   /* a start in another room */
        for (int a = 0x100; a < 0x1000; a++) { sh_machine_poke(0x7000 + a, cart[0x1000 + a]); sh_machine_poke(0x6000 + a, cart[0x1000 + a]); }
        host(1);
        CHECK(!fe_map_saved(foyer_room) && !fe_map_visited(foyer_room), "a new game clears the record");
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        fe_map_record_set((const uint8_t[FE_MAP_RECORD]){0});
        host(1);

        /* The screen: View (T) opens it over the frozen game, in place of pause. */
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        at_map = hash();
        key(23);
        CHECK(fe_map_open() && fe_paused() && !fe_running() && host(30) == 0 && hash() == at_map, "T opens the map; no frame runs");
        CHECK(fe_map_page() == 0 && !strcmp(fe_map_page_name(), "1st Floor"), "it opens on the current floor (%s)", fe_map_page_name());
        tick(200);
        capture("map-16x9-keyboard", 1280, 720);
        fe.last_pad = 1;   /* gamepad glyphs from here */
        for (int s = 0; s < 3; s++) {
            char name[64];
            snprintf(name, sizeof(name), "map-%s", sizes[s].name);
            capture(name, sizes[s].w, sizes[s].h);
        }
        fe.s.labels = 2; capture("map-16x9-playstation", 1280, 720); fe.s.labels = 0;
        pad(FE_PAD_RB);
        CHECK(fe_map_page() == 0, "one explored floor: RB stays");
        key(23);
        CHECK(!fe_map_open() && fe_running(), "T closes it");
        pad(FE_PAD_BACK);
        CHECK(fe_map_open(), "View opens it");
        pad(FE_PAD_B);
        CHECK(!fe_map_open(), "B closes it");
        pad(FE_PAD_BACK); pad(FE_PAD_START);
        CHECK(!fe_map_open() && fe_menu_open(), "Start on the map opens the menu");
        pad(FE_PAD_START);
        key(23); key(41);
        CHECK(!fe_map_open() && fe_menu_open(), "Escape on the map opens the menu");
        key(41);
        CHECK(hash() == at_map && host(1) == 1, "the map changed nothing");

        /* Two floors: page switching and the order of pages. */
        fe_map_record_get(rec);
        rec[0x09 >> 3] |= 1u << (0x09 & 7);   /* a 2nd Floor room */
        fe_map_record_set(rec);
        pad(FE_PAD_BACK);
        pad(FE_PAD_RB);
        CHECK(fe_map_page() == 1 && !strcmp(fe_map_page_name(), "2nd Floor"), "RB: the next explored floor (%s)", fe_map_page_name());
        capture("map-second-floor-16x9", 1280, 720);
        pad(FE_PAD_RB);
        CHECK(fe_map_page() == 0, "and around again");
        key(6); key(29);
        CHECK(fe_map_page() == 0, "C and Z switch floors on the keyboard");
        pad(FE_PAD_B);

        /* Slots carry the record; a slot from before the map starts from the characters' rooms. */
        CHECK(fe_slot_save(3, message, sizeof(message)), "save slot 3: %s", message);
        fe_map_record_set((const uint8_t[FE_MAP_RECORD]){0});
        CHECK(fe_slot_load(3, message, sizeof(message)) && fe_map_visited(0x09) && fe_map_visited(foyer_room), "slot 3 brings its record back");
        snprintf(path, sizeof(path), "%s/states/slot3.meta", data_dir);
        {
            size_t n;
            uint8_t *meta = read_file(path, &n);
            CHECK(meta && n == 8 + 8 + 1 + 1 + 8 + 64 * 60 * 4 + FE_MAP_RECORD && !memcmp(meta, "SHMETA2", 8), "slot metadata version 2");
            if (meta) {
                memcpy(meta, "SHMETA1", 8);
                f = sh_fopen(path, "wb"); fwrite(meta, 1, n - FE_MAP_RECORD, f); fclose(f);
                free(meta);
            }
        }
        fe_slots_refresh();
        CHECK(fe_slot_info(3)->used && strcmp(fe_slot_info(3)->date, "Saved"), "an older slot keeps its preview");
        CHECK(fe_slot_load(3, message, sizeof(message)) && fe_map_visited(foyer_room) && !fe_map_visited(0x09),
              "an older slot starts from the rooms the characters are in");

        /* The record survives a restart, beside the battery save. */
        fe_map_record_get(rec);
        rec[0x09 >> 3] |= 1u << (0x09 & 7);
        fe_map_record_set(rec);
        fe_shutdown();
        CHECK(fe_init(&config, error, sizeof(error)) && fe_map_visited(0x09) && fe_map_visited(foyer_room), "the record survives a restart");

        /* The Wide panel: optional, off by default. */
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        fe_settings_default(&fe.s);
        CHECK(fe.s.map_panel == 0, "the map panel is off by default");
        fe.s.display_mode = 1;
        host(1);
        int px, py, pw, ph;
        uint32_t *frame = malloc(2560 * 720 * 4);
        fe_compose(1680, 720, frame);
        CHECK(!fe_panel_rect(EL_MAP, &px, &py, &pw, &ph), "no map panel unless chosen");
        fe.s.map_panel = 1;
        static const struct { const char *name; int w, h, full; } wide[] = {
            {"16x9", 1280, 720, 0}, {"21x9", 1680, 720, 0}, {"32x9", 2560, 720, 0}, {"32x9-full", 2560, 720, 1}};
        for (int s = 0; s < 4; s++) {
            fe.s.safe_full = wide[s].full;
            fe_compose(wide[s].w, wide[s].h, frame);
            int on = fe_panel_rect(EL_MAP, &px, &py, &pw, &ph), tx, ty, tw, th;
            int tool = fe_panel_rect(EL_TOOL, &tx, &ty, &tw, &th);
            int safe_right = wide[s].full ? wide[s].w : (wide[s].w + wide[s].h * 16 / 9) / 2;
            CHECK(on && px + pw <= safe_right && py + ph <= wide[s].h && (!tool || (py >= ty + th && px == tx)),
                  "map panel at %s: in the safe area, below Tool (%d,%d %dx%d)", wide[s].name, px, py, pw, ph);
            char name[64];
            snprintf(name, sizeof(name), "map-panel-%s", wide[s].name);
            capture(name, wide[s].w, wide[s].h);
        }
        /* With four items in every hand the full Tool list (282 rows) does
         * not fit, so everyone but the active character folds to one row and
         * the map still fits under Tool. */
        free(frame);
        frame = malloc(2560 * 1080 * 4);
        for (int id = 0; id < 5; id++) {   /* Wood, Rope and Vacuum in every hand: Tool at its tallest */
            sh_machine_poke(0x625a + id, 0x0c); sh_machine_poke(0x625f + id, 0x0d); sh_machine_poke(0x6264 + id, 0x02);
        }
        fe.s.safe_full = 1;
        fe_compose(2560, 1080, frame);
        {
            int on = fe_panel_rect(EL_MAP, &px, &py, &pw, &ph), lx, ly, lw, lh, tx, ty, tw, th;
            int life = fe_panel_rect(EL_LIFE, &lx, &ly, &lw, &lh), tool = fe_panel_rect(EL_TOOL, &tx, &ty, &tw, &th);
            FeLayout fl;
            fe_layout(2560, 1080, &fl);
            CHECK(life && tool && th <= 128 * fl.hud_scale, "Tool folds when four items each do not fit (%d rows)", th / fl.hud_scale);
            CHECK(on && px == tx && py >= ty + th && py + ph <= 1080,
                  "map panel at 21:9, full width, full hands: under the folded Tool (%d,%d %dx%d)", px, py, pw, ph);
            capture("map-panel-21x9-full", 2560, 1080);
        }
        fe.s.safe_full = 0;
        fe_compose(1920, 1080, frame);
        {
            int on = fe_panel_rect(EL_MAP, &px, &py, &pw, &ph), lx, ly, lw, lh, tx, ty, tw, th;
            int life = fe_panel_rect(EL_LIFE, &lx, &ly, &lw, &lh), tool = fe_panel_rect(EL_TOOL, &tx, &ty, &tw, &th);
            CHECK(on && life && tool && (px == lx || (px == tx && py >= ty + th)), "map panel at 16:9 with full hands: shown (%d,%d)", px, py);
        }
        sh_machine_restore(foyer, foyer_len, error, sizeof(error));
        fe.s.safe_full = 0;
        fe.s.display_mode = 0;
        fe_compose(1280, 720, frame);
        /* 4:3 keeps the panels beside the picture where they fit (owner
         * request, December 6, 2026); Classic has none. */
        CHECK(fe_panel_rect(EL_LIFE, &px, &py, &pw, &ph) && fe_panel_rect(EL_MAP, &px, &py, &pw, &ph), "4:3 at 16:9 shows the panels beside the picture");
        fe_settings_preset(&fe.s, FE_PRESET_CLASSIC);
        fe_compose(1280, 720, frame);
        CHECK(!fe_panel_rect(EL_MAP, &px, &py, &pw, &ph) && !fe_panel_rect(EL_LIFE, &px, &py, &pw, &ph), "Classic shows no panels");
        fe_settings_preset(&fe.s, FE_PRESET_MODERN);
        CHECK(fe_settings_preset_of(&fe.s) == FE_PRESET_MODERN && fe.s.display_mode == 1 && fe.s.lighting && fe.s.map_panel, "Modern: widescreen, lighting, the map panel");
        fe.s.crt = 1;
        CHECK(fe_settings_preset_of(&fe.s) == FE_PRESET_MODERN, "CRT is outside the presets");
        fe.s.lighting = 0;
        CHECK(fe_settings_preset_of(&fe.s) == FE_PRESET_CUSTOM, "changing one of its settings makes it Custom");
        free(frame);
        fe_settings_default(&fe.s);
    }

    /* ---- Menu sounds ---- */
    const int16_t *sound;
    fe_ui_audio(&sound);
    pad(FE_PAD_START); pad(FE_PAD_DOWN);
    size_t blips = fe_ui_audio(&sound);
    CHECK(blips > 1000, "opening the menu and moving make sounds (%u samples)", (unsigned)blips);
    fe.s.ui_sounds = 0;
    pad(FE_PAD_DOWN);
    CHECK(fe_ui_audio(&sound) == 0, "menu sounds can be turned off");
    fe.s.ui_sounds = 1;
    pad(FE_PAD_START);

    /* ---- Slots: a damaged state is refused and changes nothing ---- */
    snprintf(path, sizeof(path), "%s/states/slot2.state", data_dir);
    f = sh_fopen(path, "wb");
    fputs("not a state", f);
    fclose(f);
    fe_slots_refresh();
    uint64_t before = hash();
    CHECK(!fe_slot_load(2, message, sizeof(message)) && strstr(message, "not a Sweet Home save state") && hash() == before,
          "a damaged slot is refused: %s", message);
    CHECK(fe_slot_load(1, message, sizeof(message)) && hash() == h0, "Slot 1 loads the foyer");

    /* ---- Persistence ---- */
    fe.s.volume = 4; fe.s.labels = 3; fe.s.bind[ACT_LOOK].pad = FE_PAD_P2;
    fe_settings_changed();
    FeSettings kept = fe.s;
    fe_shutdown();
    CHECK(fe_init(&config, error, sizeof(error)) && !memcmp(&kept, &fe.s, sizeof(kept)), "settings survive a restart");
    CHECK(!fe_first_start(), "a settings file of the game's own is no first start");
    /* A settings file the game did not write (RecompLauncher's settings page
     * writes one before the first start): still a first start, Modern apart
     * from the settings the file names. */
    {
        char foreign[1200];
        snprintf(foreign, sizeof(foreign), "%s/foreign", data_dir);
        sh_mkdir(foreign);
        snprintf(path, sizeof(path), "%s/settings.ini", foreign);
        f = sh_fopen(path, "wb");
        if (f) { fputs("display_mode=0\nvolume=5\n", f); fclose(f); }
        FeConfig foreign_config = config;
        foreign_config.data_dir = foreign;
        fe_shutdown();
        CHECK(fe_init(&foreign_config, error, sizeof(error)) && fe_first_start(), "a file without a version line is a first start");
        fe_first_start_preset();
        CHECK(fe.s.display_mode == 0 && fe.s.volume == 5 && fe.s.lighting && fe.s.item_menu && fe.s.font == 1,
              "the first start is Modern but keeps the file's settings");
        fe_shutdown();
        CHECK(fe_init(&foreign_config, error, sizeof(error)) && !fe_first_start() && fe.s.display_mode == 0 && fe.s.lighting,
              "after the first start the file is the game's own");
        fe_shutdown();
        CHECK(fe_init(&config, error, sizeof(error)), "back to the test's data folder");
    }
    /* Cheats: hidden until Gameplay, Cheats is Shown; then a sixth tab whose
     * toggles reach the game, Give item, and a mark on saves. */
    fe_settings_default(&fe.s);
    fe_settings_changed();
    CHECK(!fe_cheat_flags(), "no cheats by default");
    if (!fe_menu_visible()) pad(FE_PAD_START);
    for (int i = 0; i < 4 && strcmp(page(), "pause"); i++) pad(FE_PAD_B);
    CHECK(down_to("Settings", 8), "cheats: reach Settings");
    pad(FE_PAD_A);
    pad_tab(3);
    for (int i = 0; i < 6; i++) pad(FE_PAD_RB);
    CHECK(fe_menu_tab() != 5, "no Cheats tab while hidden");
    pad_tab(3);
    CHECK(down_to("Cheats", 10), "reach Gameplay, Cheats");
    pad(FE_PAD_RIGHT);
    CHECK(fe_setting("cheats_menu") == 1, "Cheats shown");
    pad_tab(5);
    CHECK(fe_menu_tab() == 5 && !strcmp(label(), "Infinite HP"), "the Cheats tab opens on Infinite HP");
    tick(200);
    capture_set("settings-cheats");
    static const char *const cheat_rows[] = {"Infinite HP", "No random battles", "One-hit wins", "Full Pray"};
    static const unsigned cheat_bits[] = {1, 2, 8, 16};
    for (int i = 0; i < 4; i++) {
        CHECK(down_to(cheat_rows[i], 8), "reach %s", cheat_rows[i]);
        pad(FE_PAD_RIGHT);
        CHECK(fe_cheat_flags() == cheat_bits[i], "%s turns on alone (flags %u)", cheat_rows[i], fe_cheat_flags());
        pad(FE_PAD_Y);
    }
    CHECK(down_to("Teleport", 8), "reach Teleport");
    int room0 = fe_setting("cheat_room");
    pad(FE_PAD_RIGHT);
    CHECK(fe_setting("cheat_room") == room0 + 1, "Right picks the next room");
    pad(FE_PAD_LEFT);
    CHECK(down_to("Give item", 8), "reach Give item");
    int item0 = fe_setting("cheat_item");
    pad(FE_PAD_RIGHT);
    CHECK(fe_setting("cheat_item") != item0, "Right picks another item");
    pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "Gave ") != NULL, "Give item gives it: %s", fe_last_notice());
    char cheat_msg[160];
    CHECK(fe_slot_save(8, cheat_msg, sizeof(cheat_msg)) && fe_slot_info(8)->cheats, "a save after a cheat carries the mark");
    /* Unlock all doors: the switch flags of the locked doors, once. */
    pad(FE_PAD_DOWN);
    uint64_t before_unlock = sh_machine_memory_hash();
    pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "Unlocked ") != NULL && sh_machine_memory_hash() != before_unlock, "Unlock all doors opens them: %s", fe_last_notice());
    pad(FE_PAD_A);
    CHECK(strstr(fe_last_notice(), "No locked doors") != NULL, "a second time there are none left: %s", fe_last_notice());
    pad(FE_PAD_DOWN);   /* wraps to Infinite HP */
    pad(FE_PAD_RIGHT);
    fe.s.cheats_menu = 0;
    fe_settings_changed();
    CHECK(!fe_cheat_flags() && fe_setting("cheat_hp") == 1, "hiding the tab turns cheats off, keeping their settings");
    tick(100);
    CHECK(fe_menu_tab() == 3, "the menu leaves the hidden tab for Gameplay");
    fe_settings_default(&fe.s);
    fe_settings_changed();
    char blocked[1200];
    snprintf(blocked, sizeof(blocked), "%s/blocked", data_dir);
    sh_mkdir(blocked);
    snprintf(path, sizeof(path), "%s/settings.ini", blocked);
    sh_mkdir(path);   /* a folder where the file should be */
    FeConfig blocked_config = config;
    blocked_config.data_dir = blocked;
    fe_shutdown();
    fe_init(&blocked_config, error, sizeof(error));
    fe.s.volume = 2;
    fe_settings_changed();
    CHECK(strstr(fe_last_notice(), "could not be saved") != NULL, "a failed settings write is reported: %s", fe_last_notice());
    fe_shutdown();

    if (fixture_path && update_fixture) {
        f = sh_fopen(fixture_path, "wb");
        if (f) { fwrite(fixture_out, 1, fixture_len, f); fclose(f); printf("Wrote %d capture hashes to %s\n", captures, fixture_path); }
    } else if (fixture_in) {
        CHECK(!capture_mismatches, "%d of %d captures differ from %s", capture_mismatches, captures, fixture_path);
    }
    free(foyer);
    if (miss_path) {
        int n = sh_machine_miss_write(miss_path);
        CHECK(n >= 0, "cannot write %s", miss_path);
        printf("Interpreted ROM addresses: %d (%s).\n", n, miss_path);
    }
    printf("%d checks, %d failures, %d captures\n", checks, failures, captures);
    return failures ? 1 : 0;
}
