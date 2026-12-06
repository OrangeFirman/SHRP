/* Native front end: input, the in-game menu, settings, save slots, prompts
 * and notices. It never talks to SDL. The host (core/native/main.c) turns
 * SDL events into the calls below, runs frames while fe_running() says so,
 * and draws the two pictures this module produces:
 *
 *   fe_picture()   the 256x240 game picture (ARGB), with contextual prompts
 *   fe_overlay()   a window-covering canvas (ARGB with alpha) holding the
 *                  menu, the dimmed backdrop, notices and the pause label
 *
 * Tests (core/native/frontend_test.c) drive the same calls without a window
 * and use fe_compose() for captures.
 *
 * The emulation only advances when the host calls fe_frame(). Opening and
 * closing the menu never calls it, so the menu cannot change game state or
 * timing. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Gamepad buttons use SDL 2's SDL_GameControllerButton numbering, plus the
 * two triggers as buttons. The host checks the correspondence at compile time. */
enum {
    FE_PAD_A, FE_PAD_B, FE_PAD_X, FE_PAD_Y, FE_PAD_BACK, FE_PAD_GUIDE, FE_PAD_START,
    FE_PAD_LSTICK, FE_PAD_RSTICK, FE_PAD_LB, FE_PAD_RB,
    FE_PAD_UP, FE_PAD_DOWN, FE_PAD_LEFT, FE_PAD_RIGHT,
    FE_PAD_MISC, FE_PAD_P1, FE_PAD_P2, FE_PAD_P3, FE_PAD_P4, FE_PAD_TOUCHPAD,
    FE_PAD_LT, FE_PAD_RT, FE_PAD_COUNT
};
/* Controller label families. */
enum { FE_FAMILY_XBOX, FE_FAMILY_PLAYSTATION, FE_FAMILY_SWITCH };

typedef struct {
    int game_x, game_y, game_w, game_h;      /* game picture destination, window pixels */
    int canvas_w, canvas_h, canvas_scale;    /* menu overlay canvas, drawn at integer scale */
    int canvas_x, canvas_y;                  /* overlay destination offset */
    /* Wide display (Phase 6). With wide 0 the window shows the original
     * picture on black and nothing below applies. */
    int wide;
    int safe_x, safe_w;                      /* the safe area, window pixels */
    int hud_w, hud_h, hud_scale, hud_x, hud_y;   /* party panel canvas (UI scale) */
    int panels;                              /* the panels fit beside the playfield */
    /* The picture the host draws: pic_w columns of 240 rows, of which pic_e
     * lie left of the game's 256. Original: 256 and 0. Wide: enough columns
     * to reach both window edges at the playfield's scale. */
    int pic_w, pic_e;
    /* The redesigned battle (frontend/battle.c): the picture moves up so the
     * corridor and the centre window under it are centred together, and the
     * game's battle windows are hidden. */
    int battle;
} FeLayout;
/* The frame's picture, layout->pic_w x 240: the game's picture in the
 * middle and, in Wide, the sides (black, or the widened battle corridor).
 * Clear the window with fe_clear_color(), then draw it nearest-scaled so
 * that its columns pic_e..pic_e+255 cover the game rectangle exactly. */
const uint32_t *fe_wide_picture(const FeLayout *layout);
uint32_t fe_clear_color(void);   /* ARGB, for the last fe_wide_picture() */

/* Settings, Display, Filter (filter.c), for the game picture (and, with the
 * panels on, the panels: fe_crt_source). The host
 * asks fe_filter_scale() for k, uploads fe_filter()'s w*k by h*k picture
 * (src itself when k is 1) and draws it over the same rectangle, scaled
 * linearly when fe_filter_linear() is set. Presentation only. */
enum { FE_FILTER_SHARP, FE_FILTER_CRT };
int fe_filter_mode(void);
int fe_filter_scale(int mode, int w, int game_h);
int fe_filter_linear(int mode);
const uint32_t *fe_filter(int mode, const uint32_t *src, int w, int h, int k);
/* The same in two steps, so the host can make rows on several threads:
 * begin (NULL when there is nothing to do), then rows 0..h*k in any split. */
const uint32_t *fe_filter_begin(int mode, const uint32_t *src, int w, int h, int k);
void fe_filter_rows(int y0, int y1);
/* CRT with the panels on: the filter's source over the whole window, the
 * HUD drawn in (frontend.c). Draw the filtered picture over o's rectangle
 * (x, y, w*cw by h*ch window pixels) and leave the HUD out. */
typedef struct { int w, h; float x, y, cw, ch; } FeCrtSource;
const uint32_t *fe_crt_source(const FeLayout *layout, const uint32_t *pic, const uint32_t *hud, int ww, int wh, FeCrtSource *o);
int fe_filter_scale_size(int mode, int w, int h, int game_h);
/* Party panels on their own canvas at the UI scale. NULL when none show. */
const uint32_t *fe_hud(const FeLayout *layout);
int fe_panel_rect(int element, int *x, int *y, int *w, int *h);   /* window pixels, last fe_hud */
int fe_current_scene(void);

typedef struct {
    const char *data_dir;            /* existing data folder (persist.c) */
    const char *launcher;            /* launcher executable for "Quit to launcher", or NULL */
    const uint8_t *image;            /* the verified, patched cartridge (header + PRG) */
    size_t image_len;
    const char *battery_path;        /* battery file, written atomically when it changes */
    const uint8_t *battery;          /* battery contents at boot, or NULL */
} FeConfig;

/* Host requests, read with fe_take_requests(). */
enum { FE_REQ_FULLSCREEN = 1, FE_REQ_QUIT = 2, FE_REQ_LAUNCHER = 4, FE_REQ_AUDIO_RESET = 8 };

int  fe_init(const FeConfig *config, char *error, size_t error_len);
void fe_shutdown(void);                 /* syncs the battery save */

/* Input. Keys are SDL scancodes (USB HID usages). */
void fe_key(int scancode, int down, int repeat);
void fe_pad_button(int button, int down);
void fe_pad_axis(int axis, int value);  /* 0 left x, 1 left y, 4 left trigger, 5 right trigger; -32768..32767 */
void fe_pad_connected(int connected, int family);
void fe_focus(int focused);

/* Time in milliseconds, for repeat, timeouts, notices and transitions. */
void fe_update(double now_ms);

int      fe_running(void);              /* 1 when the host should emulate frames */
int      fe_speed(void);                /* frames per paced frame: 1, or the fast-forward speed */
void     fe_frame(void);                /* runs one frame with the current input */
size_t   fe_audio(const int16_t **samples);   /* the frame's samples, volume applied */
/* Menu sounds (and the volume preview) waiting to play while the game is
 * paused. Returns 0 when there are none. */
size_t   fe_ui_audio(const int16_t **samples);
int      fe_take_requests(void);
int      fe_fullscreen(void);           /* current setting */

void            fe_layout(int window_w, int window_h, FeLayout *out);
const uint32_t *fe_picture(void);       /* 256x240 */
int             fe_tv_aspect(void);     /* 1 when the picture is shown at 4:3 */
/* Draws the overlay for the given layout. Returns NULL when there is nothing
 * to draw this frame. */
const uint32_t *fe_overlay(const FeLayout *layout);
/* Software composition of the whole window, for tests and captures. */
void fe_compose(int window_w, int window_h, uint32_t *out);

/* Frame pacing for a window presented with VSync (pacing.c). Each pass of
 * its loop the host calls fe_pacing_frames() with the seconds since the last
 * call, runs that many frames (each fe_speed() long), and stretches their
 * audio by fe_pacing_audio_ratio() through fe_resample(). It presents every
 * pass in lockstep, otherwise when a frame ran, and reports the time between
 * presents to fe_pacing_presented(). */
enum { FE_PACE_TIMER, FE_PACE_LOCKSTEP };   /* by time between presents; one frame every `every` */
typedef struct {
    int mode, every, count;      /* every: 0 when the refresh has no lockstep */
    double refresh, acc;         /* presents per second; frames owed */
    double window[30];           /* present intervals, to confirm lockstep */
    int window_n, warmup;
} FePacing;
#define FE_PACE_WINDOW 30
void   fe_pacing_init(FePacing *p, double refresh_hz);   /* 0 when unknown */
int    fe_pacing_frames(FePacing *p, double elapsed_s);
void   fe_pacing_presented(FePacing *p, double interval_s);
double fe_pacing_speed(const FePacing *p);               /* game speed relative to the console */
double fe_pacing_audio_ratio(const FePacing *p, double queued_s, double target_s);
typedef struct { double pos; int16_t last; } FeResampler;
size_t fe_resample(FeResampler *r, const int16_t *in, size_t n, double ratio, int16_t *out, size_t cap);

/* Test and diagnostic probes. */
int  fe_menu_open(void);
int  fe_paused(void);
const char *fe_menu_page_name(void);
int  fe_menu_focus(void);
int  fe_menu_tab(void);
const char *fe_menu_focus_label(void);
const char *fe_last_notice(void);
int  fe_setting(const char *key);       /* settings.ini key, -1 if unknown */
int  fe_binding(const char *action_id, int pad, int index);   /* pad: 0 keys (index 0/1), 1 pad */
int  fe_prompt_rect(int *x, int *y, int *w, int *h);   /* the last drawn prompt, in picture pixels */
int  fe_last_device_is_pad(void);
int  fe_label_family(void);
/* The explored-rooms map. */
int  fe_map_open(void);
int  fe_map_page(void);                 /* page shown, -1 for none */
const char *fe_map_page_name(void);
int  fe_map_visited(int room);
int  fe_map_saved(int room);           /* visited at the game's last save */
int  fe_map_room_placed(int room);
int  fe_map_room_real(int room);           /* not a placeholder of the door table */
const char *fe_map_room_area(int room);   /* the map page's name, or "" */
int  fe_map_door(int room, int door);  /* 1 open, 2 locked, 0 not a door now, -1 no such door */
int  fe_map_warp_door(int room);       /* the door Teleport lands at, or -1 */
int  fe_map_check_layout(char *message, size_t len);   /* rooms placed, or 0 with the problem */
void fe_first_start_preset(void);   /* the window's first start, with no settings file: the Modern preset */
