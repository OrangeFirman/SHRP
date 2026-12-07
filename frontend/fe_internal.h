/* Shared between the front end's units. Not part of the host interface. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fe.h"

/* ---- Actions and bindings (bindings.c) ---- */
enum {
    ACT_CONFIRM, ACT_BACK, ACT_SELECT, ACT_START, ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT,
    ACT_PAUSE, ACT_MENU, ACT_SWITCH, ACT_ITEMS, ACT_LOOK, ACT_INVITE,
    ACT_QUICK_SAVE, ACT_QUICK_LOAD, ACT_FAST_FORWARD,
    ACT_CHOOSE1, ACT_CHOOSE2, ACT_CHOOSE3, ACT_CHOOSE4, ACT_CHOOSE5,
    ACT_COUNT
};
#define FE_KEYS 2
typedef struct { int16_t key[FE_KEYS]; int16_t pad; } FeBinding;   /* key 0 and pad -1 mean unbound */
typedef struct {
    const char *id, *label;
    uint8_t nes;             /* NES controller bit held while bound input is held, or 0 */
    int16_t key[FE_KEYS], pad;
} FeActionInfo;
extern const FeActionInfo fe_actions[ACT_COUNT];
extern const FeBinding fe_defaults_v1[ACT_COUNT];
#define FE_BINDINGS_VERSION 2

void fe_default_bindings(FeBinding out[ACT_COUNT]);
/* The other action using this input on the same device, or -1. */
int  fe_binding_owner(const FeBinding b[ACT_COUNT], int is_pad, int code, int except);
int  fe_bindings_valid(const FeBinding b[ACT_COUNT]);
const char *fe_key_name(int scancode);          /* short label, "" if unknown */
int  fe_key_bindable(int scancode);
const char *fe_pad_name(int button, int family);
/* Keys the menu always accepts, so a bad remap cannot lock the player out. */
int  fe_key_is_fixed_menu(int scancode);

/* ---- Settings (settings.c) ---- */
typedef struct {
    int fullscreen, integer_scale, tv_aspect, steady_sprites;
    int volume, mute;                    /* volume 0..10 */
    int labels;                          /* 0 auto, then FE_FAMILY_* + 1 */
    int fast_text, focus_pause, room_hints;
    int ff_toggle, ff_speed;             /* hold or toggle; index into 2x, 3x, 4x, 8x */
    int display_mode, safe_full, party_panels, tool_icons;   /* Phase 6: original/wide, 16:9/full safe area */
    int control_hints, ui_sounds;                            /* hints panel; menu sounds */
    int map_panel;                                           /* Wide: the map beside the playfield */
    int font;                                                /* 0 the patch's, 1 Clear, 2 Thin (font.c) */
    int vsync;                                               /* the host presents with VSync (pacing.c) */
    int crt;                                                 /* Settings, Display, CRT (filter.c) */
    int wide_rooms;                                          /* Wide: the rest of the room and its camera (room.c) */
    int lighting;                                            /* the field's lighting pass (light.c) */
    int title_menu;                                          /* the title menu (frontend.c, menu.c) */
    int layered_sound;                                       /* music keeps playing under effects (sound.c) */
    int cheats_menu;                                         /* the Cheats tab is shown (and cheats apply) */
    int cheat_hp, cheat_battles, cheat_onehit, cheat_pray;   /* core/hooks/cheats.inc */
    int cheat_room;                                          /* Teleport's chosen room */
    int cheat_item;                                          /* Give item's choice, an item ID */
    int item_menu;                                           /* Wide: the redesigned inventory (inventory.c) */
    int prompts, ui_large;
    FeBinding bind[ACT_COUNT];
} FeSettings;
typedef struct { const char *key; size_t offset; int min, max, fallback; } FeSettingField;
extern const FeSettingField fe_setting_fields[];
extern const int fe_setting_field_count;

void fe_settings_default(FeSettings *s);
/* Returns 1 when the file was read, 0 when missing, -1 when it held invalid
 * entries (those were reset and a message written). */
int  fe_settings_load(const char *path, FeSettings *s, char *message, size_t message_len);
int  fe_settings_save(const char *path, const FeSettings *s, char *error, size_t error_len);
enum { FE_PRESET_MODERN, FE_PRESET_CLASSIC, FE_PRESET_CUSTOM };
void fe_settings_preset(FeSettings *s, int preset);
int fe_settings_preset_of(const FeSettings *s);
int *fe_setting_ptr(FeSettings *s, const char *key);
int fe_first_start(void);
int fe_battle_intro(void);
int fe_room_type(int tx, int ty, const uint8_t *cart);
void fe_sound_reset(void);
void fe_sound_before(void);
void fe_sound_after(int16_t *pcm, size_t n);
int fe_sound_layered(void);
int fe_battle_intro_field(void);
int fe_battle_intro_before(void);
void fe_battle_intro_reset(void);

/* ---- Canvas and glyphs (draw.c) ---- */
typedef struct { uint32_t *px; int w, h; } FeCanvas;
enum {   /* NES palette indices used for the menu, read from the core's palette */
    C_BLACK = 0x0f, C_WHITE = 0x30, C_LIGHT = 0x10, C_GRAY = 0x00, C_FOCUS = 0x16, C_ACCENT = 0x27,
    C_BAND = 0x02   /* the redesigned battle's turn and selection band (dark blue) */
};
uint32_t fe_color(int nes_index);
void fe_font_load(const uint8_t *image, size_t len);
const uint8_t *fe_font_original(int tile);   /* the patch's tile $A0-$FF, NULL before fe_font_load */
/* font.c: our readable fonts (style 1 Clear, 2 Thin). NULL where a tile or
 * glyph keeps its usual drawing. fe_font_picture redraws the game's text in
 * a finished 256x240 picture and returns the tile rows it redrew. */
const uint8_t *fe_font_glyph(int style, int tile);
const uint8_t *fe_font_ui_glyph(int style, int glyph);
int fe_font_picture(uint32_t *picture, int style);
void fe_fill(FeCanvas *c, int x, int y, int w, int h, uint32_t argb);
void fe_blend(FeCanvas *c, int x, int y, int w, int h, uint32_t argb);   /* alpha in argb */
void fe_frame_box(FeCanvas *c, int x, int y, int w, int h, uint32_t color);   /* 1 px outline */
/* Text: 8 px per character, 8 px tall. Returns the width drawn. */
int  fe_text(FeCanvas *c, int x, int y, const char *text, uint32_t color);
int  fe_text_width(const char *text);
void fe_tile(FeCanvas *c, int x, int y, int tile, uint32_t color);   /* game font tile $A0-$FF */
/* The game's window: border tiles on an 8 px grid, black inside. */
void fe_window(FeCanvas *c, int x, int y, int w, int h);
/* Special glyphs from our own art (not the game's). */
enum { G_LEFT, G_RIGHT, G_UP, G_DOWN, G_APOSTROPHE, G_DASH, G_LPAREN, G_RPAREN, G_SEGMENT, G_SEGMENT_EMPTY,
       G_CROSS, G_CIRCLE, G_SQUARE, G_TRIANGLE, G_PLUS, G_COUNT };
void fe_glyph(FeCanvas *c, int x, int y, int glyph, uint32_t color);
/* Input glyphs, 12 px tall. Width returned. key_or_pad: 0 key, 1 pad. */
int  fe_input_glyph(FeCanvas *c, int x, int y, int is_pad, int code, int family);
int  fe_input_glyph_width(int is_pad, int code, int family);
/* Scales a 1x canvas region into a picture at an integer factor. */
void fe_canvas_from(FeCanvas *c, uint32_t *px, int w, int h);

/* ---- Menu (menu.c) ---- */
enum { NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_CONFIRM, NAV_BACK, NAV_TAB_PREV, NAV_TAB_NEXT,
       NAV_RESET, NAV_CLOSE };
void fe_menu_show(double now_ms);
void fe_menu_show_title(double now_ms);   /* the title menu: Continue, New game, Load state, Options, Quit */
int  fe_menu_title(void);                 /* the open menu is the title menu */
void fe_menu_game_rect(int x, int y, int w, int h);   /* the game picture in canvas pixels, for the title menu */
/* The title menu's actions (frontend.c). */
int  fe_title_game_save(void);
int  fe_title_newest_slot(void);
int  fe_title_can_continue(void);
int  fe_title_continue(char *message, size_t len);
void fe_title_new_game(void);
int  fe_reset(char *message, size_t len);   /* the console's Reset, from the pause menu */
const uint8_t *fe_room_prg(void);         /* the patched PRG (room.c) */
void fe_menu_hide(void);
void fe_menu_nav(int nav);
/* A raw input while the menu waits for a new binding. Returns 1 when consumed. */
int  fe_menu_capture(int is_pad, int code);
int  fe_menu_capturing(void);
void fe_menu_update(double now_ms);
void fe_menu_draw(FeCanvas *c, double now_ms);
int  fe_menu_visible(void);
int  fe_menu_hint_family(void);
/* The bottom bar of button hints, for the menu and the map. */
typedef struct { int nav, nav2; const char *label; } FeHint;
int  fe_hint_input(int nav, int *is_pad);
void fe_hint_bar(FeCanvas *c, const FeHint *hints, int count);

/* ---- Wide presentation (wide.c) ---- */
#define FE_PANEL_W 152      /* party panel width, UI pixels */
#define FE_PANEL_TOP 14
#define FE_PANEL_MARGIN 8   /* from the safe area's edge */
#define FE_PANEL_GAP 8      /* at least this much between a panel and the playfield */
void fe_items_load(const uint8_t *image, size_t len);
void fe_draw_tool_icons(uint32_t *picture);
/* Widens the battle corridor in a wide picture (pw columns, the game's 256
 * from column e). Returns the backdrop colour, or 0 when it left the picture
 * alone. */
uint32_t fe_battle_extend(uint32_t *wide, int pw, int e);
int  fe_battle_guard(const uint32_t *picture);   /* a 256x240 frame has the corridor's frame */
void fe_battle_fade(uint32_t *wide, int pw, int e);   /* the redesign's edge fade */
int  fe_life_height(void);
int  fe_tool_height(void);                  /* the full list */
int  fe_tool_height_within(int max_h);      /* the full list, or folded when it does not fit */
/* battle: the redesigned battle's styling (the active character's band). */
void fe_draw_life(FeCanvas *c, int x, int y, int battle);
void fe_draw_tool(FeCanvas *c, int x, int y, int max_h, int battle);
int  fe_hints_height(void);
void fe_draw_hints(FeCanvas *c, int x, int y);
void fe_draw_wheel(FeCanvas *c, int selected, unsigned mask, int active);
uint32_t fe_character_color(int id);            /* each character's tool colour */
int  fe_draw_name(FeCanvas *c, int x, int y, int id, uint32_t color);   /* the game's name tiles; width */
void fe_draw_tool_icon(FeCanvas *c, int x, int y, int id);   /* the 10x10 tool icon */

/* ---- The redesigned battle (battle.c, docs/wide.md) ---- */
int  fe_item_width(int item);
int  fe_draw_item(FeCanvas *c, int x, int y, int item, int max_chars, uint32_t color);   /* width */
/* The redesigned inventory (inventory.c). */
int  fe_inventory_state(void);              /* 0 when the Item command is not open */
int  fe_inventory_active(int fits);         /* the panel replaces the game's Item windows */
int  fe_inventory_block_down(void);         /* a Down on a column's last row is held back */
void fe_inventory_after_frame(void);        /* follows the game's messages and new items */
void fe_inventory_reset(void);
int  fe_inventory_width(void);
int  fe_inventory_height(void);
void fe_draw_inventory(FeCanvas *c, int x, int y);

#define FE_BATTLE_W 304     /* the centre window, UI pixels */
#define FE_BATTLE_H 132
#define FE_BATTLE_RAISE 48  /* Life and Tool overlap the view's bottom rows */
void fe_battle_after_frame(void);           /* follows the battle's messages into the log */
void fe_battle_reset(void);                 /* forgets the log (a state was loaded) */
int  fe_battle_frame(void);                 /* the frame is the battle with the corridor's frame */
int  fe_battle_command_open(void);          /* the game waits for a command (Attack ... Run) */
void fe_draw_battle(FeCanvas *c, int x, int y, const uint32_t *picture);
int  fe_battle_log_line(int age, char *out, size_t len);   /* tests: a log line as text, 0 the newest */
int  fe_battle_enemy(char *out, size_t len);               /* tests: the enemy's name as text */

/* ---- Explored-rooms map (map.c, docs/map.md) ---- */
#define FE_MAP_RECORD 24                    /* visited rooms now, and at the game's last save */
void fe_map_load(const uint8_t *image, size_t len);
void fe_map_record_open(const char *path);  /* the record beside the battery save */
void fe_map_after_frame(void);              /* marks the room; follows the game's save, Continue and new game */
void fe_map_sync(void);                     /* writes the record when it changed */
void fe_map_record_get(uint8_t out[FE_MAP_RECORD]);
void fe_map_record_set(const uint8_t *in);  /* a slot's record; NULL for a slot from before the map */
int  fe_map_member_position(int id, int *room, int *x, int *y);  /* where a character stands; 1 exact, 0 guess, -1 none */
/* The Wide panel's centre (room pixels) for a focus at x, y in an area of w x h canvas pixels. */
int  fe_map_panel_center(int room, int x, int y, int w, int h, int *cx, int *cy);
void fe_map_rebase(void);                   /* after a state load, so the load is not taken for a save */
void fe_map_show(void);
void fe_map_hide(void);
int  fe_map_visible(void);
void fe_map_nav(int nav);
void fe_map_draw(FeCanvas *c, double now_ms);
int  fe_map_panel_height(void);
int  fe_map_panel_available(void);
void fe_draw_map_panel(FeCanvas *c, int x, int y, int w, int h, double now_ms);

/* ---- Menu sounds (sound.c) ---- */
enum { UI_MOVE, UI_CHANGE, UI_CONFIRM, UI_BACK, UI_OPEN, UI_CLOSE, UI_TAB, UI_ERROR };
void fe_ui_sound(int kind);

/* ---- Shared front-end state (frontend.c) ---- */
typedef struct {
    FeSettings s;
    char data_dir[1024], settings_path[1100], launcher[1024];
    int launcher_known;
    int last_pad, pad_family_detected, pad_present;
    int paused;
} FeShared;
extern FeShared fe;

int  fe_confirm_glyph(int *is_pad);    /* Confirm's binding on the last-used device */
int  fe_family(void);                  /* label family in effect */
void fe_notice(const char *text);      /* a short message: the menu's help line, or the top of the screen */
const char *fe_active_notice(void);    /* the message still showing, or NULL */
void fe_settings_changed(void);        /* apply live and write the file */
/* Cheats: the flags in effect (0 with the tab hidden), and Give item. */
unsigned fe_cheat_flags(void);
/* room.c: the rest of the room in the Wide field. */
void fe_room_load(const uint8_t *image, size_t len);
int fe_room_extend(uint32_t *wide, int pw, int e, const uint32_t *pic, int camera);
int fe_room_shift(void);
void fe_room_clear(void);
int fe_room_drawn(void);
int fe_room_stale_lines(void);   /* tests */
int fe_room_draw(uint32_t *out, int pw, int vx);   /* tests: the room alone */
int fe_room_view_draw(uint32_t *out, int pw, int at, int *vx, int *vy);
typedef struct { int x, y, w, h; } FeBox;
/* The game's windows in its picture (camera gx, gy): nametable tiles that
 * differ from the room's own. */
int fe_find_windows(int gx, int gy, FeBox *out, int max);
int fe_room_windows(FeBox *out, int *dx);   /* moved this frame, in game-picture pixels, and the move */
void fe_room_paste_windows(uint32_t *wide, int pw);
/* light.c: Settings, Display, Lighting, on the field picture; at is the game picture's column. */
void fe_light(uint32_t *out, int pw, int at); int fe_light_look(int room); int fe_light_look_cozy(void);   /* the room's look (tests) */
extern int fe_light_occluded;   /* light.c, for the tests */
extern int fe_light_dark_room;   /* where the game picture sits, in columns from pic_e, last frame */
void fe_cheat_give(void);
void fe_cheat_warp(void);
void fe_cheat_unlock(void);
int fe_map_unlock_all(void);
/* An item's name as text, from the ROM's dictionary (wide.c); "" for none. */
const char *fe_item_name(int item, char *out, size_t len);
/* The patch's tiles as text, two-letter tiles spelled out (font.c). */
int fe_tiles_text(const uint8_t *tiles, int n, char *out, size_t len);
/* The game runs JMN and TheSiege's translation: tiles $D9 and $F7 draw
 * "chi" together, not '.' and '+' (font.c). */
int fe_siege(void);
int  fe_slot_save(int slot, char *message, size_t message_len);
int  fe_slot_load(int slot, char *message, size_t message_len);
/* Slot details for the menu. slot 0 is the quick slot. */
#define FE_SLOTS 9
typedef struct {
    int used;
    char date[24];          /* "12/01 14:32" */
    char actor[8];          /* active character's name, from the game's name tiles */
    int room;
    int cheats;             /* saved with a cheat in use since the game was loaded */
    int64_t when;           /* seconds since 1970, 0 when unknown */
    uint32_t thumb[64 * 60];
} FeSlotInfo;
const FeSlotInfo *fe_slot_info(int slot);
/* Tests set a fixed clock (seconds since 1970, shown as UTC) so captures repeat. */
extern int64_t fe_test_clock;
void fe_slots_refresh(void);
void fe_request(int request);
void fe_close_menu(void);
const char *fe_slot_name(int slot, char *out, size_t len);
