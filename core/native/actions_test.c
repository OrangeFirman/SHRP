/* Direct-action equivalence tests (Phase 5).
 *
 *   sweet-home-actions-test.exe --rom <file.nes> --ips <SH100.IPS> [--diag]
 *
 * For each shortcut, from the same saved state, plays:
 *   direct  the shortcut (core/hooks/field_input.inc enters the game's own
 *           command at the field poll)
 *   menu    the original route: Confirm opens the command window, Down to
 *           the row, Confirm (and for Party, the row in the Party list)
 * Both then answer the game's pages the same way until the field is idle,
 * idle to the same frame count, and must hold the same CPU RAM, cartridge RAM
 * and background, apart from the documented exclusions (symbols/routines.md,
 * "Equivalence"). --diag prints every differing byte instead of judging.
 *
 * Also: no command or Party window opens on the direct route, and a
 * shortcut that is unavailable changes nothing and reports a notice. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cartridge.h"
#include "machine.h"
#include "persist.h"
#include "utf8_path.h"

static int failures, checks, diag;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { PARTY = 1, ITEM, TEAM, LOOK };
static const char *const names[] = {"", "Party", "Item", "Team", "Look"};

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

/* ---- Driving the machine ---- */
static unsigned frames;
static int menu_seen;   /* the command window or the Party list appeared */
static const uint8_t *ram(void) { return sh_machine_ram(); }
static uint8_t cart_byte(unsigned addr) { static uint8_t c[8192]; sh_machine_battery(c); return c[addr - 0x6000]; }
static void frame(unsigned buttons) {
    const int16_t *pcm;
    sh_machine_frame(buttons);
    sh_machine_audio(&pcm);
    frames++;
    const uint8_t *r = ram();
    if (r[0x88] == 1 || (r[0x88] == 4 && r[0xc2] == 6) || (r[0x51] == 4 && r[0x52] < 2)) menu_seen = 1;
}
static void step(int n, unsigned mask) { for (int i = 0; i < n; i++) frame(mask); }
static void tap(unsigned mask) { step(3, mask); step(32, 0); }
static void set_position(unsigned id, int x, int y) {
    sh_machine_poke(0x451 + id, (uint8_t)(x >> 8)); sh_machine_poke(0x46c + id, (uint8_t)x);
    sh_machine_poke(0x4a2 + id, (uint8_t)(y >> 8)); sh_machine_poke(0x4bd + id, (uint8_t)y);
}
static int pos_x(int id) { return ram()[0x451 + id] << 8 | ram()[0x46c + id]; }
static int pos_y(int id) { return ram()[0x4a2 + id] << 8 | ram()[0x4bd + id]; }
/* The line of leader's group: the leader, places 1-4 (as party.inc reads it). */
static int party_line_of(unsigned leader, int out[5]) {
    int n = 0;
    out[n++] = (int)leader;
    unsigned count = cart_byte(0x616a + leader);
    if (count >= 1 && count < 0x80) out[n++] = cart_byte(0x616f + leader);
    if (count == 2) out[n++] = cart_byte(0x6174 + leader);
    for (unsigned place = 3; count == 2 && place <= 4; place++)
        for (unsigned c = 0; c < 5; c++)
            if (cart_byte(0x616a + c) == 0xff && cart_byte(0x616f + c) == leader && cart_byte(0x6174 + c) == place) out[n++] = (int)c;
    for (int i = n; i < 5; i++) out[i] = -1;
    return n;
}
static int field_idle(void) { const uint8_t *r = ram(); return r[0x51] == 2 && !r[0x88] && !r[0xc8]; }
/* Answers the game's pages and closes the item window until the field stays idle. */
static int settle(void) {
    int idle = 0;
    for (int f = 0; f < 3000; f++) {
        const uint8_t *r = ram();
        if (r[0xc8] && r[0xc9] == 4 && !r[0xe7]) { tap(128); idle = 0; continue; }
        if (r[0x88] == 5 && r[0x8a] && !r[0xc8]) { tap(64); idle = 0; continue; }   /* Item window: Back */
        frame(0);
        idle = field_idle() ? idle + 1 : 0;
        if (idle >= 40) return 1;
    }
    return 0;
}
static void wait_cursor(int window) {
    for (int f = 0; f < 300; f++) {
        const uint8_t *r = ram();
        if (r[0x88] == window && r[0x8a] && !r[0xc8]) return;
        frame(0);
    }
}

/* The game's Party-list row for the shortcut's target: the next available
 * ID after the active one, wrapping (field_input.inc next_party_row). */
static int party_row(void) {
    unsigned active = cart_byte(0x6179);
    int first = -1, row = 0;
    for (unsigned id = 0; id < 5; id++) {
        if (id == active || cart_byte(0x6296 + id)) continue;
        if (first < 0) first = row;
        if (id > active) return row;
        row++;
    }
    return first;
}

typedef struct { uint8_t *bytes; size_t len; } State;
static State save(void) { State s; char e[256]; sh_machine_save(&s.bytes, &s.len, e, sizeof(e)); return s; }
static void load(const State *s) { char e[256]; if (!sh_machine_restore(s->bytes, s->len, e, sizeof(e))) { printf("restore: %s\n", e); exit(1); } }

typedef struct { uint8_t ram[2048], cart[8192], ciram[2048]; uint32_t picture[256 * 240]; unsigned frames; int menu_seen; } Snapshot;
static void snap(Snapshot *s) {
    memcpy(s->ram, ram(), 2048);
    sh_machine_battery(s->cart);
    memcpy(s->ciram, sh_machine_ciram(), 2048);
    memcpy(s->picture, sh_machine_argb(), sizeof(s->picture));
    s->frames = frames;
    s->menu_seen = menu_seen;
}

/* Party and Team targets are given as row (Party) or direction (Team). */
static void route_direct(const State *from, int action, Snapshot *out) {
    load(from); frames = 0; menu_seen = 0;
    sh_shortcut((unsigned)action);
    step(2, 0);
    CHECK(settle(), "%s direct route settles", names[action]);
    snap(out);
}
/* cancel: the control. The same windows open, stay open "hold" extra frames,
 * and are cancelled with Back, so nothing is chosen. */
static void route_menu(const State *from, int action, int arg, int cancel, int hold, Snapshot *out) {
    static const int rows[] = {0, 0, 1, 3, 4};
    load(from); frames = 0; menu_seen = 0;
    if (action == TEAM) tap(arg == 0 ? 1 : arg == 1 ? 2 : arg == 2 ? 4 : 8);   /* turn toward the target */
    tap(128);
    wait_cursor(1);
    for (int i = 0; i < rows[action]; i++) tap(4);
    if (cancel && action != PARTY) { step(hold, 0); tap(64); }
    else {
        tap(128);
        if (action == PARTY) {
            wait_cursor(4);
            for (int i = 0; i < arg; i++) tap(4);
            if (cancel) step(hold, 0);
            tap(cancel ? 64 : 128);   /* Back in the Party list returns to the field */
        }
    }
    CHECK(settle(), "%s %s route settles", names[action], cancel ? "control" : "menu");
    snap(out);
}
/* A menu opened and cancelled (held "hold" extra frames), then the direct
 * shortcut: what pausing the room's animation does to the same action. */
static void route_paused_direct(const State *from, int action, int hold, Snapshot *out) {
    load(from); frames = 0; menu_seen = 0;
    tap(128);
    wait_cursor(1);
    step(hold, 0);
    tap(64);
    settle();
    sh_shortcut((unsigned)action);
    step(2, 0);
    CHECK(settle(), "%s after a cancelled menu settles", names[action]);
    snap(out);
}
static void route_idle(const State *from, Snapshot *out) {
    load(from); frames = 0; menu_seen = 0;
    if (from) frame(0);
    snap(out);
}
static void idle_to(Snapshot *s, unsigned target) {
    while (frames < target) frame(0);
    snap(s);
}

/* Always ignored: the stack page and OAM shadow (scratch), and the request
 * ring's position and parameters (the menu route queues one request, the
 * direct route none). */
static int excluded_ram(unsigned a) { return a >= 0x100 && a < 0x300; }
static int excluded_cart(unsigned a) { return a == 0x62b0 || a == 0x62b1 || (a >= 0x62ba && a <= 0x62c1); }

/* Every byte where the direct and menu routes differ must also change in one
 * of two controls, or be excluded above:
 *   - the same windows opened and cancelled, held open 0-15 extra frames so
 *     cycling animation counters show up (what the windows themselves leave);
 *   - a command window opened and cancelled before the direct shortcut, held
 *     open 0-15 frames (what the menu's pause of the room's animation does to
 *     the action's result, such as the object state Party copies at $A77C).
 * The same rule applies to pixels. Nametables must match exactly. */
#define HOLDS 16
static uint8_t allow_ram[2048], allow_cart[8192], allow_px[256 * 240];

/* $A77C's object snapshot: 21 tables of 110 room-object slots that Party
 * fills at the moment of the switch (symbols/routines.md). */
static int snapshot_table(unsigned a) { return a >= 0x6880 && a < 0x6fce; }
static int last_ci, last_px_bad;
static int compare_with(const char *what, const Snapshot *d, const Snapshot *m, int snapshots_ok);
static int compare(const char *what, const Snapshot *d, const Snapshot *m) { return compare_with(what, d, m, 0); }
static int compare_with(const char *what, const Snapshot *d, const Snapshot *m, int snapshots_ok) {
    int bad = 0, allowed = 0;
    for (unsigned a = 0; a < 2048; a++) {
        if (d->ram[a] == m->ram[a]) continue;
        if (excluded_ram(a) || allow_ram[a]) { allowed++; continue; }
        bad++;
        printf("  %s ram $%04X direct %02X menu %02X\n", what, a, d->ram[a], m->ram[a]);
    }
    for (unsigned a = 0; a < 8192; a++) {
        if (d->cart[a] == m->cart[a]) continue;
        if (excluded_cart(0x6000 + a) || allow_cart[a] || (snapshots_ok && snapshot_table(0x6000 + a))) { allowed++; continue; }
        bad++;
        printf("  %s cart $%04X direct %02X menu %02X\n", what, 0x6000 + a, d->cart[a], m->cart[a]);
    }
    int ci = 0, px = 0, px_bad = 0;
    for (unsigned a = 0; a < 2048; a++) if (d->ciram[a] != m->ciram[a]) ci++;
    for (unsigned a = 0; a < 256 * 240; a++)
        if (d->picture[a] != m->picture[a]) { px++; if (!allow_px[a]) px_bad++; }
    printf("  %s: %d bytes differ where opening the menus alone changes them; nametables differ in %d bytes; "
           "%d pixels differ, %d of them where the menus alone change nothing\n", what, allowed, ci, px, px_bad);
    last_ci = ci;
    last_px_bad = px_bad;
    return bad + ci + px_bad;
}

static void equivalence(const char *place, const State *from, int action, int arg) {
    static Snapshot d, m, c, i;
    route_direct(from, action, &d);
    CHECK(!d.menu_seen, "%s in %s: no command window or Party list on the direct route", names[action], place);
    route_menu(from, action, arg, 0, 0, &m);
    CHECK(m.menu_seen, "%s in %s: the menu route used the menu", names[action], place);
    route_menu(from, action, arg, 1, HOLDS - 1, &c);
    unsigned target = d.frames > m.frames ? d.frames : m.frames;
    if (c.frames > target) target = c.frames;
    target += 30;
    route_idle(from, &i); idle_to(&i, target);
    memset(allow_ram, 0, sizeof(allow_ram)); memset(allow_cart, 0, sizeof(allow_cart)); memset(allow_px, 0, sizeof(allow_px));
    for (int hold = 0; hold < HOLDS; hold++) {
        route_menu(from, action, arg, 1, hold, &c); idle_to(&c, target);
        for (unsigned a = 0; a < 2048; a++) allow_ram[a] |= c.ram[a] != i.ram[a];
        for (unsigned a = 0; a < 8192; a++) allow_cart[a] |= c.cart[a] != i.cart[a];
        for (unsigned a = 0; a < 256 * 240; a++) allow_px[a] |= c.picture[a] != i.picture[a];
    }
    route_direct(from, action, &d); idle_to(&d, target);
    unsigned paused_target = target + 200;
    static Snapshot dd, p;
    route_direct(from, action, &dd); idle_to(&dd, paused_target);
    for (int hold = 0; hold < HOLDS; hold++) {
        route_paused_direct(from, action, hold, &p); idle_to(&p, paused_target);
        for (unsigned a = 0; a < 2048; a++) allow_ram[a] |= p.ram[a] != dd.ram[a];
        for (unsigned a = 0; a < 8192; a++) allow_cart[a] |= p.cart[a] != dd.cart[a];
        for (unsigned a = 0; a < 256 * 240; a++) allow_px[a] |= p.picture[a] != dd.picture[a];
    }
    route_menu(from, action, arg, 0, 0, &m); idle_to(&m, target);
    char what[64];
    snprintf(what, sizeof(what), "%s/%s", place, names[action]);
    printf("%s: compared at frame %u\n", what, target);
    if (action != PARTY) {
        int bad = compare(what, &d, &m);
        CHECK(bad == 0, "%s: direct and menu routes reach the same state (%d unexplained differences)", what, bad);
        return;
    }
    /* Party: the switch copies the room's objects ($A77C) while the menu route
     * has them paused by its windows, and the new room is built over the old
     * window's leftovers. Those copies may differ, and other bytes may differ
     * only until the player returns: after switching back the same way on both
     * routes, everything but the copies must match. */
    int transient = compare_with(what, &d, &m, 1);
    CHECK(last_ci == 0 && last_px_bad == 0, "%s: the same picture and nametables after the switch", what);
    load(from);
    unsigned back = cart_byte(0x6179);
    static Snapshot d2, m2;
    route_direct(from, action, &d2); idle_to(&d2, target);
    sh_choose_actor(back); step(2, 0); settle(); idle_to(&d2, target + 400);
    route_menu(from, action, arg, 0, 0, &m2); idle_to(&m2, target);
    sh_choose_actor(back); step(2, 0); settle(); idle_to(&m2, target + 400);
    CHECK(cart_byte(0x6179) == back, "%s: switched back", what);
    char again[96];
    snprintf(again, sizeof(again), "%s, after switching back", what);
    int bad = compare_with(again, &d2, &m2, 1);
    printf("  %s: %d bytes outside the copies differed until the room was rebuilt\n", what, transient);
    CHECK(bad == 0, "%s: after switching back, only the object copies differ (%d other differences)", what, bad);
}

/* An unavailable shortcut: same state as doing nothing, and a notice. */
static void unavailable(const char *place, const State *from, int action, int want_notice) {
    Snapshot a, b;
    load(from); frames = 0; menu_seen = 0;
    sh_shortcut((unsigned)action);
    int notice = 0;
    for (int i = 0; i < 60; i++) { frame(0); int n = sh_notice(); if (n) notice = n; }
    snap(&a);
    load(from); frames = 0;
    step(60, 0);
    snap(&b);
    CHECK(notice == want_notice, "%s in %s: notice %d (got %d)", names[action], place, want_notice, notice);
    CHECK(!memcmp(a.ram, b.ram, 2048) && !memcmp(a.cart, b.cart, 8192) && !memcmp(a.picture, b.picture, sizeof(a.picture)),
          "%s in %s: unavailable shortcut changes nothing", names[action], place);
}

/* --inspect <file.state>: the characters as Team sees them, read-only. */
static void print_characters(void) {
    unsigned active = cart_byte(0x6179);
    printf("active %u, room $4B=%u, mode $51=%u\n", active, ram()[0x4b], ram()[0x51]);
    printf("id present room plane x  y  face $6296 $6180 $618F $616A $616F\n");
    for (unsigned id = 0; id < 5; id++)
        printf("%u%s %02x      %3u  %3u   %3u %3u %u    %02x    %02x    %02x    %02x    %02x\n", id, id == active ? "*" : " ",
               ram()[0x400 + id], cart_byte(0x61fd + id), cart_byte(0x621b + id),
               (ram()[0x451 + id] << 4) | (ram()[0x46c + id] >> 4), (ram()[0x4a2 + id] << 4) | (ram()[0x4bd + id] >> 4),
               ram()[0x55f + id], cart_byte(0x6296 + id), cart_byte(0x6180 + id), cart_byte(0x618f + id),
               cart_byte(0x616a + id), cart_byte(0x616f + id));
}

static int inspect(const char *path) {
    uint8_t *payload;
    size_t len;
    char error[256];
    if (!sh_state_read(path, &payload, &len, error, sizeof(error))) { printf("%s: %s\n", path, error); return 1; }
    State s = {payload, len};
    load(&s);
    print_characters();
    sh_shortcut(TEAM);
    int notice = sh_notice();
    printf("Team shortcut: %s\n", notice ? "refused (notice)" : "accepted");
    if (!notice) {
        unsigned before[5];
        for (unsigned id = 0; id < 5; id++) before[id] = cart_byte(0x6296 + id);
        for (int f = 0; f < 600; f++) {
            if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) tap(128); else frame(0);
            if (f > 60 && field_idle()) break;
        }
        for (unsigned id = 0; id < 5; id++)
            if (before[id] != cart_byte(0x6296 + id)) printf("character %u: $6296 %02x -> %02x\n", id, before[id], cart_byte(0x6296 + id));
        print_characters();
    }
    return 0;
}

int main(int argc, char **argv) {
    sh_utf8_argv(&argc, &argv);
    const char *miss_path = NULL;
    const char *rom_path = NULL, *ips_path = NULL, *inspect_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom_path = argv[++i];
        else if (!strcmp(argv[i], "--ips") && i + 1 < argc) ips_path = argv[++i];
        else if (!strcmp(argv[i], "--diag")) diag = 1;
        else if (!strcmp(argv[i], "--miss-log") && i + 1 < argc) miss_path = argv[++i];
        else if (!strcmp(argv[i], "--inspect") && i + 1 < argc) inspect_path = argv[++i];
    }
    if (!rom_path || !ips_path) { fprintf(stderr, "usage: --rom <file.nes> --ips <SH100.IPS> [--diag]\n"); return 2; }
    size_t rom_len, ips_len;
    uint8_t *rom = read_file(rom_path, &rom_len), *ips = read_file(ips_path, &ips_len);
    static ShCartridge cart;
    char error[256];
    if (!rom || !ips || !sh_prepare(rom, rom_len, ips, ips_len, &cart)) { fprintf(stderr, "Cannot prepare the cartridge.\n"); return 1; }
    if (!sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    if (miss_path) sh_machine_miss_start();
    if (inspect_path) return inspect(inspect_path);
    for (unsigned f = 1; f <= 6590; f++) sh_machine_frame(opening(f));
    State foyer = save();
    printf("foyer: active %u, room %u\n", cart_byte(0x6179), ram()[0x4b]);

    /* The main hall, scrolled, with Asuka (the browser-era session route). */
    load(&foyer);
    for (int i = 0; i < 5; i++) tap((unsigned[]){128, 128, 4, 4, 128}[i]);
    for (int i = 0; i < 8; i++) { tap((unsigned[]){8, 8, 1, 8, 8, 1, 8, 2}[i]); settle(); }
    for (int i = 0; i < 5; i++) tap((unsigned[]){128, 4, 128, 128, 128}[i]);
    step(100, 0); settle();
    tap(2); settle(); tap(2); settle();
    for (int i = 0; i <= 13; i++) { tap(8); settle(); }
    State hall = save();
    printf("hall: active %u, room %u\n", cart_byte(0x6179), ram()[0x4b]);
    CHECK(ram()[0x4b] == 0 && cart_byte(0x6179) == 3, "reached the main hall as Asuka");

    /* Kazuo beside Akiko, for Team (the session route, by the menu). */
    load(&foyer);
    tap(2); settle();
    State beside = save();
    printf("beside: active %u, room %u, facing %u\n", cart_byte(0x6179), ram()[0x4b], ram()[0x55f + cart_byte(0x6179)]);

    /* A Team target: cycle through all five characters with the shortcut
     * (back to Akiko), then step right twice (the browser-era session route). */
    load(&foyer);
    for (int i = 0; i < 5; i++) { sh_shortcut(PARTY); step(2, 0); settle(); }
    tap(1); settle(); tap(1); settle();
    State team = save();
    sh_shortcut(TEAM);
    int team_notice = sh_notice();
    printf("team: active %u, room %u, Team %s\n", cart_byte(0x6179), ram()[0x4b], team_notice ? "unavailable" : "available");
    load(&foyer);
    sh_shortcut(TEAM);
    int foyer_team = sh_notice();
    load(&hall);
    sh_shortcut(TEAM);
    int hall_team = sh_notice();
    printf("Team in the foyer: %s; in the hall: %s\n", foyer_team ? "unavailable" : "available", hall_team ? "unavailable" : "available");

    /* Look text waiting: every shortcut is unavailable. */
    load(&foyer);
    tap(128); wait_cursor(1); for (int i = 0; i < 4; i++) tap(4); tap(128);
    for (int f = 0; f < 400 && !(ram()[0xc8] && ram()[0xc9] == 4); f++) frame(0);
    State text = save();

    load(&foyer);
    equivalence("foyer", &foyer, PARTY, party_row());
    equivalence("foyer", &foyer, ITEM, 0);
    equivalence("foyer", &foyer, LOOK, 0);
    load(&hall);
    equivalence("hall", &hall, PARTY, party_row());
    equivalence("hall", &hall, ITEM, 0);
    equivalence("hall", &hall, LOOK, 0);
    for (int a = PARTY; a <= LOOK; a++) unavailable("text", &text, a, 4);
    CHECK(!team_notice, "Team is available beside Kazuo");
    if (!team_notice) {
        /* The direct route writes the facing; the menu route turns with a tap. */
        load(&team);
        sh_shortcut(TEAM); step(1, 0);
        int dir = ram()[0x55f + cart_byte(0x6179)];
        equivalence("beside Kazuo", &team, TEAM, dir);
        /* The join itself, and the game's two Team pages on the direct route. */
        load(&team); frames = 0;
        unsigned leader = cart_byte(0x6179);
        sh_shortcut(TEAM);
        int pages = 0;
        for (int f = 0; f < 1200 && !(pages && field_idle()); f++) {
            if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) { pages++; tap(128); }
            else frame(0);
        }
        CHECK(cart_byte(0x616a + 0) == 0xff && cart_byte(0x616f + 0) == leader, "Kazuo follows the leader after Team");
        CHECK(pages >= 2, "the game's Team pages were shown (%d)", pages);
        load(&team);
    }
    /* A stranded teammate ($6296 set: not with the party, as after a fall)
     * beside the leader. The game's Team takes its rescue path ($DBC1)
     * without the group limit, so the shortcut must offer it too. Built
     * from the Kazuo scene by setting Kazuo's flag; the leader is also
     * given a full group, which only the rescue path ignores. */
    if (!team_notice) {
        load(&team);
        unsigned leader = cart_byte(0x6179);
        sh_machine_poke(0x6296 + 0, 1);
        State stranded = save();
        sh_shortcut(TEAM);
        CHECK(!sh_notice(), "Team offers to rescue a stranded teammate");
        for (int f = 0; f < 1200; f++) {
            if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) tap(128); else frame(0);
            if (f > 60 && field_idle()) break;
        }
        CHECK(cart_byte(0x6296 + 0) == 0, "the rescue brought Kazuo back to the party ($6296 cleared)");
        load(&stranded);
        sh_shortcut(TEAM); step(1, 0);
        int dir = ram()[0x55f + leader];
        equivalence("rescue beside Kazuo", &stranded, TEAM, dir);
        load(&team);
        sh_machine_poke(0x6296 + 0, 1);
        sh_machine_poke(0x6180 + 0, 1);
        State refused = save();
        unavailable("beside Kazuo with $6180 and $6296", &refused, TEAM, 1);
        load(&team);
        sh_machine_poke(0x616a + leader, 2);
        State full = save();
        /* A group of three takes a fourth (the party of five, party.inc). */
        sh_shortcut(TEAM);
        CHECK(!sh_notice(), "beside Kazuo with a group of three, Team is available (party of five)");
        load(&full);
        sh_machine_poke(0x6296 + 0, 1);
        State full_rescue = save();
        sh_shortcut(TEAM);
        CHECK(!sh_notice(), "a full group can still rescue (no limit on the rescue path)");
        load(&full_rescue);
        sh_shortcut(TEAM); step(1, 0);
        equivalence("rescue with a full group", &full_rescue, TEAM, ram()[0x55f + leader]);
    }
    /* The party of five (core/hooks/party.inc): everyone joins the foyer's
     * leader one by one (room $55, all five there), walks as one line, opens five Item windows, and
     * switches and splits by the game's rules. A group of four or five
     * keeps the leader's count 2 and marks places 3-4 as $616A = $FF,
     * $616F = leader, $6174 = 3 or 4. */
    {
        load(&foyer);
        unsigned leader = cart_byte(0x6179);
        for (unsigned id = 0; id < 5; id++) {
            if (id == leader || sh_party_size(id) > 1) continue;
            for (unsigned c = 0; c < 5; c++)
                if (c == leader || (cart_byte(0x616a + c) == 0xff && cart_byte(0x616f + c) == leader)) set_position(c, 0x78, 0x98);
            set_position(id, 0x88, 0x98);
            sh_machine_poke(0x55f + leader, 0);
            sh_machine_poke(0x595 + leader, 0);
            step(2, 0);
            sh_shortcut(TEAM);
            CHECK(!sh_notice(), "Team takes character %u into a group of %d", id, sh_party_size(leader));
            for (int f = 0; f < 1200; f++) {
                if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) tap(128); else frame(0);
                if (f > 60 && field_idle()) break;
            }
        }
        int size = sh_party_size(leader), extras = 0;
        for (unsigned c = 0; c < 5; c++)
            if (cart_byte(0x616a + c) == 0xff && cart_byte(0x616f + c) == leader && cart_byte(0x6174 + c) >= 3) extras++;
        CHECK(size == 5 && cart_byte(0x616a + leader) == 2 && extras == 2, "all five in one group (size %d, count %u, places 3-4: %d)", size, cart_byte(0x616a + leader), extras);
        int line[5];
        party_line_of(leader, line);
        /* Walk left and up: the line follows its leader tile by tile. */
        for (int i = 0; i < 3; i++) step(16, 2);
        for (int i = 0; i < 2; i++) step(16, 8);
        step(40, 0);
        int chained = 1;
        for (int i = 1; i < 5; i++) {
            int dx = abs(pos_x(line[i]) - pos_x(line[i - 1])), dy = abs(pos_y(line[i]) - pos_y(line[i - 1]));
            if (dx + dy != 16) chained = 0;
        }
        CHECK(chained, "the five walk as one line (%d,%d %d,%d %d,%d %d,%d %d,%d)", pos_x(line[0]), pos_y(line[0]), pos_x(line[1]), pos_y(line[1]),
              pos_x(line[2]), pos_y(line[2]), pos_x(line[3]), pos_y(line[3]), pos_x(line[4]), pos_y(line[4]));
        settle();
        State five = save();

        /* Item: five windows; the cursor reaches places 3-4 (rows 12-19). */
        sh_shortcut(ITEM);
        for (int f = 0; f < 200 && !(ram()[0x88] == 8 && ram()[0x54] == 1); f++) frame(0);
        step(10, 0);
        CHECK(ram()[0x88] == 8 && ram()[0x8d] == 0xe0 && ram()[0x8e] == 0x07, "Item's cursor uses the five-window list ($88 %u, $54 %u, $8D %02X%02X, notice %d)",
              ram()[0x88], ram()[0x54], ram()[0x8e], ram()[0x8d], sh_notice());
        for (int i = 0; i < 4; i++) { step(3, 1); step(8, 0); }
        CHECK(ram()[0x89] == 16, "Right four times reaches place 4's window (row %u)", ram()[0x89]);
        tap(64); settle();

        /* The fresco's "use an item here" prompt (01:$9F28) with five: no
         * window opens over the picture (owner report, December 7, 2026);
         * places 3-4 take turns in window $12 as the cursor reaches them,
         * and a pick there is that member's item. Room $3A's fresco, seen
         * from (0x78, 0x48) facing up (Look), as in the owner's save. */
        load(&five);
        CHECK(sh_cheat_warp(0x3a), "teleport to the fresco room");
        for (int f = 0; f < 600 && !(ram()[0x4b] == 0x3a && field_idle()); f++) frame(0);
        for (int i = 0; i < 5; i++) set_position((unsigned)line[i], i ? 0x88 : 0x78, 0x48);
        sh_machine_poke(0x55f + leader, 3);
        sh_machine_poke(0x595 + leader, 3);
        step(2, 0);
        tap(128); wait_cursor(1); for (int i = 0; i < 4; i++) tap(4); tap(128);   /* Look */
        int fresco = 0;
        for (int f = 0; f < 1500 && !fresco; f++) {
            const uint8_t *r = ram();
            if (r[0xc8] && r[0xc9] == 4 && !r[0xe7]) { tap(128); continue; }
            fresco = r[0x4b] == 0x70 && r[0x88] && r[0x8a] && !r[0xc8];
            frame(0);
        }
        CHECK(fresco, "Look at the fresco shows it with its command window (room %02X, $88 %u)", ram()[0x4b], ram()[0x88]);
        static uint32_t picture[256 * 240];
        memcpy(picture, sh_machine_argb(), sizeof(picture));
        tap(1); tap(128);   /* Item */
        for (int f = 0; f < 300 && !(ram()[0x88] == 0x12 && ram()[0x8a] && !ram()[0xb8]); f++) frame(0);
        step(20, 0);
        int intact = 1;
        for (int i = 32 * 256; i < 144 * 256; i++) if (sh_machine_argb()[i] != picture[i]) intact = 0;
        CHECK(ram()[0x88] == 0x12 && intact && cart_byte(0x6029) == (unsigned)line[2],
              "the prompt opens three windows below the fresco, the picture untouched ($88 %02X, $6029 %u)", ram()[0x88], cart_byte(0x6029));
        int paged = 1;
        for (int i = 0; i < 4; i++) {
            step(3, 1); step(30, 0);
            unsigned place = ram()[0x89] / 3;
            if (place >= 2 && cart_byte(0x6029) != (unsigned)line[place]) paged = 0;
        }
        intact = 1;
        for (int i = 32 * 256; i < 144 * 256; i++) if (sh_machine_argb()[i] != picture[i]) intact = 0;
        CHECK(paged && ram()[0x89] == 12 && intact, "Right reaches place 4, window $12 showing each of places 2-4 in turn (row %u, $6029 %u)",
              ram()[0x89], cart_byte(0x6029));
        step(3, 2); step(30, 0);
        CHECK(ram()[0x89] == 9 && cart_byte(0x6029) == (unsigned)line[3], "Left back to place 3 shows its items again (row %u, $6029 %u)",
              ram()[0x89], cart_byte(0x6029));
        step(3, 128);
        for (int f = 0; f < 60 && ram()[0x88] == 0x12; f++) frame(0);
        CHECK(cart_byte(0x6122) == (unsigned)line[3] && ram()[0x6f3] == cart_byte(0x6255 + line[3]),
              "a pick in place 3's window is place 3's item (slot %u, item %02X)", cart_byte(0x6122), ram()[0x6f3]);

        /* Party to the last member reverses the line, nobody moving. */
        load(&five);
        int before[5];
        for (int i = 0; i < 5; i++) before[i] = pos_x(line[i]) << 16 | pos_y(line[i]);
        sh_choose_actor(line[4]);
        for (int f = 0; f < 600; f++) { frame(0); if (f > 30 && field_idle()) break; }
        int after[5], same = 1;
        party_line_of(line[4], after);
        for (int i = 0; i < 5; i++) {
            if (after[i] != line[4 - i]) same = 0;
            if ((pos_x(line[i]) << 16 | pos_y(line[i])) != before[i]) same = 0;
        }
        CHECK(cart_byte(0x6179) == (unsigned)line[4] && same, "Party to the last member reverses the line in place");

        /* Party to a middle member: it trades tiles and places with the leader. */
        load(&five);
        sh_choose_actor(line[2]);
        for (int f = 0; f < 600; f++) { frame(0); if (f > 30 && field_idle()) break; }
        party_line_of(line[2], after);
        CHECK(after[0] == line[2] && after[2] == line[0] && after[1] == line[1] && after[3] == line[3] && after[4] == line[4] &&
              (pos_x(line[2]) << 16 | pos_y(line[2])) == before[0] && (pos_x(line[0]) << 16 | pos_y(line[0])) == before[2],
              "Party to place 2 trades tiles and places with the leader");

        /* Team facing nobody: the leader leaves; the rest follow place 1. */
        load(&five);
        tap(128); wait_cursor(1); for (int i = 0; i < 3; i++) tap(4); tap(128);
        for (int f = 0; f < 1200; f++) {
            if (ram()[0xc8] && ram()[0xc9] == 4 && !ram()[0xe7]) tap(128); else frame(0);
            if (f > 60 && field_idle()) break;
        }
        CHECK(sh_party_size(leader) == 1 && sh_party_size(line[1]) == 4 && cart_byte(0x616a + line[1]) == 2,
              "Team facing nobody: the leader alone, four follow place 1 (%d, %d)", sh_party_size(leader), sh_party_size(line[1]));
    }

    if (foyer_team) unavailable("foyer", &foyer, TEAM, 1);
    if (hall_team) unavailable("hall", &hall, TEAM, 1);

    /* Cheats (core/hooks/cheats.inc). Each is off by default and changes
     * nothing until turned on. */
    {
        load(&foyer);
        unsigned leader = cart_byte(0x6179), from = ram()[0x4b];
        /* Teleport: the game's own door transition takes the party there. */
        unsigned target = from == 0x0d ? 0x01 : 0x0d;
        CHECK(sh_cheat_warp(target), "teleport accepted in the field");
        int arrived = 0;
        for (int f = 0; f < 400 && !arrived; f++) {
            step(1, 0);
            arrived = ram()[0x51] == 2 && ram()[0x4b] == target;
        }
        CHECK(arrived && cart_byte(0x61fd + leader) == target, "teleport from room %02X to room %02X (now %02X, mode %u)", from, target, ram()[0x4b], ram()[0x51]);
        step(60, 0);
        CHECK(ram()[0x51] == 2 && ram()[0x4b] == target, "the field runs on in the new room");
        CHECK(!sh_cheat_warp(0x60), "teleport refuses a room past the table");

        load(&foyer);
        sh_machine_poke(0x6194 + leader, 10);
        sh_machine_poke(0x617d, 0);
        sh_machine_poke(0x6e3, 0xff);
        sh_cheats(1 | 2);
        step(2, 0);
        CHECK(cart_byte(0x6194 + leader) == cart_byte(0x619e + leader), "infinite HP refills the leader");
        CHECK(cart_byte(0x617d) >= 0x40 && ram()[0x6e3] == 2 && ram()[0x51] == 2, "no random battles keeps both countdowns from running out");
        sh_cheats(0);

        load(&foyer);
        sh_machine_poke(0x625a + leader, 0);
        CHECK(sh_cheat_give(5) && cart_byte(0x625a + leader) == 5, "Give item fills the leader's first carry slot");
        CHECK(sh_cheat_give(6) && cart_byte(0x625f + leader) == 6, "then the second");
        /* A weapon goes to the weapon slot: Move cannot take one out of a
         * carry slot (owner report, December 6, 2026). */
        CHECK(sh_cheat_give(0x34) && cart_byte(0x6264 + leader) == 0x34 && cart_byte(0x625a + leader) == 5 && cart_byte(0x625f + leader) == 6,
              "Give item puts a weapon in the weapon slot, not a carry slot");

        load(&foyer);
        static Snapshot a, b;
        route_idle(&foyer, &a);
        sh_cheats(0);
        route_idle(&foyer, &b);
        CHECK(!memcmp(a.ram, b.ram, 2048) && !memcmp(a.cart, b.cart, 8192), "with every cheat off, nothing changes");
    }

    if (miss_path) {
        int n = sh_machine_miss_write(miss_path);
        CHECK(n >= 0, "cannot write %s", miss_path);
        printf("Interpreted ROM addresses: %d (%s).\n", n, miss_path);
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
