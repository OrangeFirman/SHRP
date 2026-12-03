/* The explored-rooms map (docs/map.md): only rooms the party has entered,
 * with the current room, teammates and locked doors.
 *
 * Everything about rooms and doors comes from the player's ROM at startup
 * and from the game's RAM while drawing (symbols/rooms.md):
 *   - door lists: bank $0D, pointer table at $ACDD, 4 bytes a door
 *   - the tile under each door ($EED5) and its type ($EEB0), with the
 *     switchable-metatile flags at $62C2 ($F038): 12 and 16 open, 17-23 locked
 * The floor plan is our own data (map/rooms.inc, tools/map_layout.py), after
 * StarFighters76's area maps. Nothing here contains game bytes.
 *
 * The game keeps no record of visited rooms, so this file keeps one. It
 * follows the game's own save (symbols/rooms.md, "The game's own save"):
 * the command menu's Save copies cartridge RAM $6100-$6FFF to $7100-$7FFF,
 * Continue copies it back, and a new game rewrites the save area and then
 * loads it. Each is visible at the frame boundary as the two areas agreeing
 * after one or both of them changed. The record goes to a file beside the
 * battery save, and into save-state slots. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fe_internal.h"
#include "machine.h"
#include "utf8_path.h"
#include "recomp_persistence/atomic_file.h"

#define ROOMS 96
#define MAX_DOORS 16
#define MAX_RUNS 4096
#define PAGES 8
#define PRG_BYTES 262144

typedef struct { int16_t j, i0, i1; } Run;   /* one row of a room's outline, tiles i0..i1 */
typedef struct { int16_t x, y; uint16_t metatile; } Door;
typedef struct {
    int placed, page, x, y, run0, runs, estimated;
    int doors;
    Door door[MAX_DOORS];
} Room;

static struct {
    const uint8_t *prg;
    int ready;
    Room room[ROOMS];
    Run run[MAX_RUNS];
    int run_count, pages;
    char page_name[PAGES][24];
    int layout_errors;
    /* The visited record */
    uint8_t live[ROOMS / 8], saved[ROOMS / 8];
    char path[1100];
    int dirty, have_prev;
    uint32_t prev_save;
    uint8_t prev_key[96];
    /* The map screen */
    int open, page, scale, cx, cy, pannable, pages_shown;
} mp;

/* ---- ROM access (bank:address) ---- */

static int rom(int bank, unsigned a) {
    size_t at = (size_t)bank * 0x4000 + (a - 0x8000);
    return a >= 0x8000 && a < 0xc000 && at < PRG_BYTES ? mp.prg[at] : 0;
}
static unsigned rom_word(int bank, unsigned a) { return (unsigned)rom(bank, a) | (unsigned)rom(bank, a + 1) << 8; }
static unsigned room_table(int bank, unsigned table, int room) {   /* $FAE6 */
    return rom_word(bank, table + (room >= 0x80 ? 256 : 0) + 2 * (room & 0x7f));
}

/* $EED5: the metatile at room pixel (x, y), before the switch flags. */
static unsigned metatile(int room, unsigned x, unsigned y) {
    int size = rom(2, rom_word(2, 0x8002) + room);
    unsigned screens = room_table(2, rom_word(2, 0x8000), room);
    unsigned index = rom(2, 0x8010 + (size & 0xf0) + (y >> 8)) + (x >> 8);
    int lo = rom(2, screens + 2 * index), hi = rom(2, screens + 2 * index + 1);
    unsigned screen = (unsigned)lo | (unsigned)((hi & 0x3f) | 0x80) << 8;
    int block = rom((hi >> 6) & 1, screen + (((y & 0xff) >> 5) << 3) + ((x & 0xff) >> 5));
    unsigned record = room_table(3, rom_word(3, 0x8004), room) + 6 * (unsigned)block;
    int quarter = (((x & 0xff) >> 3) & 2) + (((y & 0xff) >> 4) & 1);
    int high = rom(3, record + (quarter < 2 ? 4 : 5));
    return (unsigned)rom(3, record + quarter) | (unsigned)((quarter & 1) ? high & 15 : high >> 4) << 8;
}
static int tile_type(unsigned m) { return rom(3, rom_word(3, 0x8000) + 2 * m + 1) & 0x3f; }

static void load_doors(void) {
    unsigned ptr[128];
    int n = 0;
    for (int r = 0; r < 128; r++) {
        unsigned p = rom_word(0x0d, 0xacdd + 2 * r);
        if (n && p <= ptr[n - 1]) break;
        ptr[n++] = p;
        if (0xacdd + 2u * (r + 1) >= ptr[0]) break;   /* the table ends where the first list starts */
    }
    for (int r = 0; r < n && r < ROOMS; r++) {
        unsigned end = r + 1 < n ? ptr[r + 1] : ptr[r] + 4;
        Room *room = &mp.room[r];
        for (unsigned a = ptr[r]; a < end && room->doors < MAX_DOORS; a += 4) {
            int bx = rom(0x0d, a), by = rom(0x0d, a + 1);
            Door *d = &room->door[room->doors++];
            d->x = (int16_t)((bx & 0x0f) << 8 | (bx & 0xf0));
            d->y = (int16_t)((by & 0x0f) << 8 | (by & 0xf0));
            d->metatile = (uint16_t)metatile(r, (unsigned)d->x, (unsigned)d->y);
        }
    }
}

/* ---- The layout file (map/rooms.inc) ---- */

static const char layout_text[] =
#include "map/rooms.inc"
    ;

static void load_layout(void) {
    const char *p = layout_text;
    Room *cur = NULL;
    while (*p) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char line[256];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = 0;
        p += len + (end ? 1 : 0);
        int a, b, c, d;
        char rest[200];
        if (line[0] == '#' || !line[0]) continue;
        if (sscanf(line, "page %d %23[^\n]", &a, rest) == 2) {
            if (a >= 0 && a < PAGES) {
                snprintf(mp.page_name[a], sizeof(mp.page_name[a]), "%s", rest);
                if (a + 1 > mp.pages) mp.pages = a + 1;
            } else mp.layout_errors++;
            cur = NULL;
        } else if (sscanf(line, "room %x %d %d %d", &a, &b, &c, &d) == 4) {
            if (a < 0 || a >= ROOMS || mp.room[a].placed || b < 0 || b >= PAGES) { mp.layout_errors++; cur = NULL; continue; }
            cur = &mp.room[a];
            cur->placed = 1; cur->page = b; cur->x = c; cur->y = d;
            cur->run0 = mp.run_count; cur->runs = 0;
            cur->estimated = strstr(line, "estimated") != NULL;
        } else if (cur && sscanf(line, " %d %d %199s", &a, &b, rest) == 3) {
            for (int k = 0; rest[k]; k++) {
                if (rest[k] != '#') continue;
                int k1 = k;
                while (rest[k1 + 1] == '#') k1++;
                if (mp.run_count >= MAX_RUNS) { mp.layout_errors++; break; }
                mp.run[mp.run_count++] = (Run){(int16_t)b, (int16_t)(a + k), (int16_t)(a + k1)};
                cur->runs++;
                k = k1;
            }
        } else mp.layout_errors++;
    }
}

static int in_room(const Room *r, int i, int j) {
    for (int k = 0; k < r->runs; k++) {
        const Run *q = &mp.run[r->run0 + k];
        if (q->j == j && i >= q->i0 && i <= q->i1) return 1;
    }
    return 0;
}

void fe_map_load(const uint8_t *image, size_t len) {
    memset(&mp, 0, sizeof(mp));
    mp.page = -1;
    if (!image || len < 16 + PRG_BYTES) return;
    mp.prg = image + 16;
    load_doors();
    load_layout();
    mp.ready = 1;
}

/* A room with real doors: not one of the placeholders (one door at (80,400) to door 0 of room 0). */
static int real_room(int r) {
    const Room *room = &mp.room[r];
    if (!room->doors) return 0;
    return !(room->doors == 1 && room->door[0].x == 80 && room->door[0].y == 400);
}

/* ---- Door state from the game's flags ---- */

static int door_state(const uint8_t *cart, int r, int k) {
    if (r < 0 || r >= ROOMS || k < 0 || k >= mp.room[r].doors) return -1;
    unsigned m = mp.room[r].door[k].metatile;
    if (m >= 0x440 && m < 0x600) {
        unsigned o = m - 0x440;
        if (cart[0x2c2 + (o >> 3)] & (1u << (o & 7))) m += 0x1c0;
    }
    int t = tile_type(m);
    if (t == 12 || t == 16) return 1;
    if (t >= 17 && t <= 23) return 2;
    return 0;
}

/* ---- The visited record ---- */

static int bit(const uint8_t *set, int r) { return r >= 0 && r < ROOMS && (set[r >> 3] >> (r & 7)) & 1; }

/* Cartridge RAM bytes compared between the working state ($6xxx) and the
 * save area ($7xxx): rooms, the active character, HP and the switch flags. */
static int save_key(const uint8_t *cart, int area, uint8_t out[96]) {
    int n = 0;
    for (int a = 0x1fd; a <= 0x201; a++) out[n++] = cart[area + a];
    out[n++] = cart[area + 0x179];
    for (int a = 0x194; a <= 0x1a7; a++) out[n++] = cart[area + a];
    for (int a = 0x2c2; a <= 0x2f9; a++) out[n++] = cart[area + a];
    return n;
}

static uint32_t save_hash(const uint8_t *cart) {
    uint32_t h = 2166136261u;
    for (int a = 0x1100; a < 0x2000; a++) h = (h ^ cart[a]) * 16777619u;
    return h;
}

static void rebase(const uint8_t *cart) {
    mp.prev_save = save_hash(cart);
    save_key(cart, 0, mp.prev_key);
    mp.have_prev = 1;
}

void fe_map_record_open(const char *path) {
    memset(mp.live, 0, sizeof(mp.live));
    memset(mp.saved, 0, sizeof(mp.saved));
    mp.have_prev = 0;
    snprintf(mp.path, sizeof(mp.path), "%s", path ? path : "");
    if (!mp.path[0]) return;
    FILE *f = sh_fopen(mp.path, "rb");
    if (!f) return;
    uint8_t file[8 + 2 * (ROOMS / 8)];
    size_t got = fread(file, 1, sizeof(file), f);
    fclose(f);
    if (got == sizeof(file) && !memcmp(file, "SHMAP1\0\0", 8)) {
        memcpy(mp.live, file + 8, sizeof(mp.live));
        memcpy(mp.saved, file + 8 + sizeof(mp.live), sizeof(mp.saved));
    }
}

void fe_map_sync(void) {
    if (!mp.dirty || !mp.path[0]) return;
    uint8_t file[8 + 2 * (ROOMS / 8)];
    memcpy(file, "SHMAP1\0\0", 8);
    memcpy(file + 8, mp.live, sizeof(mp.live));
    memcpy(file + 8 + sizeof(mp.live), mp.saved, sizeof(mp.saved));
    if (recomp_atomic_file_store(mp.path, file, sizeof(file)) == 1) mp.dirty = 0;
    else fe_notice("Could not write the map record. Check free space and permissions.");
}

static int active_room(const uint8_t *cart) {
    unsigned id = cart[0x179];
    return id < 5 ? cart[0x1fd + id] : -1;
}

void fe_map_after_frame(void) {
    uint8_t cart[8192], key[96];
    if (!mp.ready || !sh_machine_battery(cart)) return;
    uint32_t h = save_hash(cart);
    int n = save_key(cart, 0, key);
    if (mp.have_prev) {
        uint8_t saved_key[96];
        save_key(cart, 0x1000, saved_key);
        int same = !memcmp(key, saved_key, (size_t)n);
        int save_changed = h != mp.prev_save, work_changed = memcmp(key, mp.prev_key, (size_t)n) != 0;
        if (same && save_changed && !work_changed) {            /* the game saved */
            memcpy(mp.saved, mp.live, sizeof(mp.saved)); mp.dirty = 1;
        } else if (same && save_changed && work_changed) {      /* a new game: the save is replaced */
            memset(mp.live, 0, sizeof(mp.live)); memset(mp.saved, 0, sizeof(mp.saved)); mp.dirty = 1;
        } else if (same && work_changed) {                      /* Continue: the save was loaded */
            memcpy(mp.live, mp.saved, sizeof(mp.live)); mp.dirty = 1;
        }
    }
    mp.prev_save = h;
    memcpy(mp.prev_key, key, (size_t)n);
    mp.have_prev = 1;
    /* The room the player is in, once the field shows it. */
    const uint8_t *ram = sh_machine_ram();
    int r = active_room(cart);
    if ((ram[0x51] == 2 || ram[0x51] == 4) && r >= 0 && r < ROOMS && r == ram[0x4b] && !bit(mp.live, r)) {
        mp.live[r >> 3] |= (uint8_t)(1u << (r & 7));
        mp.dirty = 1;
    }
}

void fe_map_record_get(uint8_t out[FE_MAP_RECORD]) {
    memcpy(out, mp.live, sizeof(mp.live));
    memcpy(out + sizeof(mp.live), mp.saved, sizeof(mp.saved));
}

void fe_map_record_set(const uint8_t *in) {
    uint8_t cart[8192];
    if (in) {
        memcpy(mp.live, in, sizeof(mp.live));
        memcpy(mp.saved, in + sizeof(mp.live), sizeof(mp.saved));
    } else if (sh_machine_battery(cart)) {
        /* A slot from before the map: start from the rooms the characters are in. */
        memset(mp.live, 0, sizeof(mp.live));
        for (int id = 0; id < 5; id++) {
            int r = cart[0x1fd + id];
            if (r < ROOMS && real_room(r)) mp.live[r >> 3] |= (uint8_t)(1u << (r & 7));
        }
    }
    mp.dirty = 1;
    if (sh_machine_battery(cart)) rebase(cart);
}

void fe_map_rebase(void) {
    uint8_t cart[8192];
    if (sh_machine_battery(cart)) rebase(cart);
}

/* ---- Probes ---- */

int fe_map_visited(int room) { return bit(mp.live, room); }
int fe_map_saved(int room) { return bit(mp.saved, room); }
int fe_map_room_placed(int room) { return room >= 0 && room < ROOMS && mp.room[room].placed; }
int fe_map_door(int room, int door) {
    uint8_t cart[8192];
    return sh_machine_battery(cart) ? door_state(cart, room, door) : -1;
}

int fe_map_check_layout(char *message, size_t len) {
    message[0] = 0;
    if (!mp.ready) { snprintf(message, len, "map data not loaded"); return 0; }
    if (mp.layout_errors) { snprintf(message, len, "%d unreadable layout lines", mp.layout_errors); return 0; }
    int placed = 0;
    for (int r = 0; r < ROOMS; r++) {
        const Room *room = &mp.room[r];
        if (room->placed && !real_room(r)) { snprintf(message, len, "room %02X is placed but has no doors", r); return 0; }
        if (!room->placed) {
            if (real_room(r) && r != 0x36) { snprintf(message, len, "room %02X is not placed", r); return 0; }
            continue;
        }
        placed++;
        for (int k = 0; k < room->doors; k++)
            if (!in_room(room, room->door[k].x / 16, room->door[k].y / 16)) {
                snprintf(message, len, "room %02X door %d (%d,%d) is outside its outline", r, k, room->door[k].x, room->door[k].y);
                return 0;
            }
    }
    snprintf(message, len, "%d rooms on %d pages", placed, mp.pages);
    return placed;
}

/* ---- Drawing ---- */

typedef struct { int x, y, w, h; } Rect;

static void fill_clip(FeCanvas *c, const Rect *clip, int x, int y, int w, int h, uint32_t color) {
    int x0 = x > clip->x ? x : clip->x, y0 = y > clip->y ? y : clip->y;
    int x1 = x + w < clip->x + clip->w ? x + w : clip->x + clip->w;
    int y1 = y + h < clip->y + clip->h ? y + h : clip->y + clip->h;
    if (x1 > x0 && y1 > y0) fe_fill(c, x0, y0, x1 - x0, y1 - y0, color);
}

/* The visited rooms of a page, as a box in page pixels. Returns 0 if none. */
static int page_bounds(int page, int *x0, int *y0, int *x1, int *y1) {
    int any = 0;
    for (int r = 0; r < ROOMS; r++) {
        const Room *room = &mp.room[r];
        if (!room->placed || room->page != page || !bit(mp.live, r)) continue;
        for (int k = 0; k < room->runs; k++) {
            const Run *q = &mp.run[room->run0 + k];
            int ax = room->x + 16 * q->i0, bx = room->x + 16 * (q->i1 + 1);
            int ay = room->y + 16 * q->j, by = ay + 16;
            if (!any || ax < *x0) *x0 = ax;
            if (!any || ay < *y0) *y0 = ay;
            if (!any || bx > *x1) *x1 = bx;
            if (!any || by > *y1) *y1 = by;
            any = 1;
        }
    }
    return any;
}

static void room_center(const Room *room, int *x, int *y) {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (int k = 0; k < room->runs; k++) {
        const Run *q = &mp.run[room->run0 + k];
        if (!k || q->i0 < x0) x0 = q->i0;
        if (!k || q->i1 + 1 > x1) x1 = q->i1 + 1;
        if (!k || q->j < y0) y0 = q->j;
        if (!k || q->j + 1 > y1) y1 = q->j + 1;
    }
    *x = room->x + 8 * (x0 + x1);
    *y = room->y + 8 * (y0 + y1);
}

typedef struct { int ox, oy, k; Rect clip; } View;   /* screen = o + page pixel * k / 16 */

static int sx(const View *v, int px) { return v->ox + (px >= 0 ? px * v->k / 16 : -((-px * v->k + 15) / 16)); }
static int sy(const View *v, int py) { return v->oy + (py >= 0 ? py * v->k / 16 : -((-py * v->k + 15) / 16)); }

/* Rooms, doors and teammates of one page. */
static void draw_page(FeCanvas *c, const View *v, int page, double now_ms) {
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return;
    int here = active_room(cart), blink = ((int)(now_ms / 400.0) & 1) == 0;
    uint32_t fill = fe_color(0x00), edge = fe_color(0x10);
    for (int r = 0; r < ROOMS; r++) {
        const Room *room = &mp.room[r];
        if (!room->placed || room->page != page || !bit(mp.live, r)) continue;
        uint32_t f = r == here ? fe_color(blink ? 0x11 : 0x01) : fill, e = r == here ? fe_color(C_WHITE) : edge;
        for (int k = 0; k < room->runs; k++) {
            const Run *q = &mp.run[room->run0 + k];
            for (int i = q->i0; i <= q->i1; i++) {
                int px = room->x + 16 * i, py = room->y + 16 * q->j;
                int x0 = sx(v, px), x1 = sx(v, px + 16), y0 = sy(v, py), y1 = sy(v, py + 16);
                fill_clip(c, &v->clip, x0, y0, x1 - x0, y1 - y0, f);
                if (!in_room(room, i - 1, q->j)) fill_clip(c, &v->clip, x0, y0, 1, y1 - y0, e);
                if (!in_room(room, i + 1, q->j)) fill_clip(c, &v->clip, x1 - 1, y0, 1, y1 - y0, e);
                if (!in_room(room, i, q->j - 1)) fill_clip(c, &v->clip, x0, y0, x1 - x0, 1, e);
                if (!in_room(room, i, q->j + 1)) fill_clip(c, &v->clip, x0, y1 - 1, x1 - x0, 1, e);
            }
        }
    }
    /* Doors on top: open doors white, locked ones red. Walls are not doors any more. */
    int size = v->k >= 4 ? v->k - 1 : v->k;
    for (int r = 0; r < ROOMS; r++) {
        const Room *room = &mp.room[r];
        if (!room->placed || room->page != page || !bit(mp.live, r)) continue;
        for (int k = 0; k < room->doors; k++) {
            int state = door_state(cart, r, k);
            if (state <= 0) continue;
            int cx = sx(v, room->x + room->door[k].x + 8), cy = sy(v, room->y + room->door[k].y + 8);
            int s = state == 2 ? size + 1 : size;
            fill_clip(c, &v->clip, cx - s / 2, cy - s / 2, s, s, fe_color(state == 2 ? 0x16 : C_WHITE));
        }
    }
    /* Teammates: a marker in each living character's room, at their position
     * when they are in the room on screen. */
    int used[5][2], count = 0;
    const uint8_t *ram = sh_machine_ram();
    for (int id = 0; id < 5; id++) {
        int r = cart[0x1fd + id];
        int hp = (int16_t)(cart[0x194 + id] | cart[0x199 + id] << 8) + 1;
        if (r >= ROOMS || hp <= 0 || !mp.room[r].placed || mp.room[r].page != page || !bit(mp.live, r)) continue;
        const Room *room = &mp.room[r];
        int px, py;
        if (r == ram[0x4b] && ram[0x400 + id] && !(ram[0x400 + id] & 0x80)) {
            px = room->x + (ram[0x451 + id] << 8 | ram[0x46c + id]);
            py = room->y + (ram[0x4a2 + id] << 8 | ram[0x4bd + id]);
        } else room_center(room, &px, &py);
        int m = v->k + 3 < 5 ? 5 : v->k + 3;
        int x = sx(v, px) - m / 2, y = sy(v, py) - m / 2;
        for (int u = 0; u < count; u++)   /* side by side, never on top of each other */
            if (abs(used[u][0] - x) < m && abs(used[u][1] - y) < m) { x = used[u][0] + m; y = used[u][1]; u = -1; }
        used[count][0] = x; used[count][1] = y; count++;
        uint32_t ring = id == cart[0x179] ? fe_color(C_WHITE) : fe_color(C_BLACK);
        fill_clip(c, &v->clip, x - 1, y - 1, m + 2, m + 2, ring);
        fill_clip(c, &v->clip, x, y, m, m, fe_character_color(id));
    }
}

/* Pages with at least one visited room, in order. */
static int shown_pages(int out[PAGES]) {
    int n = 0;
    for (int p = 0; p < mp.pages; p++) {
        int x0, y0, x1, y1;
        if (page_bounds(p, &x0, &y0, &x1, &y1)) out[n++] = p;
    }
    return n;
}

/* Scale and centre for the page in an area of w x h canvas pixels. */
static void fit(int page, int w, int h, int max_k, int *k, int *cx, int *cy, int *pannable) {
    int x0 = 0, y0 = 0, x1 = 16, y1 = 16;
    page_bounds(page, &x0, &y0, &x1, &y1);
    *k = 2;
    for (int t = max_k; t >= 2; t--)
        if ((x1 - x0) * t / 16 <= w && (y1 - y0) * t / 16 <= h) { *k = t; break; }
    *pannable = (x1 - x0) * *k / 16 > w || (y1 - y0) * *k / 16 > h;
    *cx = (x0 + x1) / 2;
    *cy = (y0 + y1) / 2;
    uint8_t cart[8192];
    int here = sh_machine_battery(cart) ? active_room(cart) : -1;
    if (*pannable && here >= 0 && here < ROOMS && mp.room[here].placed && mp.room[here].page == page)
        room_center(&mp.room[here], cx, cy);
}

static void clamp_center(int w, int h) {
    int x0 = 0, y0 = 0, x1 = 16, y1 = 16;
    page_bounds(mp.page, &x0, &y0, &x1, &y1);
    int hw = w * 16 / mp.scale / 2, hh = h * 16 / mp.scale / 2;
    if (x1 - x0 <= 2 * hw) mp.cx = (x0 + x1) / 2;
    else { if (mp.cx < x0 + hw) mp.cx = x0 + hw; if (mp.cx > x1 - hw) mp.cx = x1 - hw; }
    if (y1 - y0 <= 2 * hh) mp.cy = (y0 + y1) / 2;
    else { if (mp.cy < y0 + hh) mp.cy = y0 + hh; if (mp.cy > y1 - hh) mp.cy = y1 - hh; }
}

/* ---- The map screen ---- */

static int area_w, area_h;   /* the last drawn map area, for panning steps */

static void show_page(int page) {
    mp.page = page;
    mp.scale = 0;   /* fitted when drawn */
}

void fe_map_show(void) {
    int pages[PAGES], n = shown_pages(pages);
    uint8_t cart[8192];
    int here = sh_machine_battery(cart) ? active_room(cart) : -1;
    mp.open = 1;
    mp.page = -1;
    if (here >= 0 && here < ROOMS && mp.room[here].placed && bit(mp.live, here)) show_page(mp.room[here].page);
    else if (n) show_page(pages[0]);
}
void fe_map_hide(void) { mp.open = 0; }
int fe_map_visible(void) { return mp.open; }
int fe_map_page(void) { return mp.open ? mp.page : -1; }
const char *fe_map_page_name(void) { return mp.open && mp.page >= 0 ? mp.page_name[mp.page] : ""; }

void fe_map_nav(int nav) {
    int pages[PAGES], n = shown_pages(pages), at = 0;
    for (int i = 0; i < n; i++) if (pages[i] == mp.page) at = i;
    switch (nav) {
    case NAV_TAB_PREV: case NAV_TAB_NEXT:
        if (n > 1) { show_page(pages[(at + (nav == NAV_TAB_NEXT ? 1 : n - 1)) % n]); fe_ui_sound(UI_TAB); }
        return;
    case NAV_UP: case NAV_DOWN: case NAV_LEFT: case NAV_RIGHT:
        if (!mp.pannable || !mp.scale) return;
        {
            int step_x = area_w * 16 / mp.scale / 4, step_y = area_h * 16 / mp.scale / 4;
            if (nav == NAV_LEFT) mp.cx -= step_x;
            if (nav == NAV_RIGHT) mp.cx += step_x;
            if (nav == NAV_UP) mp.cy -= step_y;
            if (nav == NAV_DOWN) mp.cy += step_y;
            clamp_center(area_w, area_h);
            fe_ui_sound(UI_MOVE);
        }
        return;
    case NAV_RESET:
        if (mp.pannable) { mp.scale = 0; fe_ui_sound(UI_MOVE); }
        return;
    }
}

static void legend(FeCanvas *c, int x, int y, int page) {
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return;
    for (int id = 0; id < 5; id++) {
        int r = cart[0x1fd + id];
        int hp = (int16_t)(cart[0x194 + id] | cart[0x199 + id] << 8) + 1;
        if (r >= ROOMS || hp <= 0 || !mp.room[r].placed || mp.room[r].page != page || !bit(mp.live, r)) continue;
        fe_fill(c, x - 1, y, 7, 7, fe_color(id == cart[0x179] ? C_WHITE : C_BLACK));
        fe_fill(c, x, y + 1, 5, 5, fe_character_color(id));
        x += 8 + fe_draw_name(c, x + 8, y, id, fe_color(C_WHITE)) + 10;
    }
}

void fe_map_draw(FeCanvas *c, double now_ms) {
    if (!mp.open) return;
    /* A full page: the game stays faintly visible, and the window sits on the hint bar. */
    fe_blend(c, 0, 0, c->w, c->h, 0xd8000000u);
    int pw = (c->w - 16 < 400 ? c->w - 16 : 400) & ~7, ph = (c->h - 24) & ~7;
    int px = (c->w - pw) / 2, py = c->h - 20 - ph;
    int inner_x = px + 8, inner_w = pw - 16;
    fe_window(c, px, py, pw, ph);
    int pages[PAGES], n = shown_pages(pages), pad, fam = fe_family();
    uint32_t white = fe_color(C_WHITE);
    /* Header: the floor's name between the floor-switch glyphs. */
    const char *title = mp.page >= 0 ? mp.page_name[mp.page] : "Map";
    fe_text(c, inner_x + (inner_w - fe_text_width(title)) / 2, py + 12, title, white);
    if (n > 1) {
        int left = fe_hint_input(NAV_TAB_PREV, &pad), right = fe_hint_input(NAV_TAB_NEXT, &pad);
        fe_input_glyph(c, inner_x + 4, py + 10, pad, left, fam);
        fe_input_glyph(c, inner_x + inner_w - 4 - fe_input_glyph_width(pad, right, fam), py + 10, pad, right, fam);
    }
    for (int x = inner_x; x < inner_x + inner_w; x += 8) fe_tile(c, x, py + 24, 0xfc, white);
    int bottom = py + ph - 36;
    for (int x = inner_x; x < inner_x + inner_w; x += 8) fe_tile(c, x, bottom, 0xfc, white);
    Rect area = {inner_x + 4, py + 34, inner_w - 8, bottom - py - 34 - 2};
    area_w = area.w; area_h = area.h;
    if (mp.page < 0) {
        const char *t = "No rooms explored yet.";
        fe_text(c, area.x + (area.w - fe_text_width(t)) / 2, area.y + area.h / 2 - 4, t, fe_color(C_LIGHT));
    } else {
        if (!mp.scale) fit(mp.page, area.w, area.h, 6, &mp.scale, &mp.cx, &mp.cy, &mp.pannable);
        clamp_center(area.w, area.h);
        View v = {0, 0, mp.scale, area};
        v.ox = area.x + area.w / 2 - mp.cx * mp.scale / 16;
        v.oy = area.y + area.h / 2 - mp.cy * mp.scale / 16;
        draw_page(c, &v, mp.page, now_ms);
        legend(c, inner_x + 4, bottom + 11, mp.page);
    }
    /* Key and credit. */
    int y = bottom + 23;
    fe_fill(c, inner_x + 4, y + 1, 5, 5, fe_color(0x16));
    int x = inner_x + 12 + fe_text(c, inner_x + 12, y, "Locked", fe_color(C_LIGHT)) + 10;
    fe_fill(c, x, y + 1, 5, 5, fe_color(0x11));
    fe_text(c, x + 8, y, "You", fe_color(C_LIGHT));
    const char *credit = "Map: StarFighters76";
    fe_text(c, inner_x + inner_w - 4 - fe_text_width(credit), y, credit, fe_color(C_GRAY));

    FeHint hints[4];
    int count = 0;
    if (n > 1) hints[count++] = (FeHint){NAV_TAB_PREV, NAV_TAB_NEXT, "Floor"};
    if (mp.pannable && mp.page >= 0) {
        hints[count++] = (FeHint){NAV_LEFT, NAV_RIGHT, "Scroll"};
        hints[count++] = (FeHint){NAV_RESET, -1, "Centre"};
    }
    hints[count++] = (FeHint){NAV_BACK, -1, "Close"};
    fe_hint_bar(c, hints, count);
}

/* ---- The Wide panel: the current floor around the current room ---- */

int fe_map_panel_height(void) { return 104; }

int fe_map_panel_available(void) {
    uint8_t cart[8192];
    int here = mp.ready && sh_machine_battery(cart) ? active_room(cart) : -1;
    return here >= 0 && here < ROOMS && mp.room[here].placed && bit(mp.live, here);
}

void fe_draw_map_panel(FeCanvas *c, int x, int y, int w, int h, double now_ms) {
    uint8_t cart[8192];
    if (!fe_map_panel_available() || !sh_machine_battery(cart)) return;
    const Room *room = &mp.room[active_room(cart)];
    fe_window(c, x, y, w, h);
    const char *title = mp.page_name[room->page];
    fe_fill(c, x + 12, y, fe_text_width(title) + 8, 8, fe_color(C_BLACK));
    fe_text(c, x + 16, y, title, fe_color(C_WHITE));
    Rect area = {x + 8, y + 10, w - 16, h - 18};
    View v = {0, 0, 3, area};
    int cx, cy;
    room_center(room, &cx, &cy);
    v.ox = area.x + area.w / 2 - cx * v.k / 16;
    v.oy = area.y + area.h / 2 - cy * v.k / 16;
    draw_page(c, &v, room->page, now_ms);
}
