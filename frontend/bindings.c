/* One action model; keyboard keys and gamepad buttons map onto it.
 * Defaults: AGENTS.md "Input and controls" and the owner's layout of
 * December 1, 2026 (docs/frontend.md, "Controls"). The keyboard is playable
 * with the left hand alone. */
#include <string.h>
#include "fe_internal.h"

enum {   /* SDL scancodes (USB HID usage IDs) */
    K_A = 4, K_C = 6, K_D = 7, K_E = 8, K_F = 9, K_G = 10, K_Q = 20, K_R = 21, K_S = 22, K_T = 23, K_W = 26, K_X = 27, K_Z = 29,
    K_1 = 30, K_2, K_3, K_4, K_5, K_RETURN = 40, K_ESCAPE = 41, K_BACKSPACE = 42, K_TAB = 43, K_SPACE = 44,
    K_F1 = 58, K_F2 = 59, K_F3 = 60, K_F4 = 61, K_F11 = 68, K_F12 = 69,
    K_RIGHT = 79, K_LEFT = 80, K_DOWN = 81, K_UP = 82, K_KP_ENTER = 88,
    K_LCTRL = 224, K_LSHIFT, K_LALT, K_LGUI, K_RCTRL, K_RSHIFT, K_RALT, K_RGUI
};

const FeActionInfo fe_actions[ACT_COUNT] = {
    [ACT_CONFIRM] = {"confirm", "Confirm", 128, {K_E, 0}, FE_PAD_A},
    [ACT_BACK] = {"back", "Back", 64, {K_Q, K_TAB}, FE_PAD_B},
    [ACT_SELECT] = {"select", "Select", 32, {K_G, 0}, FE_PAD_LSTICK},
    [ACT_START] = {"start", "Start", 16, {K_SPACE, 0}, FE_PAD_RSTICK},
    [ACT_UP] = {"up", "Up", 8, {K_UP, K_W}, FE_PAD_UP},
    [ACT_DOWN] = {"down", "Down", 4, {K_DOWN, K_S}, FE_PAD_DOWN},
    [ACT_LEFT] = {"left", "Left", 2, {K_LEFT, K_A}, FE_PAD_LEFT},
    [ACT_RIGHT] = {"right", "Right", 1, {K_RIGHT, K_D}, FE_PAD_RIGHT},
    [ACT_PAUSE] = {"pause", "Map", 0, {K_T, 0}, FE_PAD_BACK},   /* id kept: settings.ini key.pause */
    [ACT_MENU] = {"menu", "Menu", 0, {K_ESCAPE, 0}, FE_PAD_START},
    [ACT_SWITCH] = {"switch", "Next character", 0, {K_X, 0}, FE_PAD_LB},
    [ACT_ITEMS] = {"items", "Items", 0, {K_R, 0}, FE_PAD_X},
    [ACT_LOOK] = {"look", "Look", 0, {K_F, 0}, FE_PAD_Y},
    [ACT_INVITE] = {"invite", "Invite", 0, {K_C, 0}, FE_PAD_RB},
    [ACT_QUICK_SAVE] = {"quick_save", "Quick save", 0, {K_F2, 0}, -1},
    [ACT_QUICK_LOAD] = {"quick_load", "Quick load", 0, {K_F3, 0}, -1},
    [ACT_FAST_FORWARD] = {"fast_forward", "Fast-forward", 0, {K_LSHIFT, 0}, FE_PAD_RT},
    [ACT_CHOOSE1] = {"choose1", "Character 1", 0, {K_1, 0}, -1},
    [ACT_CHOOSE2] = {"choose2", "Character 2", 0, {K_2, 0}, -1},
    [ACT_CHOOSE3] = {"choose3", "Character 3", 0, {K_3, 0}, -1},
    [ACT_CHOOSE4] = {"choose4", "Character 4", 0, {K_4, 0}, -1},
    [ACT_CHOOSE5] = {"choose5", "Character 5", 0, {K_5, 0}, -1},
};

/* Bindings version 1 (Phases 4-6) defaults. A file still holding one of these
 * for an action is upgraded to the current default (settings.c). */
const FeBinding fe_defaults_v1[ACT_COUNT] = {
    [ACT_CONFIRM] = {{K_E, 0}, FE_PAD_A}, [ACT_BACK] = {{K_Q, K_TAB}, FE_PAD_B},
    [ACT_SELECT] = {{K_RSHIFT, 0}, FE_PAD_X}, [ACT_START] = {{K_SPACE, 0}, FE_PAD_START},
    [ACT_UP] = {{K_UP, K_W}, FE_PAD_UP}, [ACT_DOWN] = {{K_DOWN, K_S}, FE_PAD_DOWN},
    [ACT_LEFT] = {{K_LEFT, K_A}, FE_PAD_LEFT}, [ACT_RIGHT] = {{K_RIGHT, K_D}, FE_PAD_RIGHT},
    [ACT_PAUSE] = {{K_T, 0}, FE_PAD_Y}, [ACT_MENU] = {{K_ESCAPE, 0}, FE_PAD_BACK},
    [ACT_SWITCH] = {{K_X, 0}, FE_PAD_LSTICK}, [ACT_ITEMS] = {{K_R, 0}, FE_PAD_LB},
    [ACT_LOOK] = {{K_F, 0}, FE_PAD_RB}, [ACT_INVITE] = {{K_C, 0}, FE_PAD_RSTICK},
    [ACT_QUICK_SAVE] = {{K_F2, 0}, -1}, [ACT_QUICK_LOAD] = {{K_F4, 0}, -1},
    [ACT_FAST_FORWARD] = {{K_LSHIFT, 0}, FE_PAD_RT},
    [ACT_CHOOSE1] = {{K_1, 0}, -1}, [ACT_CHOOSE2] = {{K_2, 0}, -1}, [ACT_CHOOSE3] = {{K_3, 0}, -1},
    [ACT_CHOOSE4] = {{K_4, 0}, -1}, [ACT_CHOOSE5] = {{K_5, 0}, -1},
};

void fe_default_bindings(FeBinding out[ACT_COUNT]) {
    for (int a = 0; a < ACT_COUNT; a++) {
        for (int k = 0; k < FE_KEYS; k++) out[a].key[k] = fe_actions[a].key[k];
        out[a].pad = fe_actions[a].pad;
    }
}

int fe_binding_owner(const FeBinding b[ACT_COUNT], int is_pad, int code, int except) {
    if (is_pad ? code < 0 : code <= 0) return -1;
    for (int a = 0; a < ACT_COUNT; a++) {
        if (a == except) continue;
        if (is_pad ? b[a].pad == code : (b[a].key[0] == code || b[a].key[1] == code)) return a;
    }
    return -1;
}

int fe_key_bindable(int k) {
    return k > 0 && k < 512 && k != K_ESCAPE && k != K_F11 && k != K_LGUI && k != K_RGUI && fe_key_name(k)[0];
}

int fe_bindings_valid(const FeBinding b[ACT_COUNT]) {
    for (int a = 0; a < ACT_COUNT; a++) {
        if (b[a].pad < -1 || b[a].pad >= FE_PAD_COUNT) return 0;
        for (int k = 0; k < FE_KEYS; k++) {
            int code = b[a].key[k];
            if (code && !fe_key_bindable(code) && !(a == ACT_MENU && code == K_ESCAPE)) return 0;
            if (code && (fe_binding_owner(b, 0, code, a) >= 0 || (k == 1 && code == b[a].key[0]))) return 0;
        }
        if (fe_binding_owner(b, 1, b[a].pad, a) >= 0) return 0;
    }
    /* A gamepad must always be able to open the menu. */
    return b[ACT_MENU].pad >= 0;
}

int fe_key_is_fixed_menu(int k) {
    return k == K_RETURN || k == K_KP_ENTER || k == K_ESCAPE || k == K_BACKSPACE ||
           k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT || k == K_Z || k == K_C || k == K_R;
}

const char *fe_key_name(int k) {
    static const char *const letters[26] = {"A","B","C","D","E","F","G","H","I","J","K","L","M",
                                            "N","O","P","Q","R","S","T","U","V","W","X","Y","Z"};
    static const char *const digits[10] = {"1","2","3","4","5","6","7","8","9","0"};
    static const char *const fkeys[12] = {"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
    static const char *const keypad[11] = {"Num1","Num2","Num3","Num4","Num5","Num6","Num7","Num8","Num9","Num0","Num."};
    if (k >= 4 && k <= 29) return letters[k - 4];
    if (k >= 30 && k <= 39) return digits[k - 30];
    if (k >= K_F1 && k <= K_F12) return fkeys[k - K_F1];
    if (k >= 89 && k <= 99) return keypad[k - 89];
    switch (k) {
    case K_RETURN: return "Enter";
    case K_ESCAPE: return "Esc";
    case K_BACKSPACE: return "Bksp";
    case K_TAB: return "Tab";
    case K_SPACE: return "Space";
    case 45: return "\x05";     /* minus: drawn with our dash glyph */
    case 46: return "=";
    case 51: return ";";
    case 54: return ",";
    case 55: return ".";
    case 56: return "/";
    case 73: return "Ins";
    case 74: return "Home";
    case 75: return "PgUp";
    case 76: return "Del";
    case 77: return "End";
    case 78: return "PgDn";
    case K_RIGHT: return "\x02";
    case K_LEFT: return "\x01";
    case K_DOWN: return "\x04";
    case K_UP: return "\x03";
    case K_KP_ENTER: return "NumEn";
    case K_LCTRL: return "Ctrl";
    case K_LSHIFT: return "Shift";
    case K_LALT: return "Alt";
    case K_RCTRL: return "RCtrl";
    case K_RSHIFT: return "RShft";
    case K_RALT: return "RAlt";
    default: return "";
    }
}

const char *fe_pad_name(int b, int family) {
    static const char *const face[3][4] = {{"A","B","X","Y"}, {"Cross","Circle","Square","Triangle"}, {"B","A","Y","X"}};
    static const char *const back[3] = {"View", "Share", "Minus"};
    static const char *const start[3] = {"Menu", "Options", "Plus"};
    static const char *const shoulder[3][4] = {{"LB","RB","LT","RT"}, {"L1","R1","L2","R2"}, {"L","R","ZL","ZR"}};
    static const char *const stick[3][2] = {{"LS","RS"}, {"L3","R3"}, {"LS","RS"}};
    if (family < 0 || family > 2) family = 0;
    switch (b) {
    case FE_PAD_A: case FE_PAD_B: case FE_PAD_X: case FE_PAD_Y: return face[family][b];
    case FE_PAD_BACK: return back[family];
    case FE_PAD_START: return start[family];
    case FE_PAD_GUIDE: return family == 2 ? "Home" : family == 1 ? "PS" : "Guide";
    case FE_PAD_LSTICK: return stick[family][0];
    case FE_PAD_RSTICK: return stick[family][1];
    case FE_PAD_LB: return shoulder[family][0];
    case FE_PAD_RB: return shoulder[family][1];
    case FE_PAD_LT: return shoulder[family][2];
    case FE_PAD_RT: return shoulder[family][3];
    case FE_PAD_UP: return "\x03";
    case FE_PAD_DOWN: return "\x04";
    case FE_PAD_LEFT: return "\x01";
    case FE_PAD_RIGHT: return "\x02";
    case FE_PAD_MISC: return family == 2 ? "Capt" : family == 1 ? "Mic" : "Share";
    case FE_PAD_P1: return "P1";
    case FE_PAD_P2: return "P2";
    case FE_PAD_P3: return "P3";
    case FE_PAD_P4: return "P4";
    case FE_PAD_TOUCHPAD: return "Pad";
    default: return "";
    }
}
