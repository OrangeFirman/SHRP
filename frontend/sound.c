/* Menu sounds: short pulse-wave blips in the spirit of the NES's own square
 * channels, synthesised here (no game audio, no samples). Played only while
 * the game is paused (menu, wheel), at the game's volume setting. */
#include <math.h>
#include <string.h>
#include "fe_internal.h"

#define RATE 48000
static int16_t queue[RATE / 2];
static size_t queued;

static void note(double hz, double ms, double level) {
    size_t n = (size_t)(RATE * ms / 1000.0);
    double period = RATE / hz;
    for (size_t i = 0; i < n && queued < sizeof(queue) / sizeof(queue[0]); i++) {
        double phase = fmod((double)i, period) / period;
        double env = i < 48 ? i / 48.0 : 1.0 - (double)(i - 48) / (double)(n > 48 ? n - 48 : 1);
        double v = (phase < 0.25 ? 1.0 : -1.0) * env * level;   /* 25% duty, like the NES pulse channels */
        queue[queued++] = (int16_t)(v * 32767);
    }
}

void fe_ui_sound(int kind) {
    if (!fe.s.ui_sounds || fe.s.mute || !fe.s.volume) return;
    double level = 0.11 * fe.s.volume / 10.0;
    switch (kind) {
    case UI_MOVE: note(1046.5, 26, level); break;
    case UI_CHANGE: note(784.0, 30, level); break;
    case UI_CONFIRM: note(784.0, 34, level); note(1174.7, 46, level); break;
    case UI_BACK: note(1174.7, 34, level); note(784.0, 46, level); break;
    case UI_OPEN: note(523.3, 28, level); note(784.0, 28, level); note(1046.5, 40, level); break;
    case UI_CLOSE: note(1046.5, 28, level); note(784.0, 28, level); note(523.3, 40, level); break;
    case UI_TAB: note(659.3, 26, level); note(880.0, 30, level); break;
    case UI_ERROR: note(196.0, 90, level); break;
    }
}

size_t fe_ui_audio(const int16_t **samples) {
    static int16_t out[RATE / 2];
    size_t n = queued;
    memcpy(out, queue, n * sizeof(int16_t));
    queued = 0;
    *samples = out;
    return n;
}
