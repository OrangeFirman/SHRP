/* Frame pacing and audio rate control for the game window (core/native/main.c).
 *
 * The NES draws 60.0988 frames a second; most displays refresh at 60 or
 * 59.94 Hz. Pacing frames by the audio queue alone, as the window first did,
 * hands the display frames at uneven moments: some refreshes show a frame
 * twice and others skip one, so scrolling and walking stutter. The owner
 * asked for smoother motion (December 5, 2026).
 *
 * With VSync on, the window presents once per display refresh and asks
 * fe_pacing_frames() how many emulated frames to run first:
 *
 *   - lockstep, when the display refreshes within 1.5 Hz of a whole multiple
 *     of 60.0988 (60, 59.94, 120, 240 Hz...): exactly one frame every m
 *     refreshes. The game then runs at the display's pace, at most 2.5% off
 *     the console's, and every frame is shown for the same time.
 *   - by time otherwise (75, 144, 165 Hz, variable refresh, a driver that
 *     ignores VSync): frames are owed at the console's rate from the time
 *     that passed, so the game speed stays exact. The window then presents
 *     only when a frame ran, so a variable-refresh display shows each frame
 *     for the same time, and a fixed one shows it at its next refresh.
 *
 * The presents are timed as they happen (fe_pacing_presented). Lockstep
 * lasts only while the median of each 30 agrees with the reported rate
 * within 5%: a display that reports 60 Hz but presents at 144, or a driver
 * that ignores VSync, must not run the game fast. Pacing by time then holds
 * until the host starts over (another display, a restored window, the
 * setting changed); it cannot measure the display itself, because it
 * presents only when a frame ran.
 *
 * Audio keeps up by resampling: fe_pacing_audio_ratio() stretches each
 * frame's samples by the lockstep speed difference, then nudges the ratio by
 * at most 0.5% to hold the queue near its target, so it neither drains nor
 * grows. Game state never depends on any of this: the same frames run with
 * the same input; only when they reach the screen changes. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "fe.h"

#define NES_HZ 60.0988

static int lockstep_every(double refresh) {
    int m = (int)floor(refresh / NES_HZ + 0.5);
    return refresh >= 30 && refresh <= 500 && m >= 1 && fabs(refresh / m - NES_HZ) <= 1.5 ? m : 0;
}

void fe_pacing_init(FePacing *p, double refresh_hz) {
    memset(p, 0, sizeof(*p));
    p->refresh = refresh_hz;
    p->every = lockstep_every(refresh_hz);
    p->mode = p->every ? FE_PACE_LOCKSTEP : FE_PACE_TIMER;
}

static int by_value(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

void fe_pacing_presented(FePacing *p, double interval) {
    if (p->mode != FE_PACE_LOCKSTEP) return;
    if (p->warmup < 10) { p->warmup++; return; }   /* the window's first presents */
    p->window[p->window_n++] = interval;
    if (p->window_n < FE_PACE_WINDOW) return;
    /* The median interval: a stall or a stray early return does not count. */
    qsort(p->window, FE_PACE_WINDOW, sizeof(double), by_value);
    double median = (p->window[FE_PACE_WINDOW / 2 - 1] + p->window[FE_PACE_WINDOW / 2]) / 2;
    p->window_n = 0;
    if (median <= 0 || fabs(1 / median - p->refresh) > 0.05 * p->refresh) { p->mode = FE_PACE_TIMER; p->acc = 0; }
}

int fe_pacing_frames(FePacing *p, double elapsed) {
    int n = 0;
    if (p->mode == FE_PACE_LOCKSTEP) {
        if (++p->count >= p->every) { p->count = 0; n = 1; }
    } else {
        if (elapsed > 0.1) elapsed = 0.1;   /* a stall is not caught up in a burst */
        if (elapsed < 0) elapsed = 0;
        p->acc += elapsed * NES_HZ;
        n = (int)p->acc;
        if (n > 3) n = 3;
        p->acc -= n;
        if (p->acc > 1) p->acc = 1;
    }
    return n;
}

double fe_pacing_speed(const FePacing *p) {
    return p->mode == FE_PACE_LOCKSTEP ? p->refresh / p->every / NES_HZ : 1.0;
}

double fe_pacing_audio_ratio(const FePacing *p, double queued, double target) {
    double error = target > 0 ? (target - queued) / target : 0;
    if (error > 1) error = 1;
    if (error < -1) error = -1;
    return (1.0 / fe_pacing_speed(p)) * (1.0 + 0.005 * error);
}

size_t fe_resample(FeResampler *r, const int16_t *in, size_t n, double ratio, int16_t *out, size_t cap) {
    if (!n || ratio <= 0) return 0;
    double step = 1.0 / ratio;
    size_t produced = 0;
    /* Positions run from -1 (the previous call's last sample) to n - 1. */
    while (produced < cap) {
        double pos = r->pos;
        if (pos > (double)n - 1) break;
        int i = (int)floor(pos);
        double f = pos - i;
        double a = i < 0 ? r->last : in[i], b = in[i + 1 < (int)n ? i + 1 : (int)n - 1];
        double v = a + (b - a) * f;
        out[produced++] = (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
        r->pos += step;
    }
    r->pos -= (double)n;
    r->last = in[n - 1];
    return produced;
}
