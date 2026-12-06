/* Display filter: Settings, Display, CRT (Off by default). Presentation only.
 *
 * The owner tried the first set of filters (Sharp, Crisp, Soft, Smooth, CRT)
 * and found the CRT "barely noticeable" and the others not worth keeping
 * (December 5, 2026), pointing at crt-royale as a starting point. This is
 * our own code, written from the ideas such shaders use (none of crt-royale's
 * code, which is GPL): it works in linear light, draws each NES line as a
 * Gaussian beam that widens on bright pixels, adds halation (a blurred copy
 * of the picture), an aperture-grille mask of red, green and blue stripes, a
 * gentle curvature with rounded corners, and a vignette.
 *
 * The host shows the game picture (fe_wide_picture) as a texture k times the
 * picture in both directions, scaled linearly to the game rectangle; k
 * follows the window (one output pixel per screen pixel where it can), up to
 * about 4.5 million pixels. With the panels on, the source is the whole
 * window with the panels and the battle screen drawn in (fe_crt_source), so
 * the tube covers them too (owner, December 6, 2026); menus are drawn over it
 * unfiltered. Off gives the reference picture unchanged.
 *
 * fe_filter_begin() does the work at the picture's own size and
 * fe_filter_rows() makes rows of the output, so the host can spread them over
 * threads; fe_filter() does both. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fe_internal.h"

static uint32_t *out;
static uint16_t *lin, *glow, *tmp;
static size_t out_len, lin_len;
static uint16_t to_lin[256];
static uint8_t to_srgb[4097];
static uint16_t beam_tab[33][65];
static int ready;
static const uint32_t *f_src;
static int f_w, f_h, f_k;

int fe_filter_mode(void) { return fe.s.crt ? FE_FILTER_CRT : FE_FILTER_SHARP; }

int fe_filter_linear(int mode) { return mode != FE_FILTER_SHARP; }

int fe_filter_scale_size(int mode, int w, int h, int game_h) {
    if (mode != FE_FILTER_CRT) return 1;
    int k = (game_h + 120) / 240;
    if (k < 3) k = 3;
    if (k > 8) k = 8;
    while (k > 3 && (long)w * k * h * k > 4500000L) k--;
    return k;
}
int fe_filter_scale(int mode, int w, int game_h) { return fe_filter_scale_size(mode, w, 240, game_h); }

static int grow32(uint32_t **buf, size_t *len, size_t need) {
    if (*len >= need) return 1;
    uint32_t *b = realloc(*buf, need * sizeof(uint32_t));
    if (!b) return 0;
    *buf = b; *len = need;
    return 1;
}

static void tables(void) {
    if (ready) return;
    for (int i = 0; i < 256; i++) to_lin[i] = (uint16_t)(pow(i / 255.0, 2.2) * 4096 + 0.5);
    for (int i = 0; i <= 4096; i++) to_srgb[i] = (uint8_t)(pow(i / 4096.0, 1 / 2.2) * 255 + 0.5);
    /* The beam of a line at distance d/32 lines from its centre, for a pixel
     * of brightness l/64: about 0.27 lines wide when dark, 0.42 when bright. */
    for (int d = 0; d <= 32; d++)
        for (int l = 0; l <= 64; l++) {
            float sigma = 0.27f + 0.15f * l / 64.0f, x = (d / 32.0f) * (d / 32.0f) / (2 * sigma * sigma);
            beam_tab[d][l] = (uint16_t)(expf(-x) * 1024 + 0.5f);
        }
    ready = 1;
}

/* A box blur of radius 2 along rows or columns, on three channels. */
static void blur(const uint16_t *s, uint16_t *d, int w, int h, int horizontal) {
    int n = horizontal ? w : h, lines = horizontal ? h : w;
    for (int l = 0; l < lines; l++)
        for (int c = 0; c < 3; c++) {
            int sum = 0;
            for (int i = -2; i <= 2; i++) {
                int j = i < 0 ? 0 : i >= n ? n - 1 : i;
                sum += s[((horizontal ? l * w + j : j * w + l) * 3) + c];
            }
            for (int i = 0; i < n; i++) {
                d[((horizontal ? l * w + i : i * w + l) * 3) + c] = (uint16_t)(sum / 5);
                int add = i + 3 < n ? i + 3 : n - 1, sub = i - 2 > 0 ? i - 2 : 0;
                sum += s[((horizontal ? l * w + add : add * w + l) * 3) + c] - s[((horizontal ? l * w + sub : sub * w + l) * 3) + c];
            }
        }
}

static int make_taps(int w, int h, int k);
const uint32_t *fe_filter_begin(int mode, const uint32_t *src, int w, int h, int k) {
    if (mode != FE_FILTER_CRT || k <= 1) return NULL;
    tables();
    size_t n = (size_t)w * k * h * k, m = (size_t)w * h * 3;
    if (!grow32(&out, &out_len, n)) return NULL;
    if (lin_len < m) {
        uint16_t *a = realloc(lin, m * 2), *b = realloc(glow, m * 2), *c = realloc(tmp, m * 2);
        if (a) lin = a;
        if (b) glow = b;
        if (c) tmp = c;
        if (!a || !b || !c) return NULL;
        lin_len = m;
    }
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint32_t p = src[i];
        lin[i * 3] = to_lin[p >> 16 & 255];
        lin[i * 3 + 1] = to_lin[p >> 8 & 255];
        lin[i * 3 + 2] = to_lin[p & 255];
    }
    /* Halation: two passes of a 5-pixel box each way, close to a Gaussian. */
    blur(lin, tmp, w, h, 1);
    blur(tmp, glow, w, h, 0);
    blur(glow, tmp, w, h, 1);
    blur(tmp, glow, w, h, 0);
    if (!make_taps(w, h, k)) return NULL;
    f_src = src; f_w = w; f_h = h; f_k = k;
    return out;
}

/* Where each output pixel reads from: the curvature, the rounded corners,
 * the beam's place between two lines and the vignette depend only on the
 * output size, so they are worked out once per size (the owner found the game
 * slower with CRT on, December 6, 2026: the per-pixel arithmetic was most of
 * the 70 ms a 2560-pixel frame took on one thread). */
typedef struct {
    int32_t ia;        /* lin index of (first line, left column) */
    int32_t gi;        /* glow index */
    uint16_t fx;       /* horizontal blend, 0-256 */
    uint16_t vig;      /* vignette, 0-256 */
    uint8_t di;        /* place between the two lines, 0-32 */
    uint8_t dx;        /* 1 when the right column is the next one */
    uint8_t rows;      /* bit 0: the first line exists; bit 1: the second; 0: outside the tube */
    uint8_t stripe;    /* aperture grille stripe, 0-2 */
} Tap;
static Tap *taps;
static size_t taps_len;
static int tap_w, tap_h, tap_k;

static int make_taps(int w, int h, int k) {
    if (taps && tap_w == w && tap_h == h && tap_k == k) return 1;
    int dw = w * k, dh = h * k;
    size_t n = (size_t)dw * dh;
    if (taps_len < n) {
        Tap *t = realloc(taps, n * sizeof(Tap));
        if (!t) return 0;
        taps = t;
        taps_len = n;
    }
    /* Curvature: a little more vertically, as on a 4:3 tube, scaled for wide
     * frames so the bend stays gentle. */
    float aspect = (float)w / h, cx = 0.022f / (aspect > 1.33f ? aspect / 1.33f : 1), cy = 0.032f;
    for (int Y = 0; Y < dh; Y++) {
        float v = (Y + 0.5f) / dh * 2 - 1;
        float vig_y = 1 - 0.30f * v * v;
        for (int X = 0; X < dw; X++) {
            Tap *t = &taps[(size_t)Y * dw + X];
            float u = (X + 0.5f) / dw * 2 - 1;
            float cu = u * (1 + cx * v * v), cv = v * (1 + cy * u * u);
            float au = cu < 0 ? -cu : cu, av = cv < 0 ? -cv : cv;
            /* Rounded corners. */
            float ex = au > 0.97f ? (au - 0.97f) / 0.03f : 0, ey = av > 0.96f ? (av - 0.96f) / 0.04f : 0;
            t->stripe = (uint8_t)(X % 3);
            if (au >= 1 || av >= 1 || ex * ex + ey * ey >= 1) { t->rows = 0; continue; }
            float sx = (cu + 1) * 0.5f * w - 0.5f + 1, sy = (cv + 1) * 0.5f * h - 0.5f + 1;   /* +1: never negative */
            int x0 = (int)sx - 1, r0 = (int)sy - 1;
            int fx = (int)((sx - (int)sx) * 256), di = (int)((sy - (int)sy) * 32 + 0.5f);
            /* A firmer horizontal blend: a soft beam, not a blur. */
            fx = ((fx - 128) * 3 >> 1) + 128;
            if (fx < 0) fx = 0;
            if (fx > 256) fx = 256;
            int xa = x0 < 0 ? 0 : x0 >= w ? w - 1 : x0, xb = x0 + 1 >= w ? w - 1 : x0 + 1 < 0 ? 0 : x0 + 1;
            int gx = (int)(sx - 0.5f), gy = (int)(sy - 0.5f);
            if (gx >= w) gx = w - 1;
            if (gy >= h) gy = h - 1;
            t->ia = (r0 * w + xa) * 3;   /* may point one line above; rows says which lines exist */
            t->gi = (gy * w + gx) * 3;
            t->fx = (uint16_t)fx;
            t->di = (uint8_t)di;
            t->dx = (uint8_t)(xb - xa);
            t->rows = (uint8_t)((r0 >= 0 && r0 < h ? 1 : 0) | (r0 + 1 >= 0 && r0 + 1 < h ? 2 : 0));
            t->vig = (uint16_t)((1 - 0.22f * u * u) * vig_y * 256);
        }
    }
    tap_w = w; tap_h = h; tap_k = k;
    return 1;
}

void fe_filter_rows(int y0, int y1) {
    int w = f_w, k = f_k, dw = w * k, dh = f_h * k;
    if (!taps) return;
    for (int Y = y0; Y < y1 && Y < dh; Y++) {
        uint32_t *d = out + (size_t)Y * dw;
        const Tap *t = taps + (size_t)Y * dw;
        for (int X = 0; X < dw; X++, t++) {
            if (!t->rows) { d[X] = 0xff000000u; continue; }
            int fx = t->fx, di = t->di, acc0 = 0, acc1 = 0, acc2 = 0;
            for (int r = 0; r < 2; r++) {
                if (!(t->rows >> r & 1)) continue;
                const uint16_t *pa = lin + t->ia + r * w * 3, *pb = pa + t->dx * 3;
                int c0 = pa[0] + ((pb[0] - pa[0]) * fx >> 8), c1 = pa[1] + ((pb[1] - pa[1]) * fx >> 8), c2 = pa[2] + ((pb[2] - pa[2]) * fx >> 8);
                const uint16_t *bt = beam_tab[r ? 32 - di : di];
                acc0 += c0 * bt[c0 >> 6];
                acc1 += c1 * bt[c1 >> 6];
                acc2 += c2 * bt[c2 >> 6];
            }
            /* Halation, the aperture grille and the vignette. */
            const uint16_t *g = glow + t->gi;
            int vig = t->vig, stripe = t->stripe;
            int m0 = stripe == 0 ? 524 : 325, m1 = stripe == 1 ? 524 : 325, m2 = stripe == 2 ? 524 : 325;
            int o0 = ((((acc0 >> 10) * m0) >> 8) + (g[0] * 41 >> 8)) * vig >> 8;
            int o1 = ((((acc1 >> 10) * m1) >> 8) + (g[1] * 41 >> 8)) * vig >> 8;
            int o2 = ((((acc2 >> 10) * m2) >> 8) + (g[2] * 41 >> 8)) * vig >> 8;
            if (o0 > 4096) o0 = 4096;
            if (o1 > 4096) o1 = 4096;
            if (o2 > 4096) o2 = 4096;
            d[X] = 0xff000000u | (uint32_t)to_srgb[o0] << 16 | (uint32_t)to_srgb[o1] << 8 | to_srgb[o2];
        }
    }
}

const uint32_t *fe_filter(int mode, const uint32_t *src, int w, int h, int k) {
    if (mode != FE_FILTER_CRT || k <= 1) return src;
    const uint32_t *o = fe_filter_begin(mode, src, w, h, k);
    if (!o) return NULL;
    fe_filter_rows(0, h * k);
    return o;
}
