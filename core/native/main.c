/* Native host for Sweet Home. The launcher starts it; frontend/ owns input,
 * the in-game menu, settings, saves and prompts.
 *
 *   sweet-home.exe --rom <file.nes> [--ips <SH100.IPS>] [--data-dir <folder>] [--launcher <exe>]
 *       Opens the game window. Controls are in docs/frontend.md and in the
 *       game's menu (Esc, or View/Share/Minus on a gamepad). The battery
 *       save loads at boot and is written whenever the game changes it.
 *       --launcher names the program "Quit to launcher" starts. --window WxH sets
 *       the starting window size (default 768x720).
 *
 *   sweet-home.exe --rom ... --ips ... --headless --input <file> --hash-out <file>
 *       [--events] [--raw-state <file>] [--checkpoint <frame>]
 *       Runs without a window and writes "frame memhash pixel-sha256 samples\n *       audio-fnv" per frame, for parity with the WebAssembly core.
 *       Plain input is one NES button byte per frame. With --events each frame
 *       is: buttons, event count, events. Events run before the frame:
 *         1-4 shortcut (Party, Item, Team, Look)  5 Confirm press
 *         6/7 fast text on/off                    8 restore the checkpoint
 *       --raw-state loads a native machine state first and makes it the
 *       checkpoint. --checkpoint N saves the checkpoint after frame N.
 *       (Browser states cannot load here: upstream states are raw structure
 *       dumps, and wasm32 and x64 lay those out differently.)
 *
 * The ROM and IPS are read, verified and patched in memory. Nothing is
 * written beside them. */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cartridge.h"
#include "machine.h"
#include "persist.h"
#include "recomp_mod/sha256.h"
#include "utf8_path.h"
#include "../../frontend/fe.h"
/* The CRT's rows on up to eight threads, started once and kept waiting
 * (starting them every frame cost time the frame did not have). */
typedef struct { int y0, y1; SDL_sem *go, *done; } FilterJob;
static FilterJob filter_jobs[8];
static int filter_threads;   /* workers running, besides the main thread */
static int filter_worker(void *p) {
    FilterJob *j = p;
    for (;;) {
        SDL_SemWait(j->go);
        fe_filter_rows(j->y0, j->y1);
        SDL_SemPost(j->done);
    }
    return 0;
}
static void filter_run(int rows) {
    static int started;
    if (!started) {
        started = 1;
        int n = SDL_GetCPUCount();
        if (n > 8) n = 8;
        for (int i = 1; i < n; i++) {
            FilterJob *j = &filter_jobs[filter_threads + 1];
            j->go = SDL_CreateSemaphore(0);
            j->done = SDL_CreateSemaphore(0);
            if (!j->go || !j->done) break;
            SDL_Thread *t = SDL_CreateThread(filter_worker, "crt", j);
            if (!t) break;
            SDL_DetachThread(t);
            filter_threads++;
        }
    }
    int n = filter_threads + 1;
    for (int i = 0; i < n; i++) { filter_jobs[i].y0 = rows * i / n; filter_jobs[i].y1 = rows * (i + 1) / n; }
    for (int i = 1; i < n; i++) SDL_SemPost(filter_jobs[i].go);
    fe_filter_rows(filter_jobs[0].y0, filter_jobs[0].y1);
    for (int i = 1; i < n; i++) SDL_SemWait(filter_jobs[i].done);
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = sh_fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = size > 0 ? malloc((size_t)size) : NULL;
    if (data && fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); data = NULL; }
    fclose(f);
    *len = data ? (size_t)size : 0;
    return data;
}

static int usage(void) {
    fprintf(stderr, "usage: sweet-home --rom <file.nes> [--ips <SH100.IPS>] [--data-dir <folder>]\n"
                    "       sweet-home --rom ... --ips ... --headless --input <file> --hash-out <file> [--events] [--raw-state <file>]\n");
    return 2;
}

static void apply_event(uint8_t event, const uint8_t *raw, size_t raw_len) {
    char error[256];
    if (event >= 1 && event <= 4) sh_shortcut(event);
    else if (event == 5) sh_confirm_press();
    else if (event == 6 || event == 7) sh_fast_text(event == 6);
    else if (event == 8 && raw && !sh_machine_restore(raw, raw_len, error, sizeof(error)))
        fprintf(stderr, "Restore failed: %s\n", error);
}

static int headless(const char *input_path, const char *hash_path, int events, const char *raw_path, unsigned checkpoint) {
    size_t input_len = 0, raw_len = 0;
    uint8_t *input = read_file(input_path, &input_len), *raw = NULL;
    FILE *out = sh_fopen(hash_path, "w");
    char error[256];
    if (!input || !out) { fprintf(stderr, "Cannot open the input or hash file.\n"); return 1; }
    if (raw_path) {
        raw = read_file(raw_path, &raw_len);
        if (!raw || !sh_machine_restore(raw, raw_len, error, sizeof(error))) {
            fprintf(stderr, "Cannot load the raw state: %s\n", raw ? error : "unreadable");
            return 1;
        }
    }
    unsigned f = 0;
    for (size_t pos = 0; pos < input_len; ) {
        uint8_t buttons = input[pos++];
        if (events) {
            if (pos >= input_len) { fprintf(stderr, "Truncated event record.\n"); return 1; }
            uint8_t count = input[pos++];
            if (pos + count > input_len) { fprintf(stderr, "Truncated event record.\n"); return 1; }
            for (uint8_t i = 0; i < count; i++) apply_event(input[pos++], raw, raw_len);
        }
        sh_machine_frame(buttons);
        f++;
        const int16_t *samples;
        size_t n = sh_machine_audio(&samples);
        uint32_t fnv = 2166136261u;
        const uint8_t *bytes = (const uint8_t *)samples;
        for (size_t i = 0; i < n * 2; i++) fnv = (fnv ^ bytes[i]) * 16777619u;
        /* After the frame's audio is drained, as a player's save would be.
         * Buffered samples are part of the machine state. */
        if (f == checkpoint) {
            free(raw);
            if (!sh_machine_save(&raw, &raw_len, error, sizeof(error))) { fprintf(stderr, "Checkpoint: %s\n", error); return 1; }
        }
        uint8_t hash[32];
        char hex[65];
        rmod_sha256_compute(sh_machine_rgba(), 256 * 240 * 4, hash);
        sh_hex(hash, 32, hex);
        fprintf(out, "%u %016llx %s %u %08x\n", f, (unsigned long long)sh_machine_memory_hash(), hex, (unsigned)n, fnv);
    }
    fclose(out);
    free(input);
    free(raw);
    extern unsigned long sh_mirror_writes;
    printf("Ran %u frames. Compiled share of CPU cycles: %.6f. Mirroring register writes: %lu\n",
           f, sh_machine_compiled_share(), sh_mirror_writes);
    fflush(stdout);
    return 0;
}

/* The window. Input, the menu, settings, saves and prompts live in
 * frontend/ (fe.h); this host only moves events, frames, audio and pictures. */
_Static_assert(FE_PAD_A == SDL_CONTROLLER_BUTTON_A && FE_PAD_TOUCHPAD == SDL_CONTROLLER_BUTTON_TOUCHPAD &&
               FE_PAD_LB == SDL_CONTROLLER_BUTTON_LEFTSHOULDER && FE_PAD_RIGHT == SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
               "fe.h gamepad numbering follows SDL_GameControllerButton");

static int pad_family(SDL_GameController *pad) {
    switch (SDL_GameControllerGetType(pad)) {
    case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5:
        return FE_FAMILY_PLAYSTATION;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return FE_FAMILY_SWITCH;
    default: return FE_FAMILY_XBOX;
    }
}

/* The window's display refresh rate in Hz, 0 when unknown. SDL reports whole
 * numbers, so 59 and 119 stand for the NTSC rates 59.94 and 119.88. */
static double display_refresh(SDL_Window *window) {
    /* Developer aid: SH_DEBUG_REFRESH claims a rate, to try the pacing's
     * checks on another display. */
    const char *claimed = getenv("SH_DEBUG_SHOT") ? getenv("SH_DEBUG_REFRESH") : NULL;
    if (claimed) return atof(claimed);
    SDL_DisplayMode mode;
    int display = SDL_GetWindowDisplayIndex(window);
    if (display < 0 || SDL_GetCurrentDisplayMode(display, &mode) || mode.refresh_rate <= 0) return 0;
    return mode.refresh_rate % 60 == 59 ? (mode.refresh_rate + 1) * 1000.0 / 1001.0 : mode.refresh_rate;
}

static int window_w = 256 * 3, window_h = 240 * 3;

static int windowed(const FeConfig *config, const char *data_override) {
    char error[512];
    SDL_SetMainReady();
    /* Positional buttons: "A" is always the south button, as AGENTS.md maps
     * Confirm. Switch labels are drawn from the label family instead. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    /* The window and taskbar use the icon linked into the exe (game.rc). */
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    if (!fe_init(config, error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    fe_first_start_preset();   /* a first start is Modern (owner request, December 6, 2026) */
    SDL_Window *window = SDL_CreateWindow("Sweet Home", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          window_w, window_h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                          (fe_fullscreen() ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    int vsync = fe_setting("vsync") == 1;
    SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED |
                                                         (vsync ? SDL_RENDERER_PRESENTVSYNC : 0)) : NULL;
    if (!window || !renderer) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    /* The picture: 256 columns, or in Wide as many as reach the window's edges
     * (fe_wide_picture); recreated when that changes. */
    SDL_Texture *game = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 240);
    int game_cols = 256, game_rows = 240, game_k = 1, game_linear = 0;
    SDL_Texture *overlay = NULL, *hud = NULL;
    int overlay_w = 0, overlay_h = 0, hud_w = 0, hud_h = 0;
    SDL_AudioSpec want = {0}, have;
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    SDL_AudioDeviceID audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio) SDL_PauseAudioDevice(audio, 0);
    SDL_GameController *pad = NULL;
    /* NTSC frame period. Audio sets the pace when it is available. */
    const double period = 1.0 / 60.0988;
    const Uint32 target_queue = 48000 / 60 * 3 * sizeof(int16_t);
    Uint64 freq = SDL_GetPerformanceFrequency(), next = SDL_GetPerformanceCounter(), start = next;
    double last_render = -1000;
    /* With VSync, one present per display refresh paces the frames
     * (frontend/pacing.c) and the audio is resampled to keep up. */
    FePacing pacing;
    FeResampler resampler = {0};
    static int16_t stretched[4096];
    fe_pacing_init(&pacing, display_refresh(window));
    Uint64 last_pass = next, last_present = next;
    int stat_frames = 0, stat_loops = 0, stat_presents = 0;
    double stat_at = 0, stat_low = 1e9, stat_high = 0;
    int running = 1, quit_to_launcher = 0, shot_pending = 0, shots = 0;
    /* Developer aid: with SH_DEBUG_SHOT set to a folder, F12 saves what the
     * renderer drew (BMP) and key presses are logged. Not used by players. */
    const char *debug_shot = getenv("SH_DEBUG_SHOT");
    /* SH_DEBUG_KEYS="ms:scancode,..." presses keys at those times (69 = F12
     * takes a shot), without going through the OS. */
    const char *debug_keys = debug_shot ? getenv("SH_DEBUG_KEYS") : NULL;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: running = 0; break;
            case SDL_KEYDOWN: case SDL_KEYUP:
                if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
                    if (!e.key.repeat) { fe_key(SDL_SCANCODE_F11, 1, 0); fe_key(SDL_SCANCODE_F11, 0, 0); }
                    break;
                }
                if (debug_shot && e.type == SDL_KEYDOWN) {
                    printf("key %d%s\n", e.key.keysym.scancode, e.key.repeat ? " repeat" : "");
                    if (e.key.keysym.scancode == SDL_SCANCODE_F12) { shot_pending = 1; break; }
                }
                fe_key(e.key.keysym.scancode, e.type == SDL_KEYDOWN, e.key.repeat);
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!pad && (pad = SDL_GameControllerOpen(e.cdevice.which))) fe_pad_connected(1, pad_family(pad));
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
                    SDL_GameControllerClose(pad); pad = NULL;
                    fe_pad_connected(0, 0);
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
                if (pad && e.cbutton.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)))
                    fe_pad_button(e.cbutton.button, e.type == SDL_CONTROLLERBUTTONDOWN);
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (pad && e.caxis.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)))
                    fe_pad_axis(e.caxis.axis, e.caxis.value);
                break;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) fe_focus(0);
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) fe_focus(1);
                if (e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED || e.window.event == SDL_WINDOWEVENT_RESTORED)
                    fe_pacing_init(&pacing, display_refresh(window));
                break;
            }
        }
        double now_ms = (double)(SDL_GetPerformanceCounter() - start) * 1000.0 / (double)freq;
        while (debug_keys && *debug_keys) {
            double at; int sc, used;
            if (sscanf(debug_keys, "%lf:%d%n", &at, &sc, &used) != 2) { debug_keys = NULL; break; }
            if (now_ms < at) break;
            debug_keys += used + (debug_keys[used] == ',');
            printf("script key %d at %.0f ms\n", sc, now_ms);
            if (sc == SDL_SCANCODE_F12) shot_pending = 1;
            else { fe_key(sc, 1, 0); fe_key(sc, 0, 0); }
        }
        fe_update(now_ms);
        int requests = fe_take_requests();
        if (requests & FE_REQ_AUDIO_RESET) {
            if (audio) SDL_ClearQueuedAudio(audio);
            next = SDL_GetPerformanceCounter();
        }
        if (requests & (FE_REQ_QUIT | FE_REQ_LAUNCHER)) {
            running = 0;
            quit_to_launcher = (requests & FE_REQ_LAUNCHER) != 0;
        }
        if (vsync != (fe_setting("vsync") == 1)) {
            vsync = !vsync;
            SDL_RenderSetVSync(renderer, vsync);
            fe_pacing_init(&pacing, display_refresh(window));
            next = SDL_GetPerformanceCounter();
        }
        int full = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        if (full != fe_fullscreen()) SDL_SetWindowFullscreen(window, fe_fullscreen() ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);

        int ran = 0;
        if (vsync) {
            /* Frames for this refresh, then their audio stretched to the
             * display's pace. The queue is topped up with silence when it
             * runs low (start, a reset, the end of a pause). */
            Uint64 now = SDL_GetPerformanceCounter();
            int frames = fe_pacing_frames(&pacing, (double)(now - last_pass) / (double)freq);
            last_pass = now;
            const double target = (double)target_queue / sizeof(int16_t) / 48000.0;
            if (audio && fe_running()) {
                double queued = (double)SDL_GetQueuedAudioSize(audio) / sizeof(int16_t) / 48000.0;
                if (queued < target / 4) {
                    static const int16_t silence[2400];
                    size_t gap = (size_t)((target - queued) * 48000.0);
                    if (gap > 2400) gap = 2400;
                    SDL_QueueAudio(audio, silence, (Uint32)(gap * sizeof(int16_t)));
                } else if (queued > target * 4) SDL_ClearQueuedAudio(audio);
            }
            for (int f = 0; f < frames && fe_running(); f++) {
                int batch = fe_speed();
                const int16_t *samples;
                size_t n = 0;
                for (int i = 0; i < batch && fe_running(); i++) { fe_frame(); n = fe_audio(&samples); }
                if (audio && n) {
                    double queued = (double)SDL_GetQueuedAudioSize(audio) / sizeof(int16_t) / 48000.0;
                    size_t m = fe_resample(&resampler, samples, n, fe_pacing_audio_ratio(&pacing, queued, target),
                                           stretched, sizeof(stretched) / sizeof(stretched[0]));
                    SDL_QueueAudio(audio, stretched, (Uint32)(m * sizeof(int16_t)));
                }
                ran = 1;
                stat_frames++;
            }
            if (!fe_running()) {
                const int16_t *ui;
                size_t n = fe_ui_audio(&ui);
                if (audio && n) SDL_QueueAudio(audio, ui, (Uint32)(n * sizeof(int16_t)));
            }
        } else if (fe_running()) {
            Uint64 now = SDL_GetPerformanceCounter();
            while (audio ? SDL_GetQueuedAudioSize(audio) < target_queue : now >= next) {
                /* Fast-forward runs several frames per paced frame. Audio is
                 * silent then, and one frame's worth keeps the pacing. */
                int batch = fe_speed();
                const int16_t *samples;
                size_t n = 0;
                for (int i = 0; i < batch && fe_running(); i++) { fe_frame(); n = fe_audio(&samples); }
                if (audio && n) SDL_QueueAudio(audio, samples, (Uint32)(n * sizeof(int16_t)));
                next += (Uint64)(period * (double)freq);
                ran = 1;
                if (!audio || !fe_running()) break;
            }
        } else {
            /* Menu and wheel sounds while the game is paused. */
            const int16_t *ui;
            size_t n = fe_ui_audio(&ui);
            if (audio && n) SDL_QueueAudio(audio, ui, (Uint32)(n * sizeof(int16_t)));
        }
        /* Lockstep presents every pass. Otherwise a present follows a new
         * frame, and a timer keeps the menu moving while the game is paused
         * (with VSync it waits longer while the game runs, so that no
         * present falls between frames). */
        double redraw = vsync && fe_running() ? 50.0 : 16.0;
        int render = ran || now_ms - last_render >= redraw || (vsync && pacing.mode == FE_PACE_LOCKSTEP);
        if (render) {
            last_render = now_ms;
            int ww, wh;
            SDL_GetRendererOutputSize(renderer, &ww, &wh);
            FeLayout l;
            fe_layout(ww, wh, &l);
            const uint32_t *picture = fe_wide_picture(&l);
            /* Settings, Display, Filter (frontend/filter.c): the game texture is
             * k times the picture and is drawn over the same rectangle. */
            int filter = fe_filter_mode();
            /* Columns pic_e..pic_e+255 land exactly on the game rectangle. */
            float sx = (float)l.game_w / 256.0f;
            const uint32_t *source = picture, *panels = NULL;
            int src_w = l.pic_w, src_h = 240, crt_hud = 0;
            SDL_FRect dst = {(float)l.game_x - l.pic_e * sx, (float)l.game_y, l.pic_w * sx, (float)l.game_h};
            if (filter == FE_FILTER_CRT && l.panels) {
                /* The panels go through the tube too (fe_crt_source). */
                panels = fe_hud(&l);
                FeCrtSource cs;
                const uint32_t *whole = fe_crt_source(&l, picture, panels, ww, wh, &cs);
                if (whole) {
                    source = whole; src_w = cs.w; src_h = cs.h; crt_hud = 1;
                    dst = (SDL_FRect){cs.x, cs.y, cs.w * cs.cw, cs.h * cs.ch};
                }
            }
            int fk = fe_filter_scale_size(filter, src_w, src_h, l.game_h);
            const uint32_t *filtered = fe_filter_begin(filter, source, src_w, src_h, fk);
            if (filtered) {
                filter_run(src_h * fk);   /* the rows on up to eight threads */
            } else { filtered = source; fk = 1; }
            int linear = fe_filter_linear(filter);
            if (game_cols != src_w || game_rows != src_h || game_k != fk || game_linear != linear) {
                SDL_Texture *t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, src_w * fk, src_h * fk);
                if (t) {
                    SDL_SetTextureScaleMode(t, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
                    SDL_DestroyTexture(game); game = t; game_cols = src_w; game_rows = src_h; game_k = fk; game_linear = linear;
                }
            }
            uint32_t clear = fe_clear_color();
            SDL_SetRenderDrawColor(renderer, (Uint8)(clear >> 16), (Uint8)(clear >> 8), (Uint8)clear, 255);
            SDL_RenderClear(renderer);
            if (game_cols == src_w && game_rows == src_h && game_k == fk) {
                SDL_UpdateTexture(game, NULL, filtered, src_w * fk * 4);
                SDL_RenderCopyF(renderer, game, NULL, &dst);
            }
            if (!crt_hud) panels = fe_hud(&l);
            if (panels && !crt_hud) {
                if (!hud || hud_w != l.hud_w || hud_h != l.hud_h) {
                    if (hud) SDL_DestroyTexture(hud);
                    hud = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, l.hud_w, l.hud_h);
                    if (hud) SDL_SetTextureBlendMode(hud, SDL_BLENDMODE_BLEND);
                    hud_w = l.hud_w; hud_h = l.hud_h;
                }
                if (hud) {
                    SDL_UpdateTexture(hud, NULL, panels, l.hud_w * 4);
                    SDL_Rect hr = {l.hud_x, l.hud_y, l.hud_w * l.hud_scale, l.hud_h * l.hud_scale};
                    SDL_RenderCopy(renderer, hud, NULL, &hr);
                }
            }
            const uint32_t *ov = fe_overlay(&l);
            if (ov) {
                if (!overlay || overlay_w != l.canvas_w || overlay_h != l.canvas_h) {
                    if (overlay) SDL_DestroyTexture(overlay);
                    overlay =SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, l.canvas_w, l.canvas_h);
                    if (overlay) SDL_SetTextureBlendMode(overlay, SDL_BLENDMODE_BLEND);
                    overlay_w = l.canvas_w; overlay_h = l.canvas_h;
                }
                if (overlay) {
                    SDL_UpdateTexture(overlay, NULL, ov, l.canvas_w * 4);
                    SDL_Rect o = {l.canvas_x, l.canvas_y, l.canvas_w * l.canvas_scale, l.canvas_h * l.canvas_scale};
                    SDL_RenderCopy(renderer, overlay, NULL, &o);
                }
            }
            if (shot_pending) {
                shot_pending = 0;
                SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, ww, wh, 32, SDL_PIXELFORMAT_ARGB8888);
                if (s && !SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch)) {
                    char path[1200];
                    snprintf(path, sizeof(path), "%s/shot-%d.bmp", debug_shot, ++shots);
                    SDL_SaveBMP(s, path);
                    printf("saved %s\n", path);
                    printf("output %dx%d game %d,%d %dx%d hud %dx%d@%d at %d,%d wide %d panels %d columns %d\n", ww, wh, l.game_x, l.game_y,
                           l.game_w, l.game_h, l.hud_w, l.hud_h, l.hud_scale, l.hud_x, l.hud_y, l.wide, l.panels, l.pic_w);
                }
                if (s) SDL_FreeSurface(s);
            }
            SDL_RenderPresent(renderer);
            if (vsync) {
                Uint64 presented = SDL_GetPerformanceCounter();
                fe_pacing_presented(&pacing, (double)(presented - last_present) / (double)freq);
                last_present = presented;
                stat_presents++;
            }
        }
        /* With VSync the present waits for the display; without it (or when
         * the driver ignores it) a short sleep keeps the loop from spinning. */
        if (!vsync || (!render && pacing.mode == FE_PACE_TIMER)) SDL_Delay(1);
        if (debug_shot) {   /* pacing statistics every two seconds */
            double q = audio ? SDL_GetQueuedAudioSize(audio) / 96.0 : 0;   /* ms at 48 kHz mono */
            stat_loops++;
            if (q < stat_low) stat_low = q;
            if (q > stat_high) stat_high = q;
            if (now_ms - stat_at >= 2000) {
                printf("pacing vsync %d mode %d refresh %.2f every %d: %.2f frames/s, %.1f presents/s, %.1f loops/s, queue %.0f-%.0f ms\n",
                       vsync, pacing.mode, pacing.refresh, pacing.every, stat_frames * 1000.0 / (now_ms - stat_at), stat_presents * 1000.0 / (now_ms - stat_at),
                       stat_loops * 1000.0 / (now_ms - stat_at), stat_low, stat_high);
                fflush(stdout);
                stat_at = now_ms; stat_frames = stat_loops = stat_presents = 0; stat_low = 1e9; stat_high = 0;
            }
        }
    }
    fe_shutdown();
    if (pad) SDL_GameControllerClose(pad);
    if (audio) SDL_CloseAudioDevice(audio);
    if (overlay) SDL_DestroyTexture(overlay);
    if (hud) SDL_DestroyTexture(hud);
    SDL_DestroyTexture(game);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (quit_to_launcher && config->launcher) {
        char args[1200] = "";
        if (data_override) snprintf(args, sizeof(args), "--data-dir \"%s\"", data_override);
        if (!sh_spawn(config->launcher, args)) fprintf(stderr, "Could not start the launcher %s\n", config->launcher);
    }
    return 0;
}


int main(int argc, char **argv) {
    sh_utf8_argv(&argc, &argv);
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *rom_path = NULL, *ips_path = NULL, *input = NULL, *hash_out = NULL, *raw = NULL, *data_override = NULL, *launcher = NULL;
    int is_headless = 0, events = 0;
    unsigned checkpoint = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom_path = argv[++i];
        else if (!strcmp(argv[i], "--ips") && i + 1 < argc) ips_path = argv[++i];
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) input = argv[++i];
        else if (!strcmp(argv[i], "--hash-out") && i + 1 < argc) hash_out = argv[++i];
        else if (!strcmp(argv[i], "--raw-state") && i + 1 < argc) raw = argv[++i];
        else if (!strcmp(argv[i], "--data-dir") && i + 1 < argc) data_override = argv[++i];
        else if (!strcmp(argv[i], "--launcher") && i + 1 < argc) launcher = argv[++i];
        else if (!strcmp(argv[i], "--window") && i + 1 < argc && sscanf(argv[++i], "%dx%d", &window_w, &window_h) == 2) {}
        else if (!strcmp(argv[i], "--checkpoint") && i + 1 < argc) checkpoint = (unsigned)strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--events")) events = 1;
        else if (!strcmp(argv[i], "--headless")) is_headless = 1;
        else return usage();
    }
    /* --ips is not needed for a ROM that is already translated. */
    if (!rom_path || (is_headless && (!input || !hash_out))) return usage();
    size_t rom_len, ips_len = 0;
    uint8_t *rom = read_file(rom_path, &rom_len), *ips = ips_path ? read_file(ips_path, &ips_len) : NULL;
    if (!rom || (ips_path && !ips)) { fprintf(stderr, "Cannot read the ROM or IPS.\n"); return 1; }
    static ShCartridge cart;
    if (!sh_prepare(rom, rom_len, ips, ips_len, &cart)) {
        if (cart.log[0]) fprintf(stderr, "%s\n", cart.log);
        fprintf(stderr, "%s\n", cart.error);
        return 1;
    }
    free(rom);
    free(ips);
    printf("%s\n", cart.log);
    char error[512];
    if (is_headless) {
        /* Tests start from a cold machine with no battery save. */
        if (!sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error))) {
            fprintf(stderr, "%s\n", error);
            return 1;
        }
        return headless(input, hash_out, events, raw, checkpoint);
    }
    char data_dir[1024], battery_path[1100];
    static uint8_t battery[8192];
    if (!sh_data_dir(data_override, data_dir, sizeof(data_dir), error, sizeof(error))) {
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    sh_battery_path(data_dir, battery_path, sizeof(battery_path));
    int found = sh_battery_load(battery_path, battery, error, sizeof(error));
    if (found < 0) {
        /* Refuse instead of starting fresh: the next write would replace it. */
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    printf("Battery save: %s (%s)\n", battery_path, found ? "loaded" : "none yet");
    if (!sh_machine_boot(cart.image, sizeof(cart.image), found ? battery : NULL, found ? 8192 : 0,
                         error, sizeof(error))) {
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    FeConfig config = {data_dir, launcher, cart.image, sizeof(cart.image), battery_path, found == 1 ? battery : NULL};
    return windowed(&config, data_override);
}
