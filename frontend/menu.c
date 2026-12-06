/* The in-game menu: one panel over the dimmed, frozen game.
 *
 * At the title the same menu opens as the title menu (Continue, New game,
 * Load state, Options, Quit): a compact list under the game's logo, with the
 * title running behind it. Its Options and Load state are the pages below.
 *
 * Pause list -> Save state | Load state | Settings (tabs) -> Remap controls
 *            -> Controls (legend) | Quit
 * Depth is at most two levels below the pause list. Left and Right change a
 * value in place; Confirm only opens a page or runs an action. Destructive
 * actions ask first with the focus on Cancel. See AGENTS.md "Menu design" and
 * docs/frontend.md. */
#include <stdio.h>
#include <string.h>
#include "fe_internal.h"

enum { P_PAUSE, P_SAVE, P_LOAD, P_SETTINGS, P_REMAP, P_LEGEND, P_TITLE, P_COUNT };
enum { R_ACTION, R_SUB, R_CHOICE, R_SLIDER, R_BIND, R_SLOT, R_INFO, R_TEXT };
enum { CMD_RESUME, CMD_SAVE, CMD_LOAD, CMD_SETTINGS, CMD_LEGEND, CMD_QUIT, CMD_REMAP, CMD_RESET_ALL, CMD_GIVE, CMD_WARP, CMD_UNLOCK, CMD_CONTINUE, CMD_NEW_GAME, CMD_RESET };
enum { M_NONE, M_CONFIRM, M_CAPTURE };
enum { ASK_QUIT, ASK_RESET_ALL, ASK_OVERWRITE, ASK_SWAP, ASK_NEW_GAME, ASK_RESET };
enum { TAB_DISPLAY, TAB_AUDIO, TAB_CONTROLS, TAB_GAMEPLAY, TAB_ACCESS, TAB_CHEATS, TAB_COUNT };
#define CAPTURE_MS 5000.0
#define FADE_MS 120.0
#define MAX_ROWS 32

typedef struct {
    int kind, id, enabled;
    const char *label, *help, *key;
    const char *const *choices;
    int count;
    char text[32];
} Row;

static const char *const page_names[P_COUNT] = {"pause", "save", "load", "settings", "remap", "legend", "title"};
static const char *const page_titles[P_COUNT] = {"Paused", "Save state", "Load state", "Settings", "Remap controls", "Controls", ""};
static const char *const tab_names[TAB_COUNT] = {"Display", "Audio", "Controls", "Gameplay", "Access", "Cheats"};
/* The Cheats tab is there only once Gameplay, Cheats is Shown. */
static int tab_count(void) { return fe.s.cheats_menu ? TAB_COUNT : TAB_CHEATS; }

static const char *const off_on[] = {"Off", "On"};
static const char *const window_modes[] = {"Windowed", "Fullscreen"};
static const char *const label_sets[] = {"Auto", "Xbox", "PlayStation", "Switch"};
static const char *const text_speeds[] = {"Normal", "Fast"};
static const char *const ui_scales[] = {"Default", "Large"};
static const char *const ff_modes[] = {"Hold", "Toggle"};
static const char *const ff_speeds[] = {"2x", "3x", "4x", "8x"};
static const char *const font_styles[] = {"Original", "Clear", "Thin"};
static const char *const hidden_shown[] = {"Hidden", "Shown"};
static const char *const presets[] = {"Modern", "Classic", "Custom"};
static const char *const aspects[] = {"4:3", "Widescreen", "Ultrawide"};
static const char *const item_menus[] = {"Classic", "Modern"};

typedef struct { int kind; const char *label, *key; const char *const *choices; int count; const char *help; int cmd; } SettingRow;
static const SettingRow tabs[TAB_COUNT][16] = {
    [TAB_DISPLAY] = {
        {R_CHOICE, "Preset", "preset", presets, 3, "Modern: all remaster features. Classic: original."},
        {R_CHOICE, "Aspect ratio", "aspect", aspects, 3, "Ultrawide spreads the panels to the edges."},
        {R_CHOICE, "Window", "fullscreen", window_modes, 2, "Play in a window or fullscreen."},
        {R_CHOICE, "VSync", "vsync", off_on, 2, "Even motion, in step with the display."},
        {R_CHOICE, "Lighting", "lighting", off_on, 2, "Room moods, glow and soft shadows."},
        {R_CHOICE, "CRT", "crt", off_on, 2, "A picture tube: scanlines, glow, a mask and a curve."},
        {R_CHOICE, "Party panels", "party_panels", off_on, 2, "Life and Tool beside the playfield."},
        {R_CHOICE, "Map panel", "map_panel", off_on, 2, "The current floor beside the playfield."},
        {R_CHOICE, "Tool icons", "tool_icons", off_on, 2, "Icons beside names in the game's windows."},
        {R_CHOICE, "Item menu", "item_menu", item_menus, 2, "Modern: one inventory panel. Classic: the game's."},
    },
    [TAB_AUDIO] = {
        {R_SLIDER, "Volume", "volume", NULL, 11, "Game volume. A tone previews it."},
        {R_CHOICE, "Mute", "mute", off_on, 2, "Turn all game sound off."},
        {R_CHOICE, "Music under effects", "layered_sound", off_on, 2, "Music plays on under sound effects."},
        {R_CHOICE, "Menu sounds", "ui_sounds", off_on, 2, "Blips when moving through menus."},
    },
    [TAB_CONTROLS] = {
        {R_CHOICE, "Button labels", "labels", label_sets, 4, "Glyphs for your controller type."},
        {R_SUB, "Remap controls", NULL, NULL, 0, "Set keys and buttons per action.", CMD_REMAP},
        {R_ACTION, "Reset controls", NULL, NULL, 0, "Restore every default binding.", CMD_RESET_ALL},
    },
    [TAB_GAMEPLAY] = {
        {R_CHOICE, "Text speed", "fast_text", text_speeds, 2, "Fast prints each page at once."},
        {R_CHOICE, "Pause unfocused", "focus_pause", off_on, 2, "Open this menu on switching away."},
        {R_CHOICE, "Room hints", "room_hints", off_on, 2, "A tip when a room needs a light."},
        {R_CHOICE, "Title menu", "title_menu", off_on, 2, "Continue, New game and more at the title."},
        {R_CHOICE, "Fast-forward", "ff_toggle", ff_modes, 2, "Hold the button, or press to toggle."},
        {R_CHOICE, "Forward speed", "ff_speed", ff_speeds, 4, "How fast fast-forward runs."},
        {R_CHOICE, "Cheats", "cheats_menu", hidden_shown, 2, "Shown adds a Cheats tab. Saves note cheat use."},
    },
    [TAB_ACCESS] = {
        {R_CHOICE, "Button prompts", "prompts", off_on, 2, "Show which button to press."},
        {R_CHOICE, "Control hints", "control_hints", off_on, 2, "Wide: shortcut buttons beside the playfield."},
        {R_CHOICE, "UI scale", "ui_large", ui_scales, 2, "Larger menu text and prompts."},
        {R_CHOICE, "Font", "font", font_styles, 3, "Letters in the game's text and these menus."},
    },
    [TAB_CHEATS] = {
        {R_CHOICE, "Infinite HP", "cheat_hp", off_on, 2, "Life stays full. The fallen stay fallen."},
        {R_CHOICE, "No random battles", "cheat_battles", off_on, 2, "No random encounters. Set battles still happen."},
        {R_CHOICE, "One-hit wins", "cheat_onehit", off_on, 2, "Any hit defeats the enemy."},
        {R_CHOICE, "Full Pray", "cheat_pray", off_on, 2, "Praying never uses up points."},
        {R_CHOICE, "Teleport", "cheat_room", NULL, 0x60, "Left and Right choose a room, Confirm goes there.", CMD_WARP},
        {R_CHOICE, "Give item", "cheat_item", NULL, 0x48, "Left and Right choose, Confirm gives it to the leader.", CMD_GIVE},
        {R_ACTION, "Unlock all doors", NULL, NULL, 0, "Opens every locked door in the house.", CMD_UNLOCK},
    },
};

/* A choice row's value as text: its list, or an item name for Give item. */
/* Preset and Aspect ratio are not stored: they stand for several settings. */
static int virtual_value(const char *key) {
    if (!strcmp(key, "preset")) return fe_settings_preset_of(&fe.s);
    if (!strcmp(key, "aspect")) return fe.s.display_mode ? (fe.s.safe_full ? 2 : 1) : 0;
    return -1;
}

static const char *choice_text(const char *const *choices, const char *key, char *buf, size_t len) {
    int vv = virtual_value(key), v = vv >= 0 ? vv : *fe_setting_ptr(&fe.s, key);
    if (choices) return choices[v];
    if (!strcmp(key, "cheat_room")) {
        const char *area = fe_map_room_area(v);
        snprintf(buf, len, "%s %02X", area[0] ? area : "Room", v);
        return buf;
    }
    fe_item_name(v, buf, len);
    if (!buf[0]) snprintf(buf, len, "#%02X", v);
    return buf;
}

static struct {
    int open, page, tab, modal, title;
    int focus[P_COUNT], scroll[P_COUNT], tab_focus[TAB_COUNT], tab_scroll[TAB_COUNT];
    int ask, ask_arg, ask_choice;
    char ask_text[64];
    const char *ask_yes;
    int capture_action, swap_pad, swap_code;
    double now, opened_at, capture_until, blink_from;
} m;

static int quit_to_launcher(void) { return fe.launcher_known; }

static int build_rows(Row *rows) {
    int n = 0;
    if (m.tab >= tab_count()) m.tab = TAB_GAMEPLAY;   /* Cheats was hidden while open */
    memset(rows, 0, sizeof(Row) * MAX_ROWS);
    switch (m.page) {
    case P_PAUSE: {
        static const struct { int kind, cmd; const char *label, *help; } items[] = {
            {R_ACTION, CMD_RESUME, "Resume", "Return to the game."},
            {R_SUB, CMD_SAVE, "Save state", "Keep this moment in a slot."},
            {R_SUB, CMD_LOAD, "Load state", "Continue from a saved state."},
            {R_SUB, CMD_SETTINGS, "Settings", "Display, audio, controls, more."},
            {R_SUB, CMD_LEGEND, "Controls", "See every key and button."},
            {R_ACTION, CMD_RESET, "Reset", "Back to the title. Battery save kept."},
            {R_ACTION, CMD_QUIT, NULL, NULL},
        };
        for (unsigned i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
            Row *r = &rows[n++];
            r->kind = items[i].kind; r->id = items[i].cmd; r->enabled = 1;
            r->label = items[i].label; r->help = items[i].help;
        }
        rows[n - 1].label = quit_to_launcher() ? "Quit to launcher" : "Quit game";
        rows[n - 1].help = "Close the game. Battery save kept.";
        break;
    }
    case P_TITLE: {
        static const struct { int kind, cmd; const char *label, *help; } items[] = {
            {R_ACTION, CMD_CONTINUE, "Continue", NULL},
            {R_ACTION, CMD_NEW_GAME, "New game", "Start from the beginning."},
            {R_SUB, CMD_LOAD, "Load state", "Continue from a saved state."},
            {R_SUB, CMD_SETTINGS, "Options", "Display, audio, controls, more."},
            {R_ACTION, CMD_QUIT, NULL, "Close the game."},
        };
        for (unsigned i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
            if (items[i].cmd == CMD_CONTINUE && !fe_title_can_continue()) continue;
            if (items[i].cmd == CMD_LOAD && fe_title_newest_slot() < 0) continue;   /* no save states yet */
            Row *r = &rows[n++];
            r->kind = items[i].kind; r->id = items[i].cmd; r->enabled = 1;
            r->label = items[i].label; r->help = items[i].help;
            if (items[i].cmd == CMD_CONTINUE) r->help = fe_title_game_save() ? "Continue the game's save." : "Load the newest save state.";
            if (items[i].cmd == CMD_QUIT) r->label = quit_to_launcher() ? "Quit to launcher" : "Quit game";
        }
        break;
    }
    case P_SAVE: case P_LOAD:
        for (int s = 0; s < FE_SLOTS; s++) {
            const FeSlotInfo *info = fe_slot_info(s);
            if (m.page == P_LOAD && !info->used) continue;
            Row *r = &rows[n++];
            r->kind = R_SLOT; r->id = s; r->enabled = 1;
            fe_slot_name(s, r->text, sizeof(r->text));
            r->label = r->text;
        }
        if (!n) {
            rows[0].kind = R_TEXT; rows[0].label = "No save states yet."; rows[0].help = "Save a state first.";
            n = 1;
        }
        break;
    case P_SETTINGS:
        for (int i = 0; i < (int)(sizeof(tabs[0]) / sizeof(tabs[0][0])) && tabs[m.tab][i].label; i++) {
            const SettingRow *t = &tabs[m.tab][i];
            Row *r = &rows[n++];
            r->kind = t->kind; r->label = t->label; r->key = t->key; r->choices = t->choices;
            r->count = t->count; r->help = t->help; r->id = t->cmd; r->enabled = 1;
        }
        break;
    case P_REMAP:
        rows[n].kind = R_ACTION; rows[n].id = CMD_RESET_ALL; rows[n].enabled = 1;
        rows[n].label = "Reset all"; rows[n].help = "Restore every default binding.";
        n++;
        /* fall through */
    case P_LEGEND:
        for (int a = 0; a < ACT_COUNT; a++) {
            Row *r = &rows[n++];
            r->kind = m.page == P_REMAP ? R_BIND : R_INFO; r->id = a; r->enabled = 1;
            r->label = fe_actions[a].label;
            r->help = m.page == P_REMAP ? "Confirm, then press the new input." : NULL;
        }
        break;
    }
    return n;
}

static int focusable(const Row *r) { return r->enabled && r->kind != R_TEXT; }
static int *focus_ptr(void) { return m.page == P_SETTINGS ? &m.tab_focus[m.tab] : &m.focus[m.page]; }
static int *scroll_ptr(void) { return m.page == P_SETTINGS ? &m.tab_scroll[m.tab] : &m.scroll[m.page]; }

static void clamp_focus(const Row *rows, int n) {
    int *f = focus_ptr();
    if (*f >= n || *f < 0) *f = 0;
    for (int i = 0; i < n && !focusable(&rows[*f]); i++) *f = (*f + 1) % n;
}

static void go(int page) {
    m.page = page;
    m.blink_from = m.now;
    if (page == P_SAVE || page == P_LOAD) fe_slots_refresh();
}

void fe_menu_show(double now_ms) {
    memset(&m.modal, 0, sizeof(m.modal));
    m.open = 1; m.modal = M_NONE; m.now = now_ms; m.opened_at = now_ms; m.blink_from = now_ms; m.title = 0;
    m.page = P_PAUSE; m.focus[P_PAUSE] = 0;
}
/* The title menu opens on Continue when there is something to continue. */
void fe_menu_show_title(double now_ms) {
    fe_menu_show(now_ms);
    m.title = 1;
    m.page = P_TITLE;
    m.focus[P_TITLE] = 0;
}
int  fe_menu_title(void) { return m.open && m.title; }
void fe_menu_hide(void) { m.open = 0; m.modal = M_NONE; m.title = 0; }
int  fe_menu_visible(void) { return m.open; }
int  fe_menu_capturing(void) { return m.open && m.modal == M_CAPTURE; }

static void ask(int what, int arg, const char *text, const char *yes) {
    m.modal = M_CONFIRM; m.ask = what; m.ask_arg = arg; m.ask_choice = 0;
    snprintf(m.ask_text, sizeof(m.ask_text), "%s", text);
    m.ask_yes = yes;
}

static void change_setting(const Row *r, int delta) {
    if (!strcmp(r->key, "preset")) {
        /* Modern and Classic; from Custom, Right is Modern and Left Classic. */
        int now = fe_settings_preset_of(&fe.s);
        fe_settings_preset(&fe.s, now == FE_PRESET_CUSTOM ? (delta > 0 ? FE_PRESET_MODERN : FE_PRESET_CLASSIC) : !now);
        fe_settings_changed();
        return;
    }
    if (!strcmp(r->key, "aspect")) {
        int next = (virtual_value("aspect") + delta + 3) % 3;
        fe.s.display_mode = next > 0;
        fe.s.safe_full = next == 2;
        fe_settings_changed();
        return;
    }
    int *v = fe_setting_ptr(&fe.s, r->key);
    if (!v) return;
    if (r->kind == R_SLIDER) {
        int next = *v + delta;
        if (next < 0 || next > r->count - 1) return;
        *v = next;
    } else if (!strcmp(r->key, "cheat_room")) {
        /* Teleport: the next real room with an open door to land at (the door
         * table's placeholders, and $36, are skipped). */
        int next = *v;
        for (int i = 0; i < r->count; i++) {
            next = (next + delta + r->count) % r->count;
            if (fe_map_room_real(next) && fe_map_warp_door(next) >= 0) break;
        }
        *v = next;
    } else if (!r->choices) {
        /* Give item: the next ID with a name in the ROM's dictionary. */
        char name[24];
        int next = *v;
        for (int i = 0; i < r->count; i++) {
            next = (next + delta + r->count) % r->count;
            if (next && fe_item_name(next, name, sizeof(name))[0]) break;
        }
        *v = next;
    } else *v = (*v + delta + r->count) % r->count;
    if (strcmp(r->key, "volume")) fe_ui_sound(UI_CHANGE);   /* volume plays its own preview */
    fe_settings_changed();
}

/* Binds code to the action. With swap, the previous owner takes the action's
 * old input; otherwise it loses this input. Refuses a change that would
 * leave the gamepad without a way into the menu. */
static int assign(int action, int is_pad, int code) {
    FeBinding next[ACT_COUNT];
    memcpy(next, fe.s.bind, sizeof(next));
    int owner = fe_binding_owner(next, is_pad, code, action);
    if (is_pad) {
        int old = next[action].pad;
        next[action].pad = (int16_t)code;
        if (owner >= 0) next[owner].pad = (int16_t)old;
    } else {
        int old = next[action].key[0];
        if (owner >= 0) {
            FeBinding *o = &next[owner];
            for (int k = 0; k < FE_KEYS; k++) if (o->key[k] == code) o->key[k] = (int16_t)(old == o->key[1 - k] ? 0 : old);
            if (!o->key[0]) { o->key[0] = o->key[1]; o->key[1] = 0; }
        }
        next[action].key[0] = (int16_t)code;
        next[action].key[1] = 0;
    }
    if (!fe_bindings_valid(next)) {
        fe_ui_sound(UI_ERROR);
        fe_notice("Keep a gamepad button for Menu.");
        return 0;
    }
    memcpy(fe.s.bind, next, sizeof(next));
    fe_settings_changed();
    return 1;
}

static void reset_action(int a) {
    if (fe_actions[a].pad >= 0) assign(a, 1, fe_actions[a].pad);
    else if (a != ACT_MENU) { fe.s.bind[a].pad = -1; }
    FeBinding *b = fe.s.bind;
    for (int k = 0; k < FE_KEYS; k++) {
        int code = fe_actions[a].key[k], owner = fe_binding_owner(b, 0, code, a);
        if (owner >= 0) {
            for (int j = 0; j < FE_KEYS; j++) if (b[owner].key[j] == code) b[owner].key[j] = 0;
            if (!b[owner].key[0]) { b[owner].key[0] = b[owner].key[1]; b[owner].key[1] = 0; }
        }
        b[a].key[k] = (int16_t)code;
    }
    fe_settings_changed();
    char text[64];
    snprintf(text, sizeof(text), "%s: default restored.", fe_actions[a].label);
    fe_notice(text);
}

static void run(const Row *r) {
    char message[160];
    if (!(r->kind == R_ACTION && r->id == CMD_RESUME)) fe_ui_sound(UI_CONFIRM);
    switch (r->kind) {
    case R_SUB: case R_ACTION:
        switch (r->id) {
        case CMD_RESUME: fe_close_menu(); return;
        case CMD_SAVE: go(P_SAVE); return;
        case CMD_LOAD: go(P_LOAD); return;
        case CMD_SETTINGS: go(P_SETTINGS); return;
        case CMD_LEGEND: go(P_LEGEND); return;
        case CMD_REMAP: go(P_REMAP); return;
        case CMD_QUIT:
            ask(ASK_QUIT, 0, quit_to_launcher() ? "Quit to the launcher?" : "Quit the game?", "Quit");
            return;
        case CMD_RESET_ALL: ask(ASK_RESET_ALL, 0, "Reset every control?", "Reset"); return;
        case CMD_UNLOCK: fe_cheat_unlock(); return;
        case CMD_RESET: ask(ASK_RESET, 0, "Reset to the title?", "Reset"); return;
        case CMD_CONTINUE:
            if (fe_title_continue(message, sizeof(message))) fe_menu_hide();
            if (message[0]) fe_notice(message);
            return;
        case CMD_NEW_GAME:
            if (fe_title_game_save()) ask(ASK_NEW_GAME, 0, "Replace the game's save?", "New game");
            else { fe_title_new_game(); fe_menu_hide(); }
            return;
        }
        return;
    case R_CHOICE:
        if (r->id == CMD_GIVE) fe_cheat_give();
        if (r->id == CMD_WARP) fe_cheat_warp();
        return;
    case R_SLOT:
        if (m.page == P_SAVE) {
            if (fe_slot_info(r->id)->used) {
                char name[24], text[64];
                snprintf(text, sizeof(text), "Overwrite %s?", fe_slot_name(r->id, name, sizeof(name)));
                ask(ASK_OVERWRITE, r->id, text, "Overwrite");
            } else {
                fe_slot_save(r->id, message, sizeof(message));
                fe_notice(message);
            }
        } else {
            if (fe_slot_load(r->id, message, sizeof(message))) fe_close_menu();
            fe_notice(message);
        }
        return;
    case R_BIND:
        m.modal = M_CAPTURE; m.capture_action = r->id; m.capture_until = m.now + CAPTURE_MS;
        return;
    default: return;
    }
}

static void answer(int yes) {
    int what = m.ask, arg = m.ask_arg;
    char message[160];
    m.modal = M_NONE;
    fe_ui_sound(yes ? UI_CONFIRM : UI_BACK);
    if (!yes) return;
    switch (what) {
    case ASK_QUIT: fe_request(quit_to_launcher() ? FE_REQ_LAUNCHER : FE_REQ_QUIT); break;
    case ASK_RESET_ALL:
        fe_default_bindings(fe.s.bind);
        fe_settings_changed();
        fe_notice("Default controls restored.");
        break;
    case ASK_OVERWRITE:
        fe_slot_save(arg, message, sizeof(message));
        fe_notice(message);
        break;
    case ASK_SWAP:
        if (assign(m.capture_action, m.swap_pad, m.swap_code)) fe_notice("Bindings swapped.");
        break;
    case ASK_NEW_GAME:
        fe_title_new_game();
        fe_menu_hide();
        break;
    case ASK_RESET:
        if (fe_reset(message, sizeof(message))) fe_close_menu();
        else fe_notice(message);
        break;
    }
}

int fe_menu_capture(int is_pad, int code) {
    if (!fe_menu_capturing()) return 0;
    int a = m.capture_action;
    if (!is_pad && code == 41) { m.modal = M_NONE; fe_notice("Remapping cancelled."); return 1; }   /* Escape */
    if (!is_pad && !fe_key_bindable(code)) { fe_notice("That key cannot be bound."); return 1; }
    if (is_pad ? fe.s.bind[a].pad == code : (fe.s.bind[a].key[0] == code || fe.s.bind[a].key[1] == code)) {
        m.modal = M_NONE;
        return 1;
    }
    int owner = fe_binding_owner(fe.s.bind, is_pad, code, a);
    if (owner >= 0) {
        char text[64];
        snprintf(text, sizeof(text), "Used by %s. Swap?", fe_actions[owner].label);
        m.swap_pad = is_pad; m.swap_code = code;
        ask(ASK_SWAP, owner, text, "Swap");
        return 1;
    }
    m.modal = M_NONE;
    assign(a, is_pad, code);
    return 1;
}

void fe_menu_nav(int nav) {
    if (!m.open) return;
    m.blink_from = m.now;
    if (m.modal == M_CAPTURE) return;
    if (m.modal == M_CONFIRM) {
        if (nav == NAV_LEFT || nav == NAV_RIGHT || nav == NAV_UP || nav == NAV_DOWN) { m.ask_choice ^= 1; fe_ui_sound(UI_MOVE); }
        else if (nav == NAV_CONFIRM) answer(m.ask_choice);
        else if (nav == NAV_BACK || nav == NAV_CLOSE) answer(0);
        return;
    }
    Row rows[MAX_ROWS];
    int n = build_rows(rows);
    clamp_focus(rows, n);
    int *f = focus_ptr();
    Row *r = &rows[*f];
    switch (nav) {
    case NAV_UP: case NAV_DOWN: {
        int step = nav == NAV_UP ? -1 : 1;
        int from = *f;
        for (int i = 0; i < n; i++) {
            *f = (*f + step + n) % n;
            if (focusable(&rows[*f])) break;
        }
        if (*f != from) fe_ui_sound(UI_MOVE);
        break;
    }
    case NAV_LEFT: case NAV_RIGHT:
        if (focusable(r) && (r->kind == R_CHOICE || r->kind == R_SLIDER)) change_setting(r, nav == NAV_LEFT ? -1 : 1);
        break;
    case NAV_TAB_PREV: case NAV_TAB_NEXT:
        if (m.page == P_SETTINGS) { m.tab = (m.tab + (nav == NAV_TAB_PREV ? tab_count() - 1 : 1)) % tab_count(); fe_ui_sound(UI_TAB); }
        break;
    case NAV_CONFIRM:
        if (focusable(r)) run(r);
        break;
    case NAV_RESET:
        if (m.page == P_REMAP && r->kind == R_BIND) reset_action(r->id);
        else if (m.page == P_SETTINGS && r->key) {
            for (int i = 0; i < fe_setting_field_count; i++)
                if (!strcmp(fe_setting_fields[i].key, r->key)) {
                    *fe_setting_ptr(&fe.s, r->key) = fe_setting_fields[i].fallback;
                    fe_settings_changed();
                }
        }
        break;
    case NAV_BACK: case NAV_CLOSE:
        /* The title menu stays: it is the title. Its pages go back to it. */
        if (m.title) { if (m.page != P_TITLE) { fe_ui_sound(UI_BACK); go(m.page == P_REMAP && nav == NAV_BACK ? P_SETTINGS : P_TITLE); } }
        else if (nav == NAV_CLOSE || m.page == P_PAUSE) fe_close_menu();
        else { fe_ui_sound(UI_BACK); go(m.page == P_REMAP ? P_SETTINGS : P_PAUSE); }
        break;
    }
}

void fe_menu_update(double now_ms) {
    m.now = now_ms;
    if (m.open && m.modal == M_CAPTURE && now_ms >= m.capture_until) {
        m.modal = M_NONE;
        fe_notice("Timed out. Nothing changed.");
    }
}

/* ---- Drawing ---- */

static int family(void) { return fe_family(); }
static int device_pad(void) { return fe.last_pad; }

/* The glyph a hint shows for a menu action on the current device. */
int fe_hint_input(int nav, int *is_pad) {
    *is_pad = device_pad();
    const FeBinding *b = fe.s.bind;
    if (*is_pad) {
        switch (nav) {
        case NAV_CONFIRM: return FE_PAD_A;
        case NAV_BACK: return FE_PAD_B;
        case NAV_TAB_PREV: return FE_PAD_LB;
        case NAV_TAB_NEXT: return FE_PAD_RB;
        case NAV_RESET: return FE_PAD_Y;
        case NAV_LEFT: return FE_PAD_LEFT;
        case NAV_RIGHT: return FE_PAD_RIGHT;
        case NAV_UP: return FE_PAD_UP;
        case NAV_DOWN: return FE_PAD_DOWN;
        default: return -1;
        }
    }
    switch (nav) {
    case NAV_CONFIRM: return b[ACT_CONFIRM].key[0] ? b[ACT_CONFIRM].key[0] : 40;
    case NAV_BACK: return b[ACT_BACK].key[0] ? b[ACT_BACK].key[0] : 42;
    case NAV_TAB_PREV: return 29;    /* Z */
    case NAV_TAB_NEXT: return 6;     /* C */
    case NAV_RESET: return 21;       /* R */
    case NAV_LEFT: return 80;
    case NAV_RIGHT: return 79;
    case NAV_UP: return 82;
    case NAV_DOWN: return 81;
    case NAV_CLOSE: return 41;       /* Esc */
    default: return 0;
    }
}

typedef FeHint Hint;

static int hint_width(const Hint *h) {
    int pad, w = fe_input_glyph_width(device_pad(), fe_hint_input(h->nav, &pad), family());
    if (h->nav2 >= 0) w += 2 + fe_input_glyph_width(device_pad(), fe_hint_input(h->nav2, &pad), family());
    return w + 4 + fe_text_width(h->label);
}

void fe_hint_bar(FeCanvas *c, const Hint *hints, int count) {
    int total = 0;
    for (int i = 0; i < count; i++) total += hint_width(&hints[i]) + (i ? 14 : 0);
    int x = (c->w - total) / 2, y = c->h - 15;
    fe_blend(c, 0, c->h - 18, c->w, 18, 0xd0000000u);
    for (int i = 0; i < count; i++) {
        int pad;
        if (i) x += 14;
        x += fe_input_glyph(c, x, y, device_pad(), fe_hint_input(hints[i].nav, &pad), family());
        if (hints[i].nav2 >= 0) { x += 2; x += fe_input_glyph(c, x, y, device_pad(), fe_hint_input(hints[i].nav2, &pad), family()); }
        x += 4;
        x += fe_text(c, x, y + 2, hints[i].label, fe_color(C_WHITE));
    }
}

static int value_width(const Row *r) {
    int pad;
    (void)pad;
    switch (r->kind) {
    case R_CHOICE: { char buf[24]; return 8 + 4 + fe_text_width(choice_text(r->choices, r->key, buf, sizeof(buf))) + 4 + 8; }
    case R_SLIDER: return 8 + 4 + 10 * 7 + 4 + 8;
    default: return 0;
    }
}

static void draw_value(FeCanvas *c, const Row *r, int right, int y, int focused) {
    uint32_t white = fe_color(C_WHITE), dim = fe_color(focused ? C_WHITE : C_LIGHT);
    int x = right - value_width(r);
    switch (r->kind) {
    case R_CHOICE: {
        char buf[24];
        const char *v = choice_text(r->choices, r->key, buf, sizeof(buf));
        fe_glyph(c, x, y, G_LEFT, dim);
        fe_text(c, x + 12, y, v, white);
        fe_glyph(c, right - 8, y, G_RIGHT, dim);
        break;
    }
    case R_SLIDER: {
        int v = *fe_setting_ptr(&fe.s, r->key);
        fe_glyph(c, x, y, G_LEFT, v > 0 ? dim : fe_color(C_GRAY));
        for (int i = 0; i < 10; i++) fe_glyph(c, x + 12 + i * 7, y, i < v ? G_SEGMENT : G_SEGMENT_EMPTY, i < v ? white : dim);
        fe_glyph(c, right - 8, y, G_RIGHT, v < 10 ? dim : fe_color(C_GRAY));
        break;
    }
    case R_SUB:
        fe_glyph(c, right - 8, y, G_RIGHT, dim);
        break;
    case R_BIND: case R_INFO: {
        const FeBinding *b = &fe.s.bind[r->id];
        int fam = family(), w = 0, gap = 3;
        int pad_w = b->pad >= 0 ? fe_input_glyph_width(1, b->pad, fam) : fe_text_width("-");
        int key_w = 0;
        for (int k = 0; k < FE_KEYS; k++) if (b->key[k]) key_w += fe_input_glyph_width(0, b->key[k], fam) + gap;
        if (!key_w) key_w = fe_text_width("-") + gap;
        w = key_w + 6 + pad_w;
        x = right - w;
        if (!b->key[0]) { fe_text(c, x, y, "-", fe_color(C_GRAY)); x += 8 + gap; }
        for (int k = 0; k < FE_KEYS; k++)
            if (b->key[k]) x += fe_input_glyph(c, x, y - 2, 0, b->key[k], fam) + gap;
        x += 6;
        if (b->pad >= 0) fe_input_glyph(c, x, y - 2, 1, b->pad, fam);
        else fe_text(c, x, y, "-", fe_color(C_GRAY));
        break;
    }
    case R_SLOT: {
        const FeSlotInfo *info = fe_slot_info(r->id);
        const char *t = info->used ? info->date : "Empty";
        fe_text(c, right - fe_text_width(t), y, t, info->used ? (info->cheats ? fe_color(C_ACCENT) : white) : fe_color(C_GRAY));
        break;
    }
    }
}

typedef struct { int x, y, w, h, rows_y, rows, inner_x, inner_w; } Panel;

static void panel_geometry(FeCanvas *c, int n, Panel *p) {
    int max_rows = (c->h - 18 - 8 - 72) / 16;
    if (max_rows < 1) max_rows = 1;
    /* Save and load keep space for the preview, however few slots are used. */
    if ((m.page == P_SAVE || m.page == P_LOAD) && n < 5) n = 5;
    p->rows = n < max_rows ? n : max_rows;
    p->w = (c->w - 16 < 304 ? c->w - 16 : 304) & ~7;
    p->h = 72 + 16 * p->rows;   /* border, header, divider, rows, divider, two help lines, border */
    p->x = (c->w - p->w) / 2;
    p->y = (c->h - 18 - p->h) / 2;
    if (p->y < 4) p->y = 4;
    p->rows_y = p->y + 32;
    p->inner_x = p->x + 8;
    p->inner_w = p->w - 16;
}

static void separator(FeCanvas *c, const Panel *p, int y) {
    for (int x = p->x + 8; x < p->x + p->w - 8; x += 8) fe_tile(c, x, y, 0xfc, fe_color(C_WHITE));
}


/* The tab strip: the previous-tab glyph (LB or Z) on the left, the next-tab
 * glyph (RB or C) on the right, the tab names between them. */
static void draw_tabs(FeCanvas *c, const Panel *p) {
    int y = p->y + 12, pad, fam = family();
    int left = fe_hint_input(NAV_TAB_PREV, &pad), right = fe_hint_input(NAV_TAB_NEXT, &pad);
    int lw = fe_input_glyph_width(pad, left, fam), rw = fe_input_glyph_width(pad, right, fam);
    fe_input_glyph(c, p->inner_x + 4, y - 2, pad, left, fam);
    fe_input_glyph(c, p->inner_x + p->inner_w - 4 - rw, y - 2, pad, right, fam);
    int x0 = p->inner_x + 4 + lw + 8, x1 = p->inner_x + p->inner_w - 4 - rw - 8;
    int total = 0;
    for (int t = 0; t < tab_count(); t++) total += fe_text_width(tab_names[t]) + (t ? 8 : 0);
    if (total <= x1 - x0) {
        int x = x0 + (x1 - x0 - total) / 2;
        for (int t = 0; t < tab_count(); t++) {
            int w = fe_text_width(tab_names[t]);
            fe_text(c, x, y, tab_names[t], fe_color(t == m.tab ? C_WHITE : C_GRAY));
            if (t == m.tab) fe_fill(c, x, y + 9, w, 2, fe_color(C_FOCUS));
            x += w + 8;
        }
    } else {   /* narrow: the current tab alone */
        const char *name = tab_names[m.tab];
        int w = fe_text_width(name), x = x0 + (x1 - x0 - w) / 2;
        fe_text(c, x, y, name, fe_color(C_WHITE));
        fe_fill(c, x, y + 9, w, 2, fe_color(C_FOCUS));
    }
}

static void draw_slot_details(FeCanvas *c, const Panel *p, const Row *r, int pane_x) {
    if (r->kind != R_SLOT) return;
    const FeSlotInfo *info = fe_slot_info(r->id);
    int y = p->rows_y + 2;
    fe_frame_box(c, pane_x - 1, y - 1, 66, 62, fe_color(C_LIGHT));
    if (info->used) {
        for (int j = 0; j < 60; j++)
            for (int i = 0; i < 64; i++)
                if ((unsigned)(pane_x + i) < (unsigned)c->w && (unsigned)(y + j) < (unsigned)c->h)
                    c->px[(y + j) * c->w + pane_x + i] = info->thumb[j * 64 + i] | 0xff000000u;
    } else {
        fe_text(c, pane_x + 12, y + 26, "Empty", fe_color(C_GRAY));
    }
}

static void draw_modal(FeCanvas *c, const Panel *p) {
    uint32_t white = fe_color(C_WHITE);
    if (m.modal == M_CONFIRM) {
        int bw = 20 + (fe_text_width(m.ask_yes) > fe_text_width("Cancel") ? fe_text_width(m.ask_yes) : fe_text_width("Cancel"));
        int w = fe_text_width(m.ask_text) + 32;
        if (w < 2 * bw + 32) w = 2 * bw + 32;
        if (w > c->w - 8) w = c->w - 8;
        w = (w + 7) & ~7;
        int h = 64, x = (c->w - w) / 2, y = p->y + (p->h - h) / 2;
        fe_window(c, x, y, w, h);
        fe_text(c, x + (w - fe_text_width(m.ask_text)) / 2, y + 16, m.ask_text, white);
        const char *labels[2] = {"Cancel", m.ask_yes};
        for (int i = 0; i < 2; i++) {
            int bx = x + w / 2 + (i ? 4 : -4 - bw), by = y + 36;
            if (m.ask_choice == i) {
                fe_fill(c, bx, by, bw, 16, fe_color(C_FOCUS));
                fe_tile(c, bx + 2, by + 4, 0xfe, white);
            }
            fe_text(c, bx + 12, by + 4, labels[i], m.ask_choice == i ? white : fe_color(C_LIGHT));
        }
    } else if (m.modal == M_CAPTURE) {
        char line[48];
        snprintf(line, sizeof(line), "for %s", fe_actions[m.capture_action].label);
        int w = 224 < c->w - 8 ? 224 : (c->w - 8) & ~7, h = 80, x = (c->w - w) / 2, y = p->y + (p->h - h) / 2;
        fe_window(c, x, y, w, h);
        fe_text(c, x + (w - fe_text_width("Press a key or button")) / 2, y + 14, "Press a key or button", white);
        fe_text(c, x + (w - fe_text_width(line)) / 2, y + 28, line, fe_color(C_LIGHT));
        double left = (m.capture_until - m.now) / CAPTURE_MS;
        if (left < 0) left = 0;
        int bar = (int)((w - 32) * left);
        fe_fill(c, x + 16, y + 46, w - 32, 4, fe_color(C_GRAY));
        fe_fill(c, x + 16, y + 46, bar, 4, fe_color(C_FOCUS));
        const char *esc = "Esc or wait to cancel";
        fe_text(c, x + (w - fe_text_width(esc)) / 2, y + 58, esc, fe_color(C_GRAY));
    }
}

/* The game picture in canvas pixels (fe_overlay sets it before drawing). */
static int game_rect[4] = {0, 0, 256, 240};
void fe_menu_game_rect(int x, int y, int w, int h) { game_rect[0] = x; game_rect[1] = y; game_rect[2] = w; game_rect[3] = h; }

/* The title menu: a compact window under the game's logo (it ends on line
 * 145 of the title picture), over PRESS START and the copyright lines, with
 * no dimming. Rows are 12 pixels, so five fit above the button hints. */
#define TITLE_LOGO_END 146
static void draw_title(FeCanvas *c, const Row *rows, int n, double now_ms) {
    uint32_t white = fe_color(C_WHITE);
    int *f = focus_ptr(), w = 0;
    for (int i = 0; i < n; i++) { int tw = fe_text_width(rows[i].label); if (tw > w) w = tw; }
    w = (w + 12 + 32 + 7) & ~7;
    int h = 16 + 12 * n;
    int x = game_rect[0] + (game_rect[2] - w) / 2, y = game_rect[1] + game_rect[3] * TITLE_LOGO_END / 240;
    if (y + h > c->h - 20) y = c->h - 20 - h;
    if (y < 4) y = 4;
    if (x < 4) x = 4;
    fe_window(c, x, y, w, h);
    int blink_on = ((int)((now_ms - m.blink_from) / 267.0) & 1) == 0;
    for (int i = 0; i < n; i++) {
        int ry = y + 8 + 12 * i, focused = i == *f && m.modal == M_NONE;
        if (i == *f) fe_fill(c, x + 8, ry, w - 16, 12, fe_color(focused ? C_FOCUS : C_GRAY));
        if (focused && blink_on) fe_tile(c, x + 10, ry + 2, 0xfe, white);
        fe_text(c, x + 22, ry + 2, rows[i].label, white);
    }
    /* A notice (Continue found nothing) sits above the window. */
    const char *notice = fe_active_notice();
    if (notice) {
        int tw = fe_text_width(notice), nx = (c->w - tw) / 2, ny = y - 14 < 2 ? 2 : y - 14;
        fe_fill(c, nx - 4, ny - 2, tw + 8, 12, fe_color(C_BLACK));
        fe_text(c, nx, ny, notice, white);
    }
    Panel p = {x, y, w, h, y + 8, n, x + 8, w - 16};
    draw_modal(c, &p);
    Hint hints[2];
    int count = 0;
    hints[count++] = (Hint){NAV_CONFIRM, -1, "Select"};
    if (m.modal == M_CONFIRM) hints[count++] = (Hint){NAV_BACK, -1, "Cancel"};
    fe_hint_bar(c, hints, count);
}

void fe_menu_draw(FeCanvas *c, double now_ms) {
    if (!m.open) return;
    m.now = now_ms;
    if (m.page == P_TITLE) {
        Row rows[MAX_ROWS];
        int n = build_rows(rows);
        clamp_focus(rows, n);
        draw_title(c, rows, n, now_ms);
        return;
    }
    double t = (now_ms - m.opened_at) / FADE_MS;
    if (t > 1 || t < 0) t = 1;
    fe_blend(c, 0, 0, c->w, c->h, (uint32_t)(0x99 * t) << 24);

    Row rows[MAX_ROWS];
    int n = build_rows(rows);
    clamp_focus(rows, n);
    Panel p;
    panel_geometry(c, n, &p);
    int *f = focus_ptr(), *s = scroll_ptr();
    if (*f < *s) *s = *f;
    if (*f >= *s + p.rows) *s = *f - p.rows + 1;
    if (*s > n - p.rows) *s = n - p.rows;
    if (*s < 0) *s = 0;

    uint32_t white = fe_color(C_WHITE);
    fe_window(c, p.x, p.y, p.w, p.h);
    if (m.page == P_SETTINGS) draw_tabs(c, &p);
    else fe_text(c, p.inner_x + 4, p.y + 12, page_titles[m.page], white);
    separator(c, &p, p.y + 24);

    int slots = m.page == P_SAVE || m.page == P_LOAD;
    int pane = slots && p.rows * 16 >= 64 && p.inner_w >= 240;
    int right = p.inner_x + p.inner_w - 4 - (pane ? 72 : 0);
    int blink_on = ((int)((now_ms - m.blink_from) / 267.0) & 1) == 0;   /* the game's ~16-frame blink */
    for (int i = 0; i < p.rows && *s + i < n; i++) {   /* rows past n stay empty */
        const Row *r = &rows[*s + i];
        int y = p.rows_y + 16 * i, focused = *s + i == *f && focusable(r) && m.modal == M_NONE;
        int held = *s + i == *f && focusable(r);
        if (held) fe_fill(c, p.inner_x, y, (pane ? right + 4 : p.inner_x + p.inner_w) - p.inner_x, 16,
                         fe_color(focused ? C_FOCUS : C_GRAY));
        if (focused && blink_on) fe_tile(c, p.inner_x + 2, y + 4, 0xfe, white);
        fe_text(c, p.inner_x + 12, y + 4, r->label, fe_color(r->kind == R_TEXT ? C_LIGHT : C_WHITE));
        draw_value(c, r, right, y + 4, held);
    }
    if (pane) draw_slot_details(c, &p, &rows[*f], right + 8);

    int help_y = p.rows_y + 16 * p.rows;
    separator(c, &p, help_y);
    /* Scroll marks sit on the dividers, centred, on a black notch. */
    int mid = p.inner_x + p.inner_w / 2 - 4;
    if (*s > 0) { fe_fill(c, mid - 4, p.rows_y - 8, 16, 8, fe_color(C_BLACK)); fe_glyph(c, mid, p.rows_y - 8, G_UP, fe_color(C_WHITE)); }
    if (*s + p.rows < n) { fe_fill(c, mid - 4, help_y, 16, 8, fe_color(C_BLACK)); fe_glyph(c, mid, help_y - 1, G_DOWN, fe_color(C_WHITE)); }
    const Row *r = &rows[*f];
    /* Two lines: a notice when there is one, otherwise the focused row's help. */
    char help[96];
    uint32_t help_color = fe_color(C_LIGHT);
    const char *notice = fe_active_notice();
    help[0] = 0;
    if (notice) { snprintf(help, sizeof(help), "%s", notice); help_color = fe_color(C_WHITE); }
    else if (r->kind == R_SLOT) {
        const FeSlotInfo *info = fe_slot_info(r->id);
        if (info->used) snprintf(help, sizeof(help), "%s, room %d%s", info->actor, info->room, info->cheats ? ", cheats used" : "");
        else snprintf(help, sizeof(help), "Saves the game as it was paused.");
    } else if (r->help) snprintf(help, sizeof(help), "%s", r->help);
    int per_line = (p.inner_w - 8) / 8, len = (int)strlen(help);
    if (per_line > 46) per_line = 46;
    for (int line = 0, at = 0; line < 2 && at < len; line++) {
        int take = len - at;
        if (take > per_line) {
            take = per_line;
            while (take > 0 && help[at + take] != ' ') take--;
            if (!take) take = per_line;
        }
        char part[48];
        memcpy(part, help + at, (size_t)take);
        part[take] = 0;
        fe_text(c, p.inner_x + 4, help_y + 11 + 10 * line, part, help_color);
        at += take;
        while (help[at] == ' ') at++;
    }

    draw_modal(c, &p);

    Hint hints[5];
    int count = 0;
    if (m.modal == M_CONFIRM) {
        hints[count++] = (Hint){NAV_CONFIRM, -1, "Select"};
        hints[count++] = (Hint){NAV_BACK, -1, "Cancel"};
    } else if (m.modal == M_CAPTURE) {
        if (!device_pad()) hints[count++] = (Hint){NAV_CLOSE, -1, "Cancel"};
    } else {
        if (focusable(r) && (r->kind == R_ACTION || r->kind == R_SUB || r->kind == R_BIND || r->kind == R_SLOT))
            hints[count++] = (Hint){NAV_CONFIRM, -1, r->kind == R_BIND ? "Change" : "Select"};
        if (r->kind == R_CHOICE || r->kind == R_SLIDER) hints[count++] = (Hint){NAV_LEFT, NAV_RIGHT, "Change"};
        hints[count++] = (Hint){NAV_BACK, -1, m.page == P_PAUSE ? "Close" : "Back"};
        if ((m.page == P_SETTINGS && r->key) || (m.page == P_REMAP && r->kind == R_BIND))
            hints[count++] = (Hint){NAV_RESET, -1, "Default"};
    }
    if (count) fe_hint_bar(c, hints, count);
}

/* ---- Probes ---- */
const char *fe_menu_page_name(void) { return m.open ? page_names[m.page] : ""; }
int fe_menu_focus(void) {
    if (!m.open) return -1;
    if (m.modal == M_CONFIRM) return 100 + m.ask_choice;
    return *focus_ptr();
}
const char *fe_menu_focus_label(void) {
    static Row rows[MAX_ROWS];
    if (!m.open) return "";
    if (m.modal == M_CONFIRM) return m.ask_choice ? m.ask_yes : "Cancel";
    if (m.modal == M_CAPTURE) return "capture";
    int n = build_rows(rows);
    clamp_focus(rows, n);
    return rows[*focus_ptr()].label;
}
int  fe_menu_tab(void) { if (m.tab >= tab_count()) m.tab = TAB_GAMEPLAY; return m.tab; }
