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
    int side_fill, control_hints, ui_sounds;                 /* black/dither; hints panel; menu sounds */
    int map_panel;                                           /* Wide: the map beside the playfield */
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
int *fe_setting_ptr(FeSettings *s, const char *key);

/* ---- Canvas and glyphs (draw.c) ---- */
typedef struct { uint32_t *px; int w, h; } FeCanvas;
enum {   /* NES palette indices used for the menu, read from the core's palette */
    C_BLACK = 0x0f, C_WHITE = 0x30, C_LIGHT = 0x10, C_GRAY = 0x00, C_FOCUS = 0x16, C_ACCENT = 0x27
};
uint32_t fe_color(int nes_index);
void fe_font_load(const uint8_t *image, size_t len);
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
       G_CROSS, G_CIRCLE, G_SQUARE, G_TRIANGLE, G_COUNT };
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
int  fe_life_height(void);
int  fe_tool_height(void);
void fe_draw_life(FeCanvas *c, int x, int y);
void fe_draw_tool(FeCanvas *c, int x, int y, int max_h);
int  fe_hints_height(void);
void fe_draw_hints(FeCanvas *c, int x, int y);
void fe_draw_wheel(FeCanvas *c, int selected, unsigned mask, int active);
uint32_t fe_character_color(int id);            /* each character's tool colour */
int  fe_draw_name(FeCanvas *c, int x, int y, int id, uint32_t color);   /* the game's name tiles; width */

/* ---- Explored-rooms map (map.c, docs/map.md) ---- */
#define FE_MAP_RECORD 24                    /* visited rooms now, and at the game's last save */
void fe_map_load(const uint8_t *image, size_t len);
void fe_map_record_open(const char *path);  /* the record beside the battery save */
void fe_map_after_frame(void);              /* marks the room; follows the game's save, Continue and new game */
void fe_map_sync(void);                     /* writes the record when it changed */
void fe_map_record_get(uint8_t out[FE_MAP_RECORD]);
void fe_map_record_set(const uint8_t *in);  /* a slot's record; NULL for a slot from before the map */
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

int  fe_family(void);                  /* label family in effect */
void fe_notice(const char *text);      /* a short message: the menu's help line, or the top of the screen */
const char *fe_active_notice(void);    /* the message still showing, or NULL */
void fe_settings_changed(void);        /* apply live and write the file */
int  fe_slot_save(int slot, char *message, size_t message_len);
int  fe_slot_load(int slot, char *message, size_t message_len);
/* Slot details for the menu. slot 0 is the quick slot. */
#define FE_SLOTS 9
typedef struct {
    int used;
    char date[24];          /* "12/01 14:32" */
    char actor[8];          /* active character's name, from the game's name tiles */
    int room;
    uint32_t thumb[64 * 60];
} FeSlotInfo;
const FeSlotInfo *fe_slot_info(int slot);
/* Tests set a fixed clock (seconds since 1970, shown as UTC) so captures repeat. */
extern int64_t fe_test_clock;
void fe_slots_refresh(void);
void fe_request(int request);
void fe_close_menu(void);
const char *fe_slot_name(int slot, char *out, size_t len);
