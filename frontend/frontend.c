/* Front-end core: routes input, runs frames, keeps the battery save, save
 * slots, notices, contextual prompts and the composed pictures. See fe.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fe_internal.h"
#include "machine.h"
#include "persist.h"
#include "utf8_path.h"
#include "recomp_persistence/atomic_file.h"
#include "layout/layout.h"

FeShared fe;
int64_t fe_test_clock;

static struct {
    char battery_path[1100];
    uint8_t battery[8192];
    int battery_known;
    uint8_t keys[512], pad[FE_PAD_COUNT];
    int axis[6], stick;              /* stick: NES direction bits from the left stick */
    double now;
    unsigned suppress;               /* NES bits held when the menu closed, ignored until released */
    int confirm_pulse;
    int nav_held;                    /* gamepad/stick direction repeating in the menu, or -1 */
    double nav_next;
    char notice[200], last_notice[200];
    double notice_until;
    int notice_fresh;
    uint32_t picture[256 * 240];
    uint32_t *overlay;
    int overlay_w, overlay_h;
    int requests;
    unsigned frames;
    int last_room, prompt_on, prompt_x, prompt_y, prompt_w, prompt_h;
    FeSlotInfo slots[FE_SLOTS];
    int16_t audio[2048];
    size_t audio_n;
    int last_volume;
    int ff_on;                       /* fast-forward toggled on */
    int skip;                        /* Confirm pressed during a room change: run it fast */
    int sw_held, sw_pad, sw_code, sw_cancel;   /* Next character held: key or button */
    double sw_since;
    int wheel_open, wheel_sel;
    unsigned wheel_mask;
    int press_pad, press_code;       /* the input behind the current game_action */
    uint32_t *hud;
    int hud_w, hud_h;
    uint32_t *crt;
    size_t crt_len;
    int panel_on[EL_COUNT], panel_rect[EL_COUNT][4];
    uint32_t *wide;                  /* fe_wide_picture() */
    int wide_w;
    uint32_t clear;                  /* fe_clear_color() */
    int battle_fit;                  /* the last layout has room for the redesigned battle */
    int inv_fit;                     /* the last layout has room for the inventory panel */
    int side_fit;                    /* ...for the map and Controls panels beside the playfield, without the party panels */
    int cheated;                     /* a cheat was used since the game was started or loaded */
    int bar_open;                    /* the battle's command bar was up last frame */
    int first_start;   /* no settings file when the game started */
    int battle_intro, intro_last_mode;   /* the battle's opening, before its first command (fe_battle_intro) */
    int intro_phase;   /* 0 the field shows, 1 the picture has gone to one colour, 2 the battle's picture is up */
    int title_done;    /* the title menu was shown for this visit to the title */
    int start_pulse;   /* the next frame presses the game's Start (the title menu) */
} st;

static const uint8_t nes_dirs[4] = {8, 4, 2, 1};   /* up, down, left, right */

/* ---- Settings ---- */

int fe_family(void) {
    if (fe.s.labels > 0) return fe.s.labels - 1;
    return fe.pad_family_detected;
}

int fe_label_family(void) { return fe_family(); }
int fe_last_device_is_pad(void) { return fe.last_pad; }

void fe_notice(const char *text) {
    if (!text || !*text) return;
    snprintf(st.notice, sizeof(st.notice), "%s", text);
    snprintf(st.last_notice, sizeof(st.last_notice), "%s", text);
    st.notice_until = st.now + (strlen(text) > 40 ? 4500 : 2600);
    st.notice_fresh = 1;
}
const char *fe_last_notice(void) { return st.last_notice; }
const char *fe_active_notice(void) { return st.notice[0] && st.now < st.notice_until ? st.notice : NULL; }

unsigned fe_cheat_flags(void) {
    if (!fe.s.cheats_menu) return 0;
    return (fe.s.cheat_hp ? 1u : 0) | (fe.s.cheat_battles ? 2u : 0) |
           (fe.s.cheat_onehit ? 8u : 0) | (fe.s.cheat_pray ? 16u : 0);
}

void fe_cheat_give(void) {
    char name[24];
    if (!fe.s.cheats_menu || !sh_cheat_give((unsigned)fe.s.cheat_item)) { fe_notice("No one to give it to."); return; }
    st.cheated = 1;
    char text[64];
    snprintf(text, sizeof(text), "Gave %s.", fe_item_name(fe.s.cheat_item, name, sizeof(name)));
    fe_notice(text);
}

void fe_cheat_warp(void) {
    char text[64];
    int door = fe_map_room_real(fe.s.cheat_room) ? fe_map_warp_door(fe.s.cheat_room) : -1;
    if (fe.s.cheats_menu && door < 0) { fe_notice("No open door to land at there."); return; }
    if (!fe.s.cheats_menu || !sh_cheat_warp_door((unsigned)fe.s.cheat_room, (unsigned)door)) { fe_notice("Teleport works in the field."); return; }
    st.cheated = 1;
    snprintf(text, sizeof(text), "Teleporting to room %02X.", fe.s.cheat_room);
    fe_notice(text);
}

void fe_cheat_unlock(void) {
    char text[64];
    const uint8_t *ram = sh_machine_ram();
    if (!fe.s.cheats_menu || (ram[0x51] != 2 && ram[0x51] != 4)) { fe_notice("Unlocking works in the field."); return; }
    int n = fe_map_unlock_all();
    if (!n) { fe_notice("No locked doors left."); return; }
    st.cheated = 1;
    snprintf(text, sizeof(text), "Unlocked %d door%s.", n, n == 1 ? "" : "s");
    fe_notice(text);
}

void fe_settings_changed(void) {
    char error[200];
    sh_fast_text(fe.s.fast_text);
    sh_cheats(fe_cheat_flags());
    if (fe.s.volume != st.last_volume && !fe.s.mute) fe_ui_sound(UI_CHANGE);   /* hear the new level */
    st.last_volume = fe.s.volume;
    if (!fe_settings_save(fe.settings_path, &fe.s, error, sizeof(error))) fe_notice(error);
}

/* A battle's opening: from the switch to game mode 10 until the battle's own
 * picture is up. For about a second and a half the game still shows the
 * field, then fades to black and brings the enemy in, about six seconds in
 * all (owner report, December 6, 2026: the effects dropped for a moment and
 * the start felt slow). Until the battle's own picture is up the front end
 * keeps presenting the field (fe_scene), and Confirm runs the opening fast,
 * as it does a room change. */
int fe_battle_intro(void) {
    const uint8_t *r = sh_machine_ram();
    if (r[0x51] == 10 && (st.intro_last_mode == 2 || st.intro_last_mode == 4)) st.battle_intro = 1, st.intro_phase = 0;
    if (r[0x51] != 10 || fe_battle_command_open()) st.battle_intro = 0;
    st.intro_last_mode = r[0x51];
    if (st.battle_intro && st.intro_phase < 2) {
        /* The battle's frame test accepts a dark field and the black between,
         * so follow the picture: field, then one colour, then the battle. */
        const uint32_t *p = sh_machine_argb();
        int flat = 1;
        for (int i = 1; i < 256 * 240 && flat; i++) flat = p[i] == p[0];
        if (st.intro_phase == 0 && flat) st.intro_phase = 1;
        else if (st.intro_phase == 1 && !flat) st.intro_phase = 2;
        /* The opening ends with the battle's picture: the game's first
         * message ("Grave!!") then waits for Confirm, which must reach it. */
        if (st.intro_phase == 2) st.battle_intro = 0;
    }
    return st.battle_intro;
}
/* The field's picture still shows (the room drawing and the lighting go on). */
int fe_battle_intro_field(void) { return fe_battle_intro() && st.intro_phase == 0; }
/* Not yet the battle's picture: the field, or the black after it (fe_scene keeps the field's layout). */
int fe_battle_intro_before(void) { return fe_battle_intro() && st.intro_phase < 2; }
void fe_battle_intro_reset(void) { st.battle_intro = 0; st.intro_last_mode = -1; st.intro_phase = 0; }

/* Does the settings file name this key ("key=" at a line's start)? */
static int settings_file_names(const char *key) {
    FILE *f = sh_fopen(fe.settings_path, "rb");
    if (!f) return 0;
    char line[256];
    size_t n = strlen(key);
    int found = 0;
    while (!found && fgets(line, sizeof(line), f))
        found = !strncmp(line, key, n) && line[n] == '=';
    fclose(f);
    return found;
}

/* No settings file of the game's own yet: the window starts with the Modern
 * preset (main.c). A file the game did not write (it has no "version" line),
 * such as the settings RecompLauncher's page writes before the first start,
 * still counts as a first start, and keeps the settings it names. */
int fe_first_start(void) { return st.first_start; }
void fe_first_start_preset(void) {
    if (!st.first_start) return;
    FeSettings modern = fe.s;
    fe_settings_preset(&modern, FE_PRESET_MODERN);
    for (int i = 0; i < fe_setting_field_count; i++) {
        const FeSettingField *d = &fe_setting_fields[i];
        int *to = (int *)((char *)&fe.s + d->offset), *from = (int *)((char *)&modern + d->offset);
        if (*to != *from && !settings_file_names(d->key)) *to = *from;
    }
    fe_settings_changed();
}

int fe_setting(const char *key) {
    if (!strcmp(key, "preset")) return fe_settings_preset_of(&fe.s);
    if (!strcmp(key, "aspect")) return fe.s.display_mode ? (fe.s.safe_full ? 2 : 1) : 0;
    int *v = fe_setting_ptr(&fe.s, key);
    return v ? *v : -1;
}

int fe_binding(const char *id, int pad, int index) {
    for (int a = 0; a < ACT_COUNT; a++)
        if (!strcmp(fe_actions[a].id, id)) return pad ? fe.s.bind[a].pad : fe.s.bind[a].key[index & 1];
    return -2;
}

int fe_fullscreen(void) { return fe.s.fullscreen; }
int fe_tv_aspect(void) { return fe.s.tv_aspect; }
void fe_request(int r) { st.requests |= r; }
int fe_take_requests(void) { int r = st.requests; st.requests = 0; return r; }

/* ---- Battery ---- */

static void battery_sync(void) {
    uint8_t now[8192];
    char error[512];
    if (!st.battery_path[0] || !sh_machine_battery(now)) return;
    if (st.battery_known && !memcmp(now, st.battery, sizeof(now))) return;
    if (sh_battery_store(st.battery_path, now, error, sizeof(error))) {
        memcpy(st.battery, now, sizeof(now));
        st.battery_known = 1;
    } else fe_notice(error);
}

static void saves_sync(void) {
    battery_sync();
    fe_map_sync();
}

/* ---- Save slots ---- */

/* SHMETA1 slots predate the map; SHMETA2 adds the map's visited record. */
#define META_MAGIC "SHMETA2"
#define META_V1_BYTES (8 + 8 + 1 + 1 + 8 + 64 * 60 * 4)
#define META_BYTES (META_V1_BYTES + FE_MAP_RECORD)

const char *fe_slot_name(int slot, char *out, size_t len) {
    if (slot == 0) snprintf(out, len, "Quick");
    else snprintf(out, len, "Slot %d", slot);
    return out;
}

static void slot_file(int slot, const char *ext, char *out, size_t len) {
    char name[16];
    if (slot == 0) snprintf(name, sizeof(name), "quick");
    else snprintf(name, sizeof(name), "slot%d", slot);
    if (!strcmp(ext, "state")) sh_state_path(fe.data_dir, name, out, len);
    else snprintf(out, len, "%s/states/%s.%s", fe.data_dir, name, ext);
}

/* The game's name tiles (the removed browser player's nameGlyph) as ASCII. */
static char name_char(uint8_t t) {
    static const char upper[] = "ABCD.FGHIJKLMNOPQRSTUVWXYE", lower[] = "abcdefghijklmnopqr";
    if (t >= 0xa0 && t < 0xba) return upper[t - 0xa0];
    if (t >= 0xba && t <= 0xcb) return lower[t - 0xba];
    if (t >= 0xd0 && t <= 0xd7) return "stuvwxyz"[t - 0xd0];
    if (t == 0xf0) return 'Z';
    if (t >= 0xe4 && t <= 0xed) return (char)('0' + t - 0xe4);
    return t == 0xff ? ' ' : '?';
}

static void active_actor(char out[8], int *room) {
    uint8_t cart[8192];
    static const char *const fallback[5] = {"Kazuo", "Akiko", "Taro", "Asuka", "Emi"};
    *room = sh_machine_ram()[0x4b];
    snprintf(out, 8, "?");
    if (!sh_machine_battery(cart)) return;
    unsigned id = cart[0x179];
    if (id >= 5) return;
    int len = 0;
    for (int i = 0; i < 6; i++) out[len++] = name_char(cart[0x128 + id * 6 + i]);
    while (len && out[len - 1] == ' ') len--;
    out[len] = 0;
    if (!len || strchr(out, '?')) snprintf(out, 8, "%s", fallback[id]);
}

void fe_slots_refresh(void) {
    for (int s = 0; s < FE_SLOTS; s++) {
        FeSlotInfo *info = &st.slots[s];
        char path[1200];
        memset(info, 0, sizeof(*info));
        slot_file(s, "state", path, sizeof(path));
        FILE *f = sh_fopen(path, "rb");
        if (!f) continue;
        fclose(f);
        info->used = 1;
        snprintf(info->date, sizeof(info->date), "Saved");
        snprintf(info->actor, sizeof(info->actor), "?");
        slot_file(s, "meta", path, sizeof(path));
        f = sh_fopen(path, "rb");
        if (!f) continue;
        static uint8_t meta[META_BYTES];
        size_t got = fread(meta, 1, sizeof(meta), f);
        fclose(f);
        if (!(got == sizeof(meta) && !memcmp(meta, META_MAGIC, 8)) && !(got == META_V1_BYTES && !memcmp(meta, "SHMETA1", 8))) continue;
        time_t when = 0;
        for (int i = 7; i >= 0; i--) when = (when << 8) | meta[8 + i];
        struct tm *tm = fe_test_clock ? gmtime(&when) : localtime(&when);
        if (tm) snprintf(info->date, sizeof(info->date), "%02d/%02d %02d:%02d", tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min);
        info->when = (int64_t)when;
        info->room = meta[16];
        info->cheats = meta[17] & 1;
        memcpy(info->actor, meta + 18, 7);
        info->actor[7] = 0;
        memcpy(info->thumb, meta + 26, sizeof(info->thumb));
    }
}

const FeSlotInfo *fe_slot_info(int slot) { return &st.slots[slot < 0 || slot >= FE_SLOTS ? 0 : slot]; }

int fe_slot_save(int slot, char *message, size_t message_len) {
    char path[1200], name[16], error[300];
    uint8_t *state;
    size_t len;
    fe_slot_name(slot, name, sizeof(name));
    if (!sh_machine_save(&state, &len, error, sizeof(error))) { snprintf(message, message_len, "%s", error); return 0; }
    slot_file(slot, "state", path, sizeof(path));
    int ok = sh_state_write(path, state, len, error, sizeof(error));
    free(state);
    if (!ok) {
        fprintf(stderr, "%s\n", error);
        snprintf(message, message_len, "Could not save %s. Check disk space.", name);
        return 0;
    }
    /* Thumbnail, time, room and character. Cosmetic: a failure here keeps the state. */
    static uint8_t meta[META_BYTES];
    memset(meta, 0, sizeof(meta));
    memcpy(meta, META_MAGIC, 8);
    uint64_t when = fe_test_clock ? (uint64_t)fe_test_clock : (uint64_t)time(NULL);
    for (int i = 0; i < 8; i++) meta[8 + i] = (uint8_t)(when >> (8 * i));
    char actor[8];
    int room;
    active_actor(actor, &room);
    meta[16] = (uint8_t)room;
    meta[17] = (uint8_t)(st.cheated || fe_cheat_flags() ? 1 : 0);   /* "cheats used" */
    memcpy(meta + 18, actor, 8);
    const uint32_t *src = sh_machine_argb();
    uint32_t *thumb = (uint32_t *)(meta + 26);
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < 64; x++) {
            unsigned r = 0, g = 0, b = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    uint32_t p = src[(y * 4 + j) * 256 + x * 4 + i];
                    r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255;
                }
            uint32_t v = 0xff000000u | ((r / 16) << 16) | ((g / 16) << 8) | (b / 16);
            memcpy(&thumb[y * 64 + x], &v, 4);
        }
    fe_map_record_get(meta + META_V1_BYTES);
    slot_file(slot, "meta", path, sizeof(path));
    if (recomp_atomic_file_store(path, meta, sizeof(meta)) != 1)
        snprintf(message, message_len, "Saved to %s. Its preview could not be written.", name);
    else snprintf(message, message_len, "Saved to %s.", name);
    fe_slots_refresh();
    return 1;
}

static unsigned raw_buttons(void);

/* The map record a slot was saved with. 0 for a slot from before the map. */
static int slot_record(int slot, uint8_t out[FE_MAP_RECORD]) {
    char path[1200];
    static uint8_t meta[META_BYTES];
    slot_file(slot, "meta", path, sizeof(path));
    FILE *f = sh_fopen(path, "rb");
    if (!f) return 0;
    size_t got = fread(meta, 1, sizeof(meta), f);
    fclose(f);
    if (got != sizeof(meta) || memcmp(meta, META_MAGIC, 8)) return 0;
    memcpy(out, meta + META_V1_BYTES, FE_MAP_RECORD);
    return 1;
}

int fe_slot_load(int slot, char *message, size_t message_len) {
    st.title_done = 0;
    st.start_pulse = 0;
    char path[1200], name[16], error[300];
    uint8_t *state;
    size_t len;
    fe_slot_name(slot, name, sizeof(name));
    slot_file(slot, "state", path, sizeof(path));
    if (!sh_state_read(path, &state, &len, error, sizeof(error))) {
        fprintf(stderr, "Load %s: %s (%s)\n", name, error, path);
        snprintf(message, message_len, "%s: %s", name, error);
        return 0;
    }
    int ok = sh_machine_restore(state, len, error, sizeof(error));
    free(state);
    if (!ok) { snprintf(message, message_len, "%s: %s", name, error); return 0; }
    uint8_t record[FE_MAP_RECORD];
    fe_map_record_set(slot_record(slot, record) ? record : NULL);
    /* A load at the title by another way than the title menu (quick load)
     * leaves the title: so does its menu. A state at the title brings it back. */
    if (fe_menu_title()) fe_menu_hide();
    st.cheated = fe_slot_info(slot)->cheats;
    fe_battle_reset();
    fe_inventory_reset();
    fe_battle_intro_reset();
    fe_sound_reset();
    st.suppress = raw_buttons();
    st.confirm_pulse = 0;
    st.last_room = -1;
    st.requests |= FE_REQ_AUDIO_RESET;
    saves_sync();
    snprintf(message, message_len, "Loaded %s.", name);
    return 1;
}

/* ---- Menu open and close ---- */

static void close_map(void);

static void open_menu(void) {
    if (fe_menu_visible()) return;
    if (fe_map_visible()) close_map();
    fe_menu_show(st.now);
    fe_ui_sound(UI_OPEN);
    st.confirm_pulse = 0;
    st.nav_held = -1;
    st.requests |= FE_REQ_AUDIO_RESET;
    saves_sync();
}

/* The map replaces plain pause: it freezes the game the same way. */
static void open_map(void) {
    fe_map_show();
    fe.paused = 1;
    fe_ui_sound(UI_OPEN);
    st.nav_held = -1;
    st.requests |= FE_REQ_AUDIO_RESET;
    saves_sync();
}

static void close_map(void) {
    fe_map_hide();
    fe.paused = 0;
    fe_ui_sound(UI_CLOSE);
    st.suppress = raw_buttons();
    st.nav_held = -1;
    st.requests |= FE_REQ_AUDIO_RESET;
}

int fe_map_open(void) { return fe_map_visible(); }

void fe_close_menu(void) {
    fe_menu_hide();
    fe_ui_sound(UI_CLOSE);
    st.suppress = raw_buttons();
    st.nav_held = -1;
    st.requests |= FE_REQ_AUDIO_RESET;
}

int fe_menu_open(void) { return fe_menu_visible(); }
int fe_paused(void) { return fe.paused; }

/* ---- Input ---- */

static int key_bound(int action, int sc) {
    return sc > 0 && (fe.s.bind[action].key[0] == sc || fe.s.bind[action].key[1] == sc);
}
static int pad_held(int b) { return b >= 0 && b < FE_PAD_COUNT && st.pad[b]; }

static unsigned raw_buttons(void) {
    unsigned b = 0;
    for (int a = 0; a < ACT_COUNT; a++) {
        if (!fe_actions[a].nes) continue;
        const FeBinding *x = &fe.s.bind[a];
        if ((x->key[0] && st.keys[x->key[0]]) || (x->key[1] && st.keys[x->key[1]]) || pad_held(x->pad))
            b |= fe_actions[a].nes;
    }
    return b | (unsigned)st.stick;
}

/* ---- Next character: tap for the next one, hold for the wheel ---- */
#define WHEEL_HOLD_MS 300.0

static void wheel_close(void) {
    st.wheel_open = 0;
    st.suppress = raw_buttons();
    st.requests |= FE_REQ_AUDIO_RESET;
}

static void wheel_step(int delta) {
    for (int i = 1; i <= 5; i++) {
        int id = (st.wheel_sel + 5 + i * delta) % 5;
        if (st.wheel_mask & (1u << id)) { st.wheel_sel = id; fe_ui_sound(UI_MOVE); return; }
    }
}

static void wheel_pick(int id) {
    if (id >= 0 && id < 5 && (st.wheel_mask & (1u << id)) && id != st.wheel_sel) { st.wheel_sel = id; fe_ui_sound(UI_MOVE); }
}

/* Releasing the Next character input: a tap switches to the next character,
 * a release with the wheel open takes the selected one. */
static void switch_release(void) {
    int was_open = st.wheel_open, cancelled = st.sw_cancel;
    st.sw_held = 0; st.sw_cancel = 0;
    if (cancelled) return;
    if (was_open) {
        wheel_close();
        if (st.wheel_sel != sh_active_actor()) {
            if (sh_choose_actor((unsigned)st.wheel_sel)) fe_ui_sound(UI_CONFIRM);
            else fe_notice("That character cannot take over now.");
        }
        return;
    }
    sh_shortcut(1);
}

int fe_wheel_open(void) { return st.wheel_open; }
int fe_wheel_selection(void) { return st.wheel_open ? st.wheel_sel : -1; }

static void game_action(int a) {
    char message[300];
    switch (a) {
    case ACT_MENU: open_menu(); return;
    case ACT_PAUSE: if (fe_map_visible()) close_map(); else open_map(); return;
    case ACT_QUICK_SAVE: fe_slot_save(0, message, sizeof(message)); fe_notice(message); return;
    case ACT_QUICK_LOAD: fe_slot_load(0, message, sizeof(message)); fe_notice(message); return;
    case ACT_FAST_FORWARD: if (fe.s.ff_toggle) st.ff_on = !st.ff_on; return;
    default: break;
    }
    if (fe.paused) return;
    switch (a) {
    case ACT_CONFIRM:
        /* During a room change (game mode 5), Confirm skips ahead: the same
         * frames run fast, with no input, so the result is identical. */
        if (sh_machine_ram()[0x51] == 5 || (sh_machine_ram()[0x51] == 10 && fe_battle_intro())) { st.skip = 1; return; }
        st.confirm_pulse = 1; sh_confirm_press(); break;
    case ACT_SWITCH:
        if (!sh_wheel_ready()) { sh_shortcut(1); break; }   /* reports why it cannot */
        st.sw_held = 1; st.sw_pad = st.press_pad; st.sw_code = st.press_code; st.sw_since = st.now; st.sw_cancel = 0;
        break;
    case ACT_ITEMS: sh_shortcut(2); break;
    case ACT_INVITE: sh_shortcut(3); break;
    case ACT_LOOK: sh_shortcut(4); break;
    case ACT_CHOOSE1: case ACT_CHOOSE2: case ACT_CHOOSE3: case ACT_CHOOSE4: case ACT_CHOOSE5:
        if (!sh_choose_actor((unsigned)(a - ACT_CHOOSE1))) fe_notice("That character cannot take over now.");
        break;
    }
}

static int key_nav(int sc) {
    switch (sc) {   /* fixed keys first: a bad remap cannot lock the menu */
    case 82: return NAV_UP;
    case 81: return NAV_DOWN;
    case 80: return NAV_LEFT;
    case 79: return NAV_RIGHT;
    case 40: case 88: return NAV_CONFIRM;
    case 42: return NAV_BACK;
    case 41: return NAV_CLOSE;
    case 29: return NAV_TAB_PREV;
    case 6: return NAV_TAB_NEXT;
    case 21: return NAV_RESET;
    }
    static const int dirs[4] = {ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT};
    for (int i = 0; i < 4; i++) if (key_bound(dirs[i], sc)) return NAV_UP + i;
    if (key_bound(ACT_CONFIRM, sc)) return NAV_CONFIRM;
    if (key_bound(ACT_BACK, sc)) return NAV_BACK;
    if (key_bound(ACT_MENU, sc)) return NAV_CLOSE;
    return -1;
}

static int pad_nav(int b) {
    switch (b) {
    case FE_PAD_UP: return NAV_UP;
    case FE_PAD_DOWN: return NAV_DOWN;
    case FE_PAD_LEFT: return NAV_LEFT;
    case FE_PAD_RIGHT: return NAV_RIGHT;
    case FE_PAD_A: return NAV_CONFIRM;
    case FE_PAD_B: return NAV_BACK;
    case FE_PAD_LB: return NAV_TAB_PREV;
    case FE_PAD_RB: return NAV_TAB_NEXT;
    case FE_PAD_Y: return NAV_RESET;
    }
    if (b == fe.s.bind[ACT_CONFIRM].pad) return NAV_CONFIRM;
    if (b == fe.s.bind[ACT_BACK].pad) return NAV_BACK;
    if (b == fe.s.bind[ACT_MENU].pad) return NAV_CLOSE;
    return -1;
}

static int wheel_key(int sc) {
    if (sc == 41 || key_bound(ACT_BACK, sc)) { wheel_close(); st.sw_cancel = 1; fe_ui_sound(UI_BACK); return 1; }
    if (key_bound(ACT_UP, sc) || key_bound(ACT_LEFT, sc)) { wheel_step(-1); return 1; }
    if (key_bound(ACT_DOWN, sc) || key_bound(ACT_RIGHT, sc)) { wheel_step(1); return 1; }
    for (int i = 0; i < 5; i++) if (key_bound(ACT_CHOOSE1 + i, sc)) { wheel_pick(i); return 1; }
    return 1;   /* everything else waits until the wheel closes */
}

void fe_key(int sc, int down, int repeat) {
    if (sc <= 0 || sc >= 512) return;
    st.keys[sc] = (uint8_t)(down != 0);
    if (!down) {
        if (st.sw_held && !st.sw_pad && sc == st.sw_code) switch_release();
        return;
    }
    if (st.wheel_open && !(st.sw_held && !st.sw_pad && sc == st.sw_code)) { wheel_key(sc); return; }
    if (!repeat) fe.last_pad = 0;
    if (sc == 68 && !repeat) {   /* F11 */
        fe.s.fullscreen ^= 1;
        fe_settings_changed();
        return;
    }
    if (fe_menu_visible()) {
        if (fe_menu_capturing()) { if (!repeat) fe_menu_capture(0, sc); return; }
        int nav = key_nav(sc);
        if (nav < 0 || (repeat && nav > NAV_RIGHT)) return;
        fe_menu_nav(nav);
        return;
    }
    if (fe_map_visible()) {
        int nav = key_nav(sc);
        if (repeat && !(nav >= NAV_UP && nav <= NAV_RIGHT)) return;
        if (key_bound(ACT_PAUSE, sc)) { close_map(); return; }
        if (sc == 41 || key_bound(ACT_MENU, sc)) { open_menu(); return; }
        if (nav == NAV_BACK || nav == NAV_CONFIRM) close_map();
        else if (nav >= 0) fe_map_nav(nav);
        return;
    }
    if (repeat) return;
    if (sc == 41) { open_menu(); return; }   /* Escape always opens the menu */
    st.press_pad = 0; st.press_code = sc;
    for (int a = 0; a < ACT_COUNT; a++) if (key_bound(a, sc)) { game_action(a); return; }
}

static void pad_press(int b) {
    fe.last_pad = 1;
    if (fe_menu_visible()) {
        if (fe_menu_capturing()) { fe_menu_capture(1, b); return; }
        int nav = pad_nav(b);
        if (nav < 0) return;
        fe_menu_nav(nav);
        if (nav <= NAV_RIGHT) { st.nav_held = nav; st.nav_next = st.now + 350; }
        return;
    }
    if (fe_map_visible()) {
        if (b == fe.s.bind[ACT_PAUSE].pad) { close_map(); return; }
        if (b == fe.s.bind[ACT_MENU].pad) { open_menu(); return; }
        int nav = pad_nav(b);
        if (nav == NAV_BACK || nav == NAV_CONFIRM || nav == NAV_CLOSE) close_map();
        else if (nav >= 0) {
            fe_map_nav(nav);
            if (nav <= NAV_RIGHT) { st.nav_held = nav; st.nav_next = st.now + 350; }
        }
        return;
    }
    if (st.wheel_open) {
        if (b == FE_PAD_B || b == fe.s.bind[ACT_BACK].pad) { wheel_close(); st.sw_cancel = 1; fe_ui_sound(UI_BACK); }
        else if (b == FE_PAD_UP || b == FE_PAD_LEFT) wheel_step(-1);
        else if (b == FE_PAD_DOWN || b == FE_PAD_RIGHT) wheel_step(1);
        return;
    }
    st.press_pad = 1; st.press_code = b;
    for (int a = 0; a < ACT_COUNT; a++) if (fe.s.bind[a].pad == b) { game_action(a); return; }
}

void fe_pad_button(int b, int down) {
    if (b < 0 || b >= FE_PAD_COUNT) return;
    int was = st.pad[b];
    st.pad[b] = (uint8_t)(down != 0);
    if (down && !was) pad_press(b);
    if (!down && was && st.sw_held && st.sw_pad && b == st.sw_code) switch_release();
    if (!down && st.nav_held >= 0 && pad_nav(b) == st.nav_held) st.nav_held = -1;
}

void fe_pad_axis(int axis, int value) {
    if (axis < 0 || axis > 5) return;
    st.axis[axis] = value;
    if (axis >= 4) {   /* triggers as buttons */
        int b = axis == 4 ? FE_PAD_LT : FE_PAD_RT, on = st.pad[b] ? value > 9000 : value > 16000;
        if (on != st.pad[b]) fe_pad_button(b, on);
        return;
    }
    /* Left stick with hysteresis, so drift near the centre never counts. */
    int x = st.axis[0], y = st.axis[1], bits = 0;
    int hold = 10000, press = 16000;
    if (y < -((st.stick & 8) ? hold : press)) bits |= 8;
    if (y > ((st.stick & 4) ? hold : press)) bits |= 4;
    if (x < -((st.stick & 2) ? hold : press)) bits |= 2;
    if (x > ((st.stick & 1) ? hold : press)) bits |= 1;
    int fresh = bits & ~st.stick;
    st.stick = bits;
    if (st.wheel_open && (long)x * x + (long)y * y > 16000L * 16000L) {
        double angle = atan2((double)x, (double)-y);   /* 0 at the top, clockwise */
        int seat = ((int)lround(angle * 5 / (2 * 3.14159265358979)) + 5) % 5;
        wheel_pick(seat);
        fe.last_pad = 1;
        return;
    }
    if (!fresh) {
        if (st.nav_held >= 0 && !(bits & nes_dirs[st.nav_held])) {
            int pad_dir = FE_PAD_UP + st.nav_held;
            if (!st.pad[pad_dir]) st.nav_held = -1;
        }
        return;
    }
    fe.last_pad = 1;
    if ((fe_menu_visible() && !fe_menu_capturing()) || fe_map_visible()) {
        for (int i = 0; i < 4; i++)
            if (fresh & nes_dirs[i]) {
                if (fe_menu_visible()) fe_menu_nav(NAV_UP + i); else fe_map_nav(NAV_UP + i);
                st.nav_held = i; st.nav_next = st.now + 350; break;
            }
    }
}

void fe_pad_connected(int connected, int family) {
    fe.pad_present = connected;
    if (connected) fe.pad_family_detected = family;
    if (!connected) {
        memset(st.pad, 0, sizeof(st.pad));
        st.stick = 0;
        st.axis[0] = st.axis[1] = 0;
    }
}

void fe_focus(int focused) {
    if (focused) return;
    memset(st.keys, 0, sizeof(st.keys));
    memset(st.pad, 0, sizeof(st.pad));
    st.stick = 0;
    st.nav_held = -1;
    if (st.wheel_open) wheel_close();
    st.sw_held = 0;
    if (fe.s.focus_pause && !fe_menu_visible() && !fe_map_visible()) open_menu();
}

void fe_update(double now_ms) {
    st.now = now_ms;
    if (st.sw_held && !st.wheel_open && !fe_menu_visible() && now_ms - st.sw_since >= WHEEL_HOLD_MS) {
        if (sh_wheel_ready()) {
            st.wheel_open = 1;
            st.wheel_mask = sh_roster();
            st.wheel_sel = sh_active_actor();
            st.requests |= FE_REQ_AUDIO_RESET;
            fe_ui_sound(UI_OPEN);
        } else { st.sw_held = 0; }
    }
    if (st.notice_fresh) { st.notice_until = now_ms + (strlen(st.notice) > 40 ? 4500 : 2600); st.notice_fresh = 0; }
    fe_menu_update(now_ms);
    if ((fe_menu_visible() || fe_map_visible()) && st.nav_held >= 0 && now_ms >= st.nav_next) {
        int still = st.pad[FE_PAD_UP + st.nav_held] || (st.stick & nes_dirs[st.nav_held]);
        if (still) {
            if (fe_menu_visible()) fe_menu_nav(NAV_UP + st.nav_held); else fe_map_nav(NAV_UP + st.nav_held);
            st.nav_next = now_ms + (fe_menu_visible() ? 90 : 150);
        } else st.nav_held = -1;
    }
}

/* ---- The title menu ----
 *
 * The game's title answers only Start. Start runs game mode 2 ($05:AB17),
 * which continues the game save when there is one and otherwise starts a new
 * game (the name entry, $CBED). Its test: the work area's save flag $617B is
 * set (the Save command sets it, $DA9A), the save area carries the signature
 * at $7FFB-$7FFD (the three bytes at $05:AB44, read from the player's ROM),
 * and the 16-bit sum of $7100-$7FFD ($03:BF8F) equals $7FFE/$7FFF. A new
 * game replaces the save area with one whose flag is clear as soon as its
 * name entry starts, so a game that was never saved has no Continue.
 *
 * The title menu chooses the game's own branch: Continue and New game both
 * press Start. New game over a save first clears $617B, so the test fails as
 * it would with no save; that flag is the only value written. Continue with
 * no game save loads the newest save state instead. */
static int save_area_valid(const uint8_t *cart) {
    const uint8_t *prg = fe_room_prg();
    if (!prg) return 0;
    for (int i = 0; i < 3; i++)
        if (cart[0x1ffb + i] != prg[5 * 0x4000 + 0x2b44 + i]) return 0;
    unsigned sum = 0;
    for (int a = 0x1100; a < 0x1ffe; a++) sum += cart[a];
    return (sum & 0xffff) == (unsigned)(cart[0x1ffe] | cart[0x1fff] << 8);
}

/* Start at the title would continue the game's save. */
int fe_title_game_save(void) {
    uint8_t cart[8192];
    return sh_machine_battery(cart) && cart[0x17b] && save_area_valid(cart);
}

/* The most recently written save state, or -1. */
int fe_title_newest_slot(void) {
    int best = -1;
    for (int s = 0; s < FE_SLOTS; s++)
        if (st.slots[s].used && (best < 0 || st.slots[s].when > st.slots[best].when)) best = s;
    return best;
}

int fe_title_can_continue(void) { return fe_title_game_save() || fe_title_newest_slot() >= 0; }

int fe_title_continue(char *message, size_t len) {
    message[0] = 0;
    if (fe_title_game_save()) {
        st.start_pulse = 1;
        st.title_done = 1;
        return 1;
    }
    int s = fe_title_newest_slot();
    if (s < 0) { snprintf(message, len, "Nothing to continue yet."); return 0; }
    return fe_slot_load(s, message, len);
}

void fe_title_new_game(void) {
    if (fe_title_game_save()) sh_machine_poke(0x617b, 0);
    st.start_pulse = 1;
    st.title_done = 1;
}

/* The pause menu's Reset: the game's own Save ends with "Hold RESET to
 * save the data", and its Continue is at the title. */
int fe_reset(char *message, size_t len) {
    char error[300];
    saves_sync();
    if (!sh_machine_reset(error, sizeof(error))) { snprintf(message, len, "%s", error); return 0; }
    fe_battle_intro_reset();
    fe_sound_reset();
    st.title_done = 0;
    st.start_pulse = 0;
    st.skip = 0;
    st.cheated = 0;
    st.requests |= FE_REQ_AUDIO_RESET;
    message[0] = 0;
    return 1;
}

static void title_after_frame(void) {
    const uint8_t *r = sh_machine_ram();
    if (!(r[0x50] == 0 && r[0x51] == 1)) { st.title_done = 0; return; }
    /* $52=1: the title is drawn and waits for Start ($02:BAA9). */
    if (r[0x52] != 1 || st.title_done || st.start_pulse || !fe.s.title_menu || fe_menu_visible() || fe_map_visible()) return;
    st.title_done = 1;
    fe_slots_refresh();
    fe_menu_show_title(st.now);
    st.nav_held = -1;
}

/* ---- Frames ---- */

/* The title menu does not pause: the game waits at its title, with its music. */
int fe_running(void) { return (!fe_menu_visible() || fe_menu_title()) && !fe.paused && !st.wheel_open; }

static int ff_held(void) {
    const FeBinding *b = &fe.s.bind[ACT_FAST_FORWARD];
    return (b->key[0] && st.keys[b->key[0]]) || (b->key[1] && st.keys[b->key[1]]) || pad_held(b->pad);
}
int fe_speed(void) {
    static const int speeds[4] = {2, 3, 4, 8};
    if (!fe_running()) return 1;
    fe_battle_intro();   /* follows the game mode from frame to frame */
    if (st.skip) {
        if (sh_machine_ram()[0x51] == 5 || (sh_machine_ram()[0x51] == 10 && fe_battle_intro())) return 16;   /* skipping a room change or a battle's opening */
        st.skip = 0;
    }
    int on = fe.s.ff_toggle ? st.ff_on : ff_held();
    return on ? speeds[fe.s.ff_speed & 3] : 1;
}

void fe_frame(void) {
    unsigned raw = raw_buttons();
    st.suppress &= raw;
    unsigned buttons = raw & ~st.suppress;
    if (st.confirm_pulse) buttons |= 128;
    st.confirm_pulse = 0;
    const uint8_t *before = sh_machine_ram();
    if (st.skip) buttons &= ~128u;   /* the skip passes no input */
    /* The redesigned battle's command bar is one row: Left and Right reach
     * the game as its own Up and Down, which step its cursor through the
     * same order (battle.c). A direction already held when the bar appears
     * waits for its release. */
    int command = fe_battle_command_open() && fe_battle_frame(), bar = command && st.battle_fit;
    if (bar && !st.bar_open) { st.suppress |= raw & 3u; buttons &= ~(raw & 3u); }
    st.bar_open = command;
    if (bar) {
        unsigned lr = buttons & 3u;
        buttons &= ~3u;
        if (lr & 2) buttons |= 8;
        if (lr & 1) buttons |= 4;
    }
    /* The inventory's columns: Down on a column's last row stays there
     * (the game would go on to the next column's top; inventory.c). */
    if (fe_inventory_active(st.inv_fit) && fe_inventory_block_down()) buttons &= ~4u;
    /* The title screen only answers Start; Confirm starts the game there too. */
    if (before[0x50] == 0 && before[0x51] == 1 && (buttons & 128)) buttons |= 16;
    /* Behind the title menu the game gets no input, then one Start. */
    if (fe_menu_visible()) buttons = 0;
    if (st.start_pulse) { buttons = 16; st.start_pulse = 0; }
    fe_sound_before();
    sh_machine_frame(buttons);
    const int16_t *pcm;
    size_t n = sh_machine_audio(&pcm);
    if (n > 2048) n = 2048;
    memcpy(st.audio, pcm, n * sizeof(int16_t));
    fe_sound_after(st.audio, n);   /* the music under effects (sound.c) */
    int gain = fe.s.mute || fe_speed() > 1 ? 0 : fe.s.volume;   /* fast-forward is silent, as in the browser */
    for (size_t i = 0; i < n; i++) st.audio[i] = (int16_t)(st.audio[i] * gain / 10);
    st.audio_n = n;
    fe_map_after_frame();
    fe_battle_after_frame();
    fe_inventory_after_frame();
    title_after_frame();
    if (fe_cheat_flags()) st.cheated = 1;
    if (++st.frames % 30 == 0) saves_sync();
    switch (sh_notice()) {
    case 1: fe_notice("No adjacent character can join this group."); break;
    case 2: fe_notice("No other character is available."); break;
    case 4: fe_notice("Shortcuts work in the field, between steps."); break;
    }
    const uint8_t *ram = sh_machine_ram();
    if (ram[0x51] == 2 && ram[0x4b] != st.last_room) {
        if (fe.s.room_hints && sh_dark_field()) fe_notice("Use the Dining Room's Wax Candle in Items to light the floor.");
        st.last_room = ram[0x4b];
    }
}

size_t fe_audio(const int16_t **samples) {
    *samples = st.audio;
    size_t n = st.audio_n;
    st.audio_n = 0;
    return n;
}

/* ---- Prompts ---- */

int fe_confirm_glyph(int *is_pad) {
    *is_pad = fe.last_pad;
    return *is_pad ? fe.s.bind[ACT_CONFIRM].pad : fe.s.bind[ACT_CONFIRM].key[0];
}

/* Ported from the removed browser player (promptAt): named state plus the drawn window. */
static int prompt_scene(int *row) {
    const uint8_t *r = sh_machine_ram(), *t = sh_machine_ciram();
    if (r[0xc8] && r[0xc9] == 4 && !r[0xe7] && r[0x307] == 80 && t[18 * 32 + 6] == 0xfb && t[27 * 32 + 25] == 0xfb)
        return 1;   /* dialogue waits for Confirm */
    if (r[0x88] == 1 && r[0x8a] && !r[0xc8] && r[0xc2] == 0 && r[0x89] < 7 &&
        t[2 * 32 + 22] == 0xfb && t[4 * 32 + 24] == 0xaf && t[16 * 32 + 24] == 0xb0) {
        *row = r[0x89];
        return 2;   /* command window */
    }
    return 0;
}

static void draw_prompt(void) {
    st.prompt_on = 0;
    if (!fe.s.prompts || fe_menu_visible()) return;
    int row = 0, scene = prompt_scene(&row), is_pad;
    if (!scene) return;
    int code = fe_confirm_glyph(&is_pad);
    if (is_pad ? code < 0 : code <= 0) return;
    uint32_t small[40 * 14];
    FeCanvas c;
    int gw = fe_input_glyph_width(is_pad, code, fe_family()), w = gw + 2, h = 14;
    if (w > 40) return;
    fe_canvas_from(&c, small, w, h);
    fe_fill(&c, 0, 0, w, h, fe_color(C_BLACK));
    fe_input_glyph(&c, 1, 1, is_pad, code, fe_family());
    int s = fe.s.ui_large ? 2 : 1, x, y;
    if (scene == 2) {
        y = 32 + 16 * row - 3;   /* centred on the row's text */
        x = 239;
        if (x + w * s > 256) x = 176 - w * s;
    } else {
        /* On the box's bottom border, just left of its corner tile. */
        x = 196 - w * s;
        y = 221 - (h * s) / 2;
    }
    for (int j = 0; j < h * s; j++)
        for (int i = 0; i < w * s; i++)
            if (x + i >= 0 && x + i < 256 && y + j >= 0 && y + j < 240)
                st.picture[(y + j) * 256 + x + i] = small[(j / s) * w + i / s];
    st.prompt_on = 1;
    st.prompt_x = x; st.prompt_y = y; st.prompt_w = w * s; st.prompt_h = h * s;
}

int fe_prompt_rect(int *x, int *y, int *w, int *h) {
    *x = st.prompt_x; *y = st.prompt_y; *w = st.prompt_w; *h = st.prompt_h;
    return st.prompt_on;
}

const uint32_t *fe_picture(void) {
    memcpy(st.picture, fe.s.steady_sprites ? sh_machine_field_argb() : sh_machine_argb(), sizeof(st.picture));
    if (fe.s.font) fe_font_picture(st.picture, fe.s.font);
    if (fe.s.tool_icons) fe_draw_tool_icons(st.picture);
    draw_prompt();
    return st.picture;
}

/* The game's picture with the sides for the layout: black, or in a battle the
 * widened corridor (wide.c). */
const uint32_t *fe_wide_picture(const FeLayout *l) {
    const uint32_t *pic = fe_picture();
    st.clear = 0xff000000u;
    fe_room_clear();
    if (l->pic_w <= 256) {
        if (fe.s.lighting) fe_light(st.picture, 256, 0);
        return pic;
    }
    if (st.wide_w != l->pic_w || !st.wide) {
        free(st.wide);
        st.wide = malloc((size_t)l->pic_w * 240 * 4);
        st.wide_w = st.wide ? l->pic_w : 0;
        if (!st.wide) return pic;
    }
    int pw = l->pic_w, e = l->pic_e;
    for (int y = 0; y < 240; y++) {
        uint32_t *row = st.wide + (size_t)y * pw;
        for (int x = 0; x < e; x++) row[x] = 0xff000000u;
        memcpy(row + e, pic + y * 256, 256 * 4);
        for (int x = e + 256; x < pw; x++) row[x] = 0xff000000u;
    }
    int scene = fe_scene(sh_machine_ram());
    if ((scene == SCENE_FIELD || scene == SCENE_FIELD_WINDOW) && fe.s.wide_rooms && !fe_room_extend(st.wide, pw, e, pic, 1)) {
        /* The room could not be drawn this frame: black sides, as without it. */
        for (int y = 0; y < 240; y++) {
            uint32_t *row = st.wide + (size_t)y * pw;
            for (int x = 0; x < e; x++) row[x] = 0xff000000u;
            memcpy(row + e, pic + y * 256, 256 * 4);
            for (int x = e + 256; x < pw; x++) row[x] = 0xff000000u;
        }
    }
    if (fe.s.lighting) fe_light(st.wide, pw, e + fe_room_shift());
    if (fe_inventory_active(st.inv_fit)) {
        /* The inventory: the game's windows stay out, and the field behind
         * the panel is dimmed to 35% and half desaturated. */
        for (size_t i = 0; i < (size_t)pw * 240; i++) {
            uint32_t v = st.wide[i];
            int r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255, l = (r * 77 + g * 150 + b * 29) >> 8;
            r = (r + l) * 35 / 200; g = (g + l) * 35 / 200; b = (b + l) * 35 / 200;
            st.wide[i] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
    } else fe_room_paste_windows(st.wide, pw);
    if (scene == SCENE_BATTLE) {
        uint32_t bg = fe_battle_extend(st.wide, pw, e);
        if (bg) st.clear = bg;
        if (bg && l->battle) {
            /* The redesign: the game's windows give way to the centre
             * window, and the wall fades toward the frame's edges. */
            for (int y = BATTLE_WINDOWS_ROW; y < 240; y++)
                for (int x = 0; x < pw; x++) st.wide[(size_t)y * pw + x] = bg;
            fe_battle_fade(st.wide, pw, e);
        }
    }
    return st.wide;
}

uint32_t fe_clear_color(void) { return st.clear; }

/* ---- Layout and overlay ---- */

/* Window pixels needed for the playfield at zoom z and both panels at UI scale u. */
static double wide_need(double z, int u) {
    return 256.0 * z + 2.0 * (FE_PANEL_W + FE_PANEL_MARGIN + FE_PANEL_GAP) * u;
}

void fe_layout(int ww, int wh, FeLayout *o) {
    memset(o, 0, sizeof(*o));
    if (ww < 1) ww = 1;
    if (wh < 1) wh = 1;
    int ah = fe.s.tv_aspect ? 192 : 240;
    double z = 0;
    int u = 1, extra = fe.s.ui_large ? 1 : 0;
    o->wide = fe.s.display_mode == 1;
    /* The safe area: a centred 16:9 region, or the whole frame. The panels
     * sit in it in Widescreen, and beside the 4:3 picture too where the
     * window has room (owner request, December 6, 2026). */
    o->safe_w = fe.s.safe_full || (long)ww * 9 <= (long)wh * 16 ? ww : wh * 16 / 9;
    o->safe_x = (ww - o->safe_w) / 2;
    o->panels = fe.s.party_panels;
    if (fe.s.integer_scale) {
        int zmax = ww / 256 < wh / ah ? ww / 256 : wh / ah;
        if (zmax >= 1) {
            z = zmax;
            /* Whole steps smaller until both panels fit beside the playfield in
             * the safe area, at the UI scale (world scale, or one more). */
            if (o->panels) {
                /* ...but never below two thirds of the full size: on a narrow
                 * window the panels give way instead. */
                int least = (2 * zmax + 2) / 3, found = 0;
                /* Large UI is one step bigger where that fits, else world scale. */
                for (int e = extra; e >= 0 && !found; e--) {
                    int zi = zmax;
                    while (zi >= least && wide_need(zi, zi + e) > o->safe_w) zi--;
                    if (zi >= least && zi >= 1) { z = zi; u = zi + e; found = 1; }
                }
                if (!found) o->panels = 0;
            }
        }
    }
    if (!z) {
        z = (double)ww / 256 < (double)wh / ah ? (double)ww / 256 : (double)wh / ah;
        if (o->panels) {
            if (extra && wide_need(z, (int)z + 1) > o->safe_w) extra = 0;   /* Large where it fits */
            for (int i = 0; i < 3; i++) {
                u = (int)z + extra;
                if (u < 1) u = 1;
                if (wide_need(z, u) > o->safe_w) z = (o->safe_w - 2.0 * (FE_PANEL_W + FE_PANEL_MARGIN + FE_PANEL_GAP) * u) / 256.0;
            }
            double full = (double)ww / 256 < (double)wh / ah ? (double)ww / 256 : (double)wh / ah;
            if (z < full * 2 / 3 || wide_need(z, u) > o->safe_w + 1) {
                o->panels = 0;
                z = (double)ww / 256 < (double)wh / ah ? (double)ww / 256 : (double)wh / ah;
            }
        }
    }
    int w = (int)(256 * z), h = (int)(ah * z);
    o->game_w = w; o->game_h = h;
    o->game_x = (ww - w) / 2; o->game_y = (wh - h) / 2;
    /* Wide: picture columns out to both window edges, at the playfield's scale. */
    o->pic_e = o->wide ? (int)(((long)o->game_x * 256 + w - 1) / w) : 0;
    if (o->pic_e > 4096) o->pic_e = 4096;
    o->pic_w = 256 + 2 * o->pic_e;
    st.side_fit = 0;
    if (o->wide && !o->panels) {
        /* Without the party panels the playfield keeps its full size. The
         * inventory follows the world's scale (one more with Large UI) as far
         * as it fits (December 6, 2026: it was drawn at one window pixel per
         * UI pixel). The map and Controls panels, which have settings of
         * their own, take the largest scale up to that at which they fit
         * beside the playfield, and give way where none does. */
        int ui = (int)z + extra, inv = ui, side = ui;
        if (ui < 1) ui = inv = side = 1;
        while (inv > 1 && (ww / inv < 464 || wh / inv < 232)) inv--;
        while (side > 1 && wide_need(z, side) > o->safe_w + 1) side--;
        st.side_fit = wide_need(z, side) <= o->safe_w + 1;
        u = fe_inventory_active(1) ? inv : side;
    }
    if (o->wide || o->panels) {
        o->hud_scale = u;
        o->hud_w = ww / u; o->hud_h = wh / u;
        o->hud_x = (ww - o->hud_w * u) / 2; o->hud_y = (wh - o->hud_h * u) / 2;
    }
    /* The redesigned battle needs both panels and the centre window side by
     * side in the safe area (640 UI pixels), and the corridor's 112 rows, a
     * gap and the window stacked in the height. Then, during a battle, the
     * picture moves up so that block is centred (owner mockup, December 5,
     * 2026). Elsewhere, or where it does not fit, nothing changes. */
    st.battle_fit = 0;
    if (o->wide && o->panels) {
        int block = BATTLE_VIEW_ROWS * h / 240 + (8 + FE_BATTLE_H) * u;
        int across = 2 * (FE_PANEL_MARGIN + FE_PANEL_W + 8) + FE_BATTLE_W;
        st.battle_fit = o->safe_w / u >= across && block <= wh - 2 * u;
        if (st.battle_fit && fe_battle_frame()) {
            int gy = (wh - block) / 2 - BATTLE_VIEW_TOP * h / 240;
            o->game_y = gy > 0 ? gy : 0;
            o->battle = 1;
        }
    }
    /* The inventory panel (inventory.c): 448 by 216 UI pixels at most, in
     * Widescreen only. */
    st.inv_fit = o->wide && o->hud_scale && o->hud_w >= 464 && o->hud_h >= 232;
    /* The menu's pixel grid: 8 px text stays at least 1/30 of the window
     * height when the window is 720 px or taller (docs/frontend.md). */
    int target = fe.s.ui_large ? 180 : 240, least = fe.s.ui_large ? 152 : 184;
    int s = (wh + target - 1) / target;
    if (wh / s < least) s = wh / least;
    if (s < 1) s = 1;
    int widest = ww / 296;
    if (widest < 1) widest = 1;
    if (s > widest) s = widest;
    o->canvas_scale = s;
    o->canvas_w = ww / s; o->canvas_h = wh / s;
    o->canvas_x = (ww - o->canvas_w * s) / 2; o->canvas_y = (wh - o->canvas_h * s) / 2;
}

static void draw_notice(FeCanvas *c) {
    if (!st.notice[0] || st.now >= st.notice_until) return;
    /* Top left, at most 200 px wide: clear of the command window (x 176+)
     * at 4:3 and of the dialogue box at the bottom. */
    int max_chars = ((c->w - 16 < 200 ? c->w - 16 : 200) - 24) / 8;
    char lines[4][48];
    int count = 0, longest = 0;
    const char *p = st.notice;
    while (*p && count < 4) {
        int len = (int)strlen(p), take = len;
        if (take > max_chars) {
            take = max_chars;
            while (take > 0 && p[take] != ' ') take--;
            if (!take) take = max_chars;
        }
        if (take > 47) take = 47;
        memcpy(lines[count], p, (size_t)take);
        lines[count][take] = 0;
        if (take > longest) longest = take;
        count++;
        p += take;
        while (*p == ' ') p++;
    }
    int w = 24 + 8 * longest, h = 16 + 16 * count;
    w = (w + 7) & ~7;
    int x = 8, y = 8;
    fe_window(c, x, y, w, h);
    for (int i = 0; i < count; i++) fe_text(c, x + 12, y + 12 + 16 * i, lines[i], fe_color(C_WHITE));
}

int fe_current_scene(void) { return fe_scene(sh_machine_ram()); }

int fe_panel_rect(int element, int *x, int *y, int *w, int *h) {
    if (element < 0 || element >= EL_COUNT || !st.panel_on[element]) return 0;
    *x = st.panel_rect[element][0]; *y = st.panel_rect[element][1];
    *w = st.panel_rect[element][2]; *h = st.panel_rect[element][3];
    return 1;
}

/* The party panels, placed by the scene table in the safe area. Shown only
 * in classified scenes; anything else keeps the plain composition. */
const uint32_t *fe_hud(const FeLayout *l) {
    memset(st.panel_on, 0, sizeof(st.panel_on));
    if (fe_inventory_active(st.inv_fit)) {
        /* The inventory replaces the game's Item windows; the party panels
         * step back while it is up. */
        int w = l->hud_w, h = l->hud_h;
        if (w != st.hud_w || h != st.hud_h || !st.hud) {
            free(st.hud);
            st.hud = malloc((size_t)w * h * 4);
            st.hud_w = w; st.hud_h = h;
            if (!st.hud) { st.hud_w = st.hud_h = 0; return NULL; }
        }
        memset(st.hud, 0, (size_t)w * h * 4);
        FeCanvas c;
        fe_canvas_from(&c, st.hud, w, h);
        int iw = fe_inventory_width(), ih = fe_inventory_height(), u = l->hud_scale;
        int x = (w - iw) / 2, y = (h - ih) / 2;
        fe_draw_inventory(&c, x, y);
        st.panel_on[EL_INVENTORY] = 1;
        st.panel_rect[EL_INVENTORY][0] = l->hud_x + x * u; st.panel_rect[EL_INVENTORY][1] = l->hud_y + y * u;
        st.panel_rect[EL_INVENTORY][2] = iw * u; st.panel_rect[EL_INVENTORY][3] = ih * u;
        return st.hud;
    }
    /* Life and Tool are the party panels; the map panel and the Controls
     * hints have settings of their own and show in Widescreen without the
     * party panels too (December 6, 2026, owner report). */
    if (!l->panels && !(st.side_fit && l->hud_scale && ((fe.s.map_panel && fe_map_panel_available()) || fe.s.control_hints)))
        return NULL;
    const SceneLayout *scene = fe_scene_layout(fe_scene(sh_machine_ram()));
    if (!scene->rule_count) return NULL;
    int w = l->hud_w, h = l->hud_h, u = l->hud_scale;
    if (w != st.hud_w || h != st.hud_h || !st.hud) {
        free(st.hud);
        st.hud = malloc((size_t)w * h * 4);
        st.hud_w = w; st.hud_h = h;
        if (!st.hud) { st.hud_w = st.hud_h = 0; return NULL; }
    }
    memset(st.hud, 0, (size_t)w * h * 4);
    FeCanvas c;
    fe_canvas_from(&c, st.hud, w, h);
    int safe0 = (l->safe_x - l->hud_x + u - 1) / u, safe1 = (l->safe_x + l->safe_w - l->hud_x) / u;
    int mid = (l->game_y + l->game_h / 2 - l->hud_y) / u;
    if (l->battle) {
        /* The redesigned battle: the centre window under the corridor, Life
         * and Tool raised beside it over the wall's bottom rows. */
        int vb = (l->game_y + BATTLE_VIEW_BOTTOM * l->game_h / 240 - l->hud_y + u - 1) / u;
        int top = vb - FE_BATTLE_RAISE, cy = vb + 8;
        if (top < 8) top = 8;
        int lx = safe0 + FE_PANEL_MARGIN, tx = safe1 - FE_PANEL_MARGIN - FE_PANEL_W;
        int cx = (safe0 + safe1) / 2 - FE_BATTLE_W / 2;
        int lh = fe_life_height(), room = (h - 8 - top) & ~7;
        int th = fe_tool_height_within(room);
        if (th > room) th = room;
        fe_draw_life(&c, lx, top, 1);
        fe_draw_tool(&c, tx, top, room, 1);
        fe_draw_battle(&c, cx, cy, st.picture);
        int rects[3][5] = {{EL_LIFE, lx, top, FE_PANEL_W, lh}, {EL_TOOL, tx, top, FE_PANEL_W, th},
                           {EL_BATTLE, cx, cy, FE_BATTLE_W, FE_BATTLE_H}};
        for (int i = 0; i < 3; i++) {
            int e = rects[i][0];
            st.panel_on[e] = 1;
            st.panel_rect[e][0] = l->hud_x + rects[i][1] * u; st.panel_rect[e][1] = l->hud_y + rects[i][2] * u;
            st.panel_rect[e][2] = rects[i][3] * u; st.panel_rect[e][3] = rects[i][4] * u;
        }
        return st.hud;
    }
    for (int i = 0; i < scene->rule_count; i++) {
        const LayoutRule *r = &scene->rules[i];
        if ((r->element == EL_LIFE || r->element == EL_TOOL) && !l->panels) continue;
        if (r->element == EL_HINTS && !fe.s.control_hints) continue;
        if (r->element == EL_MAP && (!fe.s.map_panel || !fe_map_panel_available())) continue;
        int pw = FE_PANEL_W, ph = r->element == EL_LIFE ? fe_life_height() : r->element == EL_TOOL ? fe_tool_height()
                                 : r->element == EL_MAP ? fe_map_panel_height() : fe_hints_height();
        if (ph > h - 16) ph = (h - 16) & ~7;
        int left = r->anchor == ANCHOR_LEFT_CENTER || r->anchor == ANCHOR_LEFT_TOP || r->anchor == ANCHOR_LEFT_BOTTOM ||
                   r->anchor == ANCHOR_LEFT_WINDOWS;
        int beside = r->anchor == ANCHOR_LEFT_WINDOWS || r->anchor == ANCHOR_RIGHT_WINDOWS;
        int x = left ? safe0 + r->margin : safe1 - r->margin - pw;
        int top = (l->game_y - l->hud_y) / u, bottom = (l->game_y + l->game_h - l->hud_y) / u;
        int y = r->anchor == ANCHOR_LEFT_TOP || r->anchor == ANCHOR_RIGHT_TOP ? top
              : r->anchor == ANCHOR_LEFT_BOTTOM || r->anchor == ANCHOR_RIGHT_BOTTOM ? bottom - ph
              : r->anchor == ANCHOR_RIGHT_FOOT ? h - 8 - ph
              : beside ? (l->game_y + BATTLE_WINDOWS_ROW * l->game_h / 240 - l->hud_y + u - 1) / u : mid - ph / 2;
        /* Beside the battle windows Tool takes the room down to the foot;
         * Life keeps its height and rises if it must. */
        if (beside && r->element == EL_TOOL && y + ph > h - 8) ph = (h - 8 - y) & ~7;
        /* The map sits under Tool: it takes the room left down to the
         * window's foot, at most its full height. Tool grows with the items
         * carried, and a full-width safe area on a wide window makes UI
         * pixels larger, so where that leaves less than 64 the map moves
         * under Life, at the left foot, and the Controls hints give way to
         * it (the player turned the map on; the hints are on by default).
         * Where neither fits, it gives way. */
        if (r->element == EL_MAP) {
            int under = st.panel_on[EL_TOOL]
                ? (st.panel_rect[EL_TOOL][1] - l->hud_y + st.panel_rect[EL_TOOL][3]) / u + 8 : 8;
            int room = h - 8 - under;
            if (room < 64 && st.panel_on[EL_LIFE]) {
                under = (st.panel_rect[EL_LIFE][1] - l->hud_y) / u + fe_life_height() + 8;
                room = h - 8 - under;
                x = safe0 + r->margin;
            }
            if (room < ph) ph = room & ~7;
            if (ph < 64) continue;
            y = h - 8 - ph;
        }
        if (y < 8) y = 8;
        if (y + ph > h - 8) y = h - 8 - ph;
        /* Below Life only when it clears it; otherwise the hints give way. */
        if (r->element == EL_HINTS && st.panel_on[EL_LIFE] && y < (st.panel_rect[EL_LIFE][1] - l->hud_y) / u + fe_life_height() + 8) continue;
        if (r->element == EL_HINTS && st.panel_on[EL_MAP] && st.panel_rect[EL_MAP][0] == l->hud_x + x * u) continue;   /* the map took its place */
        if (r->element == EL_LIFE) fe_draw_life(&c, x, y, 0);
        else if (r->element == EL_TOOL) fe_draw_tool(&c, x, y, ph, 0);
        else if (r->element == EL_MAP) fe_draw_map_panel(&c, x, y, pw, ph, st.now);
        else fe_draw_hints(&c, x, y);
        st.panel_on[r->element] = 1;
        st.panel_rect[r->element][0] = l->hud_x + x * u; st.panel_rect[r->element][1] = l->hud_y + y * u;
        st.panel_rect[r->element][2] = pw * u;
        st.panel_rect[r->element][3] = (r->element == EL_TOOL ? (fe_tool_height_within(ph) < ph ? fe_tool_height_within(ph) : ph) : ph) * u;
    }
    return st.hud;
}

/* CRT over the panels (owner, December 6, 2026: the CRT "doesn't affect
 * the UI elements of our making like battle UI or party panels"). With the
 * panels on, the filter takes the whole window at the playfield's pixel
 * grid: the picture, extended to the window's edges in the clear colour,
 * with the HUD (panels and the battle screen) drawn in at each cell's
 * centre, so the tube covers all of it. Menus stay on top, unfiltered. */
const uint32_t *fe_crt_source(const FeLayout *l, const uint32_t *pic, const uint32_t *hud, int ww, int wh, FeCrtSource *o) {
    float cw = (float)l->game_w / 256.0f, ch = (float)l->game_h / 240.0f;
    if (cw <= 0 || ch <= 0) return NULL;
    float ox = (float)l->game_x - (float)l->pic_e * cw;   /* window x of the picture's column 0 */
    int left = ox > 0 ? (int)ceilf(ox / cw) : 0;
    float right_room = (float)ww - (ox + (float)l->pic_w * cw);
    int right = right_room > 0 ? (int)ceilf(right_room / cw) : 0;
    int top = l->game_y > 0 ? (int)ceilf((float)l->game_y / ch) : 0;
    float below = (float)(wh - l->game_y - l->game_h);
    int bottom = below > 0 ? (int)ceilf(below / ch) : 0;
    int w = left + l->pic_w + right, h = top + 240 + bottom;
    size_t n = (size_t)w * h;
    if (st.crt_len < n) {
        uint32_t *b = realloc(st.crt, n * 4);
        if (!b) return NULL;
        st.crt = b;
        st.crt_len = n;
    }
    for (int y = 0; y < h; y++) {
        uint32_t *row = st.crt + (size_t)y * w;
        int py = y - top;
        if (py < 0 || py >= 240) {
            for (int x = 0; x < w; x++) row[x] = st.clear;
            continue;
        }
        for (int x = 0; x < left; x++) row[x] = st.clear;
        memcpy(row + left, pic + (size_t)py * l->pic_w, (size_t)l->pic_w * 4);
        for (int x = left + l->pic_w; x < w; x++) row[x] = st.clear;
    }
    o->w = w; o->h = h;
    o->x = ox - (float)left * cw;
    o->y = (float)l->game_y - (float)top * ch;
    o->cw = cw; o->ch = ch;
    if (!hud) return st.crt;
    int u = l->hud_scale;
    for (int y = 0; y < h; y++) {
        int hy = (int)floorf((o->y + ((float)y + 0.5f) * ch - (float)l->hud_y) / (float)u);
        if (hy < 0 || hy >= l->hud_h) continue;
        const uint32_t *hrow = hud + (size_t)hy * l->hud_w;
        uint32_t *row = st.crt + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            int hx = (int)floorf((o->x + ((float)x + 0.5f) * cw - (float)l->hud_x) / (float)u);
            if (hx < 0 || hx >= l->hud_w) continue;
            uint32_t s = hrow[hx];
            if (s >> 24) row[x] = s | 0xff000000u;
        }
    }
    return st.crt;
}

const uint32_t *fe_overlay(const FeLayout *l) {
    int w = l->canvas_w, h = l->canvas_h;
    int menu = fe_menu_visible(), notice = st.notice[0] && st.now < st.notice_until;
    if (!menu && !fe_map_visible() && !notice && !st.wheel_open) return NULL;
    if (w != st.overlay_w || h != st.overlay_h || !st.overlay) {
        free(st.overlay);
        st.overlay = malloc((size_t)w * h * 4);
        st.overlay_w = w; st.overlay_h = h;
        if (!st.overlay) { st.overlay_w = st.overlay_h = 0; return NULL; }
    }
    memset(st.overlay, 0, (size_t)w * h * 4);
    FeCanvas c;
    fe_canvas_from(&c, st.overlay, w, h);
    if (menu) {
        int s = l->canvas_scale;
        fe_menu_game_rect((l->game_x - l->canvas_x) / s, (l->game_y - l->canvas_y) / s, l->game_w / s, l->game_h / s);
        fe_menu_draw(&c, st.now);
    }
    else if (st.wheel_open) fe_draw_wheel(&c, st.wheel_sel, st.wheel_mask, sh_active_actor());
    else if (fe_map_visible()) fe_map_draw(&c, st.now);
    if (!menu) draw_notice(&c);
    return st.overlay;
}

void fe_compose(int ww, int wh, uint32_t *out) {
    FeLayout l;
    fe_layout(ww, wh, &l);
    const uint32_t *pic = fe_wide_picture(&l);
    for (int i = 0; i < ww * wh; i++) out[i] = st.clear;
    /* Nearest, as the host draws it: columns pic_e..pic_e+255 cover the game
     * rectangle exactly, and the rest continue at the same scale. */
    for (int y = 0; y < l.game_h; y++) {
        const uint32_t *row = pic + (size_t)(y * 240 / l.game_h) * l.pic_w;
        uint32_t *dst = out + (l.game_y + y) * ww;
        for (int x = 0; x < ww; x++) {
            long rel = x - l.game_x;
            long col = (rel >= 0 ? rel * 256 / l.game_w : -((-rel * 256 + l.game_w - 1) / l.game_w)) + l.pic_e;
            if (col >= 0 && col < l.pic_w) dst[x] = row[col];
        }
    }
    const uint32_t *hud = fe_hud(&l);
    if (hud) {
        int u = l.hud_scale;
        for (int y = 0; y < l.hud_h * u; y++)
            for (int x = 0; x < l.hud_w * u; x++) {
                uint32_t src = hud[(y / u) * l.hud_w + x / u];
                if (src >> 24) out[(l.hud_y + y) * ww + l.hud_x + x] = src | 0xff000000u;
            }
    }
    const uint32_t *ov = fe_overlay(&l);
    if (!ov) return;
    int s = l.canvas_scale;
    for (int y = 0; y < l.canvas_h * s; y++)
        for (int x = 0; x < l.canvas_w * s; x++) {
            uint32_t src = ov[(y / s) * l.canvas_w + x / s];
            unsigned a = src >> 24;
            if (!a) continue;
            uint32_t *d = &out[(l.canvas_y + y) * ww + l.canvas_x + x];
            unsigned r = ((src >> 16 & 255) * a + (*d >> 16 & 255) * (255 - a)) / 255;
            unsigned g = ((src >> 8 & 255) * a + (*d >> 8 & 255) * (255 - a)) / 255;
            unsigned b = ((src & 255) * a + (*d & 255) * (255 - a)) / 255;
            *d = 0xff000000u | (r << 16) | (g << 8) | b;
        }
}

/* ---- Lifetime ---- */

int fe_init(const FeConfig *cfg, char *error, size_t error_len) {
    memset(&st, 0, sizeof(st));
    memset(&fe, 0, sizeof(fe));
    st.nav_held = -1;
    st.last_room = -1;
    snprintf(fe.data_dir, sizeof(fe.data_dir), "%s", cfg->data_dir);
    snprintf(fe.settings_path, sizeof(fe.settings_path), "%s/settings.ini", cfg->data_dir);
    if (cfg->launcher && *cfg->launcher) {
        snprintf(fe.launcher, sizeof(fe.launcher), "%s", cfg->launcher);
        fe.launcher_known = 1;
    }
    if (cfg->battery_path) snprintf(st.battery_path, sizeof(st.battery_path), "%s", cfg->battery_path);
    if (cfg->battery) { memcpy(st.battery, cfg->battery, 8192); st.battery_known = 1; }
    if (!cfg->image || cfg->image_len < 16 + 262144) { snprintf(error, error_len, "The front end needs the patched cartridge."); return 0; }
    fe_font_load(cfg->image, cfg->image_len);
    fe_items_load(cfg->image, cfg->image_len);
    fe_map_load(cfg->image, cfg->image_len);
    fe_room_load(cfg->image, cfg->image_len);
    fe_sound_reset();
    if (st.battery_path[0]) {   /* <hash>.sav -> <hash>.map */
        char map_path[1100];
        snprintf(map_path, sizeof(map_path), "%s", st.battery_path);
        char *dot = strrchr(map_path, '.');
        if (dot && !strcmp(dot, ".sav")) strcpy(dot, ".map");
        else snprintf(map_path, sizeof(map_path), "%s.map", st.battery_path);
        fe_map_record_open(map_path);
    } else fe_map_record_open(NULL);
    char message[200];
    st.first_start = !settings_file_names("version");
    fe_settings_load(fe.settings_path, &fe.s, message, sizeof(message));
    if (message[0]) fe_notice(message);
    st.last_volume = fe.s.volume;
    sh_fast_text(fe.s.fast_text);
    sh_cheats(fe_cheat_flags());
    fe_slots_refresh();
    return 1;
}

void fe_shutdown(void) {
    saves_sync();
    free(st.overlay);
    st.overlay = NULL;
    free(st.hud);
    st.hud = NULL;
    st.hud_w = st.hud_h = 0;
    st.overlay_w = st.overlay_h = 0;
}
