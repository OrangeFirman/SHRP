/* Lighting: Settings, Display, Lighting (owner request, December 5, 2026:
 * "light sources, smooth falloffs and shadows, holding a candle emits a soft
 * light around the party instead of just flat squares"; after trying it,
 * "just some LUT for atmosphere, a dimmer room and a subtle glow around the
 * characters", with a mockup; then "per-room LUT ... The lighting should fit
 * the room's atmosphere", the fresco rooms cozy and brighter, and the whole
 * about 30% gentler than the mockup). Presentation only.
 *
 * It needs the room drawn on its own (room.c), at the camera of the game's
 * picture. Where the game's picture differs from that drawing, the game drew
 * something over the room: an actor, a window or text. Sprites are told apart
 * by the PPU's own sprite pixels (sh_machine_sprite_cover), windows by
 * fe_find_windows().
 *
 *   Other rooms. One cold grade for the whole house (owner, December 6,
 *   2026: "colder and spookier ... a cold palette LUT throughout the whole
 *   game with the exceptions of save rooms", after a reference picture),
 *   and a warm, brighter one for the fresco rooms: a per-channel tone curve
 *   (the LUT: brightness, gamma per channel and tint), a saturation, and a
 *   glow around each character in the room (strongest around the active
 *   one) that fades smoothly into it: cool, like a flashlight, in the house
 *   (warm light is the candle's), warm in the fresco rooms. Actors and
 *   windows cast a soft shadow down and to the right. The game's windows
 *   keep their colours.
 *
 *   Dark rooms. The game draws a dark room black and, while the active
 *   character holds the lit Wax Candle ($627D = $26), redraws it in 32-pixel
 *   blocks around them (0B:AA07): square patches. A room counts as dark when
 *   most of what the drawing shows inside the game's view is black in the
 *   game's picture. With the candle, the drawing is shown lit by a warm
 *   circle around the holder that fades smoothly to black, with a slow,
 *   slight flicker; sprites keep their own pixels. Without it, and while a
 *   window is open in place, the game's picture stays as it is.
 *
 * Only the field (game modes 2 and 4) is lit. Nothing here writes to the
 * machine. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "fe_internal.h"
#include "machine.h"

static uint32_t *room, *keep;
static uint8_t *mask;
static size_t cap;
static unsigned ticks;
static uint8_t sprites[256 * 240];

/* Ambient occlusion (owner request, December 6, 2026: "occlusion shadows to
 * the environment"): the floor darkens toward whatever bounds it, most under
 * a wall to the north (the light falls from above, as the characters'
 * shadows do) and in corners. The floor is the walkable area around the
 * party: tiles that are not walls or doors (the room's metatile types in
 * the player's ROM, room.c), 4-connected to a character's tile. Everything
 * else in view occludes. One grid per frame, for the tiles in view and a
 * margin, so the floor stays connected past the frame's edges. */
#define AO_REACH 16.0f
#define AO_GRADE 0.6f    /* the darkest the floor gets against a wall */
#define AO_CANDLE 0.6f
#define AO_MARGIN 6
static uint8_t *walls;   /* 1 where it occludes */
static int walls_cap, walls_w, walls_h, walls_tx, walls_ty;

static void build_walls(int vx, int vy, int pw, const uint8_t *cart, const float *px, const float *py, int people) {
    walls_tx = (vx >> 4) - AO_MARGIN;
    walls_ty = (vy >> 4) - AO_MARGIN;
    walls_w = pw / 16 + 2 + 2 * AO_MARGIN;
    walls_h = 240 / 16 + 2 + 2 * AO_MARGIN;
    int need = walls_w * walls_h;
    if (walls_cap < need) {
        uint8_t *w = realloc(walls, (size_t)need * 3);
        if (!w) { walls_w = 0; return; }
        walls = w;
        walls_cap = need;
    }
    uint8_t *open = walls + need;              /* 1 floor */
    int *queue = NULL;
    static int *q;
    static int q_cap;
    if (q_cap < need) {
        int *nq = realloc(q, (size_t)need * sizeof(int));
        if (!nq) { walls_w = 0; return; }
        q = nq;
        q_cap = need;
    }
    queue = q;
    /* Floor is type 0, and the types the party stands on: some rooms' floors
     * have their own (room $20's orange floor is 2, its bridges 10). Walls (1)
     * and doors (12, 16, 17-23) never are. */
    uint64_t floor_types = 1;
    for (int p = 0; p < people; p++) {
        int t = fe_room_type(((int)px[p] + vx) >> 4, ((int)py[p] + 4 + vy) >> 4, cart);
        if (t > 1 && t < 64 && t != 12 && !(t >= 16 && t <= 23)) floor_types |= 1ull << t;
    }
    for (int j = 0; j < walls_h; j++)
        for (int i = 0; i < walls_w; i++) {
            int t = fe_room_type(walls_tx + i, walls_ty + j, cart);
            open[j * walls_w + i] = t >= 0 && (floor_types >> t & 1);
            walls[j * walls_w + i] = 1;
        }
    int head = 0, tail = 0;
    for (int p = 0; p < people; p++) {
        int i = (((int)px[p] + vx) >> 4) - walls_tx, j = (((int)py[p] + 4 + vy) >> 4) - walls_ty;
        if (i < 0 || j < 0 || i >= walls_w || j >= walls_h) continue;
        int k = j * walls_w + i;
        if (walls[k]) { walls[k] = 0; queue[tail++] = k; }   /* a character stands on floor, whatever its type */
    }
    while (head < tail) {
        int k = queue[head++], i = k % walls_w, j = k / walls_w;
        int next[4] = {i > 0 ? k - 1 : -1, i < walls_w - 1 ? k + 1 : -1, j > 0 ? k - walls_w : -1, j < walls_h - 1 ? k + walls_w : -1};
        for (int d = 0; d < 4; d++)
            if (next[d] >= 0 && open[next[d]] && walls[next[d]]) { walls[next[d]] = 0; queue[tail++] = next[d]; }
    }
}

static int wall_at(int tx, int ty) {
    int i = tx - walls_tx, j = ty - walls_ty;
    return !walls_w || i < 0 || j < 0 || i >= walls_w || j >= walls_h || walls[j * walls_w + i];
}

/* The walls as a soft field: each pixel's wall coverage, blurred twice
 * with a box of radius AO_REACH, so staggered walls give smooth shade. */
static float *ao_field, *ao_tmp;
static size_t ao_cap;
static int ao_w;

static void blur_line(float *dst, const float *src, int len, int stride, int r) {
    float sum = 0;
    for (int i = -r; i <= r; i++) sum += src[(size_t)(i < 0 ? 0 : i >= len ? len - 1 : i) * stride];
    for (int i = 0; i < len; i++) {
        dst[(size_t)i * stride] = sum / (2 * r + 1);
        int add = i + r + 1, sub = i - r;
        sum += src[(size_t)(add >= len ? len - 1 : add) * stride] - src[(size_t)(sub < 0 ? 0 : sub) * stride];
    }
}

static void build_ao(int vx, int vy, int pw) {
    size_t n = (size_t)pw * 240;
    ao_w = 0;
    if (ao_cap < n) {
        float *f = realloc(ao_field, n * sizeof(float)), *t = realloc(ao_tmp, n * sizeof(float));
        if (f) ao_field = f;
        if (t) ao_tmp = t;
        if (!f || !t) return;
        ao_cap = n;
    }
    for (int y = 0; y < 240; y++)
        for (int c = 0; c < pw; c++) ao_field[(size_t)y * pw + c] = (float)wall_at((vx + c) >> 4, (vy + y) >> 4);
    int r = (int)AO_REACH / 2;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < 240; y++) blur_line(ao_tmp + (size_t)y * pw, ao_field + (size_t)y * pw, pw, 1, r);
        for (int c = 0; c < pw; c++) blur_line(ao_field + c, ao_tmp + c, 240, pw, r);
    }
    ao_w = pw;
}

/* How occluded the floor at output pixel (c, y) is, 0 to 1: the field a few
 * pixels up and to the left, so the shade falls below and right of walls. */
static float occlusion(int c, int y, int vx, int vy) {
    if (!ao_w || wall_at((vx + c) >> 4, (vy + y) >> 4)) return 0;
    int sc = c - 1, sy = y - 3;
    if (sc < 0) sc = 0;
    if (sy < 0) sy = 0;
    float o = ao_field[(size_t)sy * ao_w + sc] * 2.2f;
    return o > 1 ? 1 : o;
}

static uint32_t scale_rgb(uint32_t c, float r, float g, float b) {
    int cr = (int)((c >> 16 & 255) * r), cg = (int)((c >> 8 & 255) * g), cb = (int)((c & 255) * b);
    if (cr > 255) cr = 255;
    if (cg > 255) cg = 255;
    if (cb > 255) cb = 255;
    return 0xff000000u | (uint32_t)cr << 16 | (uint32_t)cg << 8 | (uint32_t)cb;
}

static float smooth(float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return t * t * (3 - 2 * t);
}

int fe_light_dark_room;   /* the last lit frame was a dark room (tests) */
int fe_light_occluded;    /* floor pixels the occlusion shaded by a third or more, last frame (tests) */
static int field_dark;    /* the last field frame was a dark room */

/* The looks. amb: brightness away from the glow; gamma: the curve (above 1
 * deepens the shadows), times a per-channel factor (gr_, gg_, gb_: the
 * split between cold shadows and lighter highlights); tint: per channel;
 * sat: saturation kept away from the glow (and half of the rest inside it);
 * glow: its colour, strength and radius in pixels; shadow: how dark the
 * shadows are; bloom: its colour; vig: the vignette. */
typedef struct {
    float amb, gamma, cr, cg, cb, tr, tg, tb, sat, gr, gg, gb, gk, radius, shadow, br, bg, bb, vig;
} Grade;
enum { COLD, COZY, LOOKS };
static const Grade looks[LOOKS] = {
    /* The house: dim, desaturated and blue-green, deep shadows; the party
     * carries a cool white light. Chosen against the owner's reference. */
    [COLD] = {0.76f, 1.24f, 1.10f, 1.00f, 0.92f, 0.78f, 0.94f, 0.98f, 0.50f,
              0.84f, 0.93f, 1.02f, 0.62f, 84, 0.42f, 0.90f, 1.00f, 1.10f, 0.45f},
    /* The fresco rooms: warm and bright, as before. */
    [COZY] = {0.90f, 1.00f, 1.00f, 1.00f, 1.00f, 1.10f, 0.98f, 0.81f, 0.95f,
              1.19f, 1.03f, 0.78f, 0.66f, 198, 0.31f, 1.10f, 0.98f, 0.80f, 0.25f},
};
/* The fresco rooms keep COZY; every other room is COLD. */
static const uint8_t cozy_room[0x60] = {
    [0x1A] = 1, [0x1E] = 1, [0x1F] = 1, [0x25] = 1, [0x2F] = 1,
    [0x3A] = 1, [0x41] = 1, [0x42] = 1, [0x46] = 1, [0x47] = 1,
};
int fe_light_look(int room) { return room >= 0 && room < 0x60 && cozy_room[room] ? COZY : COLD; }   /* tests */
int fe_light_look_cozy(void) { return COZY; }

/* The tone curve of a look, per channel, for 8-bit input. */
static uint8_t curve[3][256];
static int curve_look = -1;
static Grade grade;   /* the look the curve was made from */
static void make_curve(int look) {
    if (look == curve_look) return;
    grade = looks[look];
    const Grade *gd = &grade;
    float tint[3] = {gd->tr, gd->tg, gd->tb}, gch[3] = {gd->cr, gd->cg, gd->cb};
    for (int c = 0; c < 3; c++)
        for (int v = 0; v < 256; v++) {
            float o = powf(v / 255.0f, gd->gamma * gch[c]) * 255 * gd->amb * tint[c];
            curve[c][v] = (uint8_t)(o > 255 ? 255 : o + 0.5f);
        }
    curve_look = look;
}

/* Bloom and the vignette, over the lit picture but not the game's windows.
 * Bloom: what is brighter than a knee, at half size, blurred (three box
 * passes each way, close to a Gaussian of about 10 pixels) and added back in
 * the look's colour, so the glow around the party and bright things in it spill
 * light. Vignette: the frame darkened smoothly towards its corners. */
static float *bright, *spare;
static size_t bright_cap;
/* A box blur of radius r over `lines` runs of `len` RGB samples; `step` is
 * the distance between samples of a run and `next` between runs (pixels). */
static void box(float *dst, const float *src, int len, int lines, int step, int next, int r) {
    for (int ln = 0; ln < lines; ln++)
        for (int ch = 0; ch < 3; ch++) {
            const float *s = src + (size_t)ln * next * 3 + ch;
            float *d = dst + (size_t)ln * next * 3 + ch;
            float sum = 0;
            for (int i = -r; i <= r; i++) sum += s[(size_t)(i < 0 ? 0 : i >= len ? len - 1 : i) * step * 3];
            for (int i = 0; i < len; i++) {
                d[(size_t)i * step * 3] = sum / (2 * r + 1);
                int add = i + r + 1, sub = i - r;
                sum += s[(size_t)(add >= len ? len - 1 : add) * step * 3] - s[(size_t)(sub < 0 ? 0 : sub) * step * 3];
            }
        }
}
static int in_boxes(const FeBox *wb, int wn, int x, int y) {
    for (int w = 0; w < wn; w++)
        if (x >= wb[w].x && x < wb[w].x + wb[w].w && y >= wb[w].y && y < wb[w].y + wb[w].h) return 1;
    return 0;
}
static void post(uint32_t *out, int pw, int at, const FeBox *wb, int wn, float bloom, float vig, const float *tone, float knee, float vig_in) {
    int bw = (pw + 1) / 2, bh = 120;
    size_t bn = (size_t)bw * bh * 3;
    if (bright_cap < bn) {
        float *a = realloc(bright, bn * sizeof(float));
        if (a) bright = a;
        float *b = realloc(spare, bn * sizeof(float));
        if (b) spare = b;
        if (!a || !b) return;
        bright_cap = bn;
    }
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            float acc[3] = {0, 0, 0};
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    int c = 2 * x + i, r = 2 * y + j;
                    if (c >= pw || in_boxes(wb, wn, c - at, r)) continue;
                    uint32_t v = out[(size_t)r * pw + c];
                    float cr = (float)(v >> 16 & 255), cg = (float)(v >> 8 & 255), cb = (float)(v & 255);
                    float l = 0.299f * cr + 0.587f * cg + 0.114f * cb;
                    float k = l > knee ? (l - knee) / (knee >= 100 ? 255 - knee : 100) : 0;
                    if (k > 1) k = 1;
                    acc[0] += cr * k;
                    acc[1] += cg * k;
                    acc[2] += cb * k;
                }
            float *d = bright + ((size_t)y * bw + x) * 3;
            d[0] = acc[0] / 4;
            d[1] = acc[1] / 4;
            d[2] = acc[2] / 4;
        }
    for (int pass = 0; pass < 3; pass++) {
        box(spare, bright, bw, bh, 1, bw, 3);    /* along each line */
        box(bright, spare, bh, bw, bw, 1, 3);    /* down each column */
    }
    float hx = pw / 2.0f, hy = 120.0f;
    for (int y = 0; y < 240; y++) {
        float fy = (y + 0.5f) / 2 - 0.5f;
        int y0 = fy < 0 ? 0 : (int)fy, y1 = y0 + 1 < bh ? y0 + 1 : bh - 1;
        float ty = fy - (float)y0 < 0 ? 0 : fy - (float)y0;
        float ny = (y - hy) / hy;
        for (int c = 0; c < pw; c++) {
            if (wn && in_boxes(wb, wn, c - at, y)) continue;
            float fx = (c + 0.5f) / 2 - 0.5f;
            int x0 = fx < 0 ? 0 : (int)fx, x1 = x0 + 1 < bw ? x0 + 1 : bw - 1;
            float tx = fx - (float)x0 < 0 ? 0 : fx - (float)x0;
            const float *p00 = bright + ((size_t)y0 * bw + x0) * 3, *p01 = bright + ((size_t)y0 * bw + x1) * 3;
            const float *p10 = bright + ((size_t)y1 * bw + x0) * 3, *p11 = bright + ((size_t)y1 * bw + x1) * 3;
            float nx = (c - hx) / hx, rr = sqrtf((nx * nx + ny * ny) * 0.75f);
            float v = 1 - vig * smooth(vig_in, 1.15f, rr);
            uint32_t px = out[(size_t)y * pw + c];
            int o[3];
            for (int ch = 0; ch < 3; ch++) {
                float b = (p00[ch] * (1 - tx) + p01[ch] * tx) * (1 - ty) + (p10[ch] * (1 - tx) + p11[ch] * tx) * ty;
                float base = (float)(px >> (16 - 8 * ch) & 255);
                float val = (base + bloom * tone[ch] * b) * v;
                o[ch] = val > 255 ? 255 : (int)val;
            }
            out[(size_t)y * pw + c] = 0xff000000u | (uint32_t)o[0] << 16 | (uint32_t)o[1] << 8 | (uint32_t)o[2];
        }
    }
}

/* The house (COLD), after the owner's reference (December 6, 2026: "It just
 * has blue filter on it. Make it closer to the reference"). Measured against
 * the game's picture in that reference, the room away from the party is at
 * 5 to 10% of the game's brightness and the floor beside it at about half,
 * colours keep about half their saturation, and only neutral colours (the
 * stone) and the shadows turn teal: the wood and the carpets stay brown. So
 * the party carries one pool of light: each character's light falls off as
 * a Gaussian (the leader's full, the others' 80%), combined as 1 - prod(1 - f);
 * the light is a cool white with a little haze in it, and the dark beyond is
 * lifted a touch towards teal. Characters keep most of their light and
 * colour, so they read in the dark. Then a cool bloom from a low knee and a
 * deep vignette. */
#define POOL_AMB 0.08f      /* brightness far from the party */
#define POOL_LIT 0.68f      /* at the heart of the pool */
#define POOL_R 60.0f        /* Gaussian radius, game pixels */
#define POOL_SAT_FAR 0.60f
#define POOL_SAT_NEAR 0.55f
#define POOL_SPRITE 0.85f   /* the least light a character gets */
static const float pool_tint[3] = {0.80f, 0.97f, 1.00f};   /* for neutral colours */
static const float pool_lift[3] = {1.5f, 4.0f, 4.5f};      /* the dark, teal */
static const float pool_haze[3] = {9.0f, 12.0f, 13.0f};    /* in the light */
static float pool_gamma[256];
static float pool_exp[1024];   /* exp(-x) for x = i / 113.7, up to 9 */
static void pool_tables(void) {
    static int made;
    if (made) return;
    for (int v = 0; v < 256; v++) pool_gamma[v] = 255.0f * powf(v / 255.0f, 1.15f);
    for (int i = 0; i < 1024; i++) pool_exp[i] = expf(-(float)i * 9.0f / 1023.0f);
    made = 1;
}
static void pool_grade(uint32_t *out, int pw, int at, const FeBox *wb, int wn, int vx, int vy,
                       const float *px, const float *py, const float *weight, int people) {
    pool_tables();
    const float inv = 1023.0f / (9.0f * POOL_R * POOL_R);
    for (int y = 0; y < 240; y++)
        for (int c = 0; c < pw; c++) {
            size_t i = (size_t)y * pw + c;
            int gc = c - at;
            if (wn && in_boxes(wb, wn, gc, y)) continue;
            float keep_dark = 1;
            for (int p = 0; p < people; p++) {
                float dx = c - px[p], dy = y - py[p];
                int k = (int)((dx * dx + dy * dy) * inv);
                if (k < 1024) keep_dark *= 1 - weight[p] * pool_exp[k];
            }
            float f = 1 - keep_dark;
            int sprite = gc >= 0 && gc < 256 && sprites[y * 256 + gc];
            float shade = 1;
            if (!mask[i]) {
                int hits = 0;
                for (int j = -1; j <= 1; j++)
                    for (int k = -1; k <= 1; k++) {
                        int sy = y - 3 + j, sc = c - 2 + k;
                        if (sy >= 0 && sy < 240 && sc >= 0 && sc < pw && mask[(size_t)sy * pw + sc]) hits++;
                    }
                shade = 1 - grade.shadow * hits / 9.0f;
                float o = occlusion(c, y, vx, vy);
                shade *= 1 - AO_GRADE * o;
                fe_light_occluded += o * AO_GRADE >= 0.33f;
            }
            uint32_t v = keep[i];
            float s[3] = {(float)(v >> 16 & 255), (float)(v >> 8 & 255), (float)(v & 255)};
            float mx = s[0] > s[1] ? (s[0] > s[2] ? s[0] : s[2]) : (s[1] > s[2] ? s[1] : s[2]);
            float mn = s[0] < s[1] ? (s[0] < s[2] ? s[0] : s[2]) : (s[1] < s[2] ? s[1] : s[2]);
            float chroma = mx > 0 ? (mx - mn) / mx : 0;
            float l = 0.299f * s[0] + 0.587f * s[1] + 0.114f * s[2];
            float sat = sprite ? 0.85f : POOL_SAT_FAR + (POOL_SAT_NEAR - POOL_SAT_FAR) * f;
            float k = (POOL_AMB + (POOL_LIT - POOL_AMB) * f) * shade;
            if (sprite && k < POOL_SPRITE) k = POOL_SPRITE;
            int o[3];
            for (int ch = 0; ch < 3; ch++) {
                float x = l + (s[ch] - l) * sat;
                x = pool_gamma[x < 0 ? 0 : x > 255 ? 255 : (int)x];
                float tint = 1 - (1 - pool_tint[ch]) * (1 - chroma);   /* close to tint^(1-chroma) */
                float val = x * k * tint + pool_lift[ch] * (1 - f) + pool_haze[ch] * f * f;
                o[ch] = val > 255 ? 255 : val < 0 ? 0 : (int)val;
            }
            out[i] = 0xff000000u | (uint32_t)o[0] << 16 | (uint32_t)o[1] << 8 | (uint32_t)o[2];
        }
    static const float cool[3] = {0.85f, 1.00f, 1.05f};
    post(out, pw, at, wb, wn, 0.35f, 0.70f, cool, 50, 0.25f);
}

void fe_light(uint32_t *out, int pw, int at) {
    fe_light_dark_room = 0;
    fe_light_occluded = 0;
    const uint8_t *ram = sh_machine_ram();
    int opening = ram[0x51] == 10 && fe_battle_intro_field();   /* a battle's opening still shows the field */
    /* Windows over the field: the game's commands (mode 4), and its scripted
     * messages (mode 9, such as "A chasm... If only we had a bridge."; owner
     * report, December 6, 2026). */
    int windows = ram[0x51] == 4 || ram[0x51] == 9;
    if (ram[0x51] != 2 && !windows && !opening) return;
    size_t n = (size_t)pw * 240;
    if (cap < n) {
        uint32_t *r = realloc(room, n * 4), *k = realloc(keep, n * 4);
        uint8_t *m = realloc(mask, n);
        if (r) room = r;
        if (k) keep = k;
        if (m) mask = m;
        if (!r || !k || !m) return;
        cap = n;
    }
    int vx, vy;
    if (!fe_room_view_draw(room, pw, at, &vx, &vy)) return;
    uint8_t cart[8192];
    if (!sh_machine_battery(cart)) return;
    sh_machine_sprite_cover(sprites);
    ticks++;

    /* Windows the game drew in place (Original 4:3, or black sides). */
    FeBox wb[8];
    int wn = 0, moved_dx;
    if (windows && !fe_room_windows(wb, &moved_dx)) {
        wn = fe_find_windows(vx + at, vy, wb, 7);
        int x, y, w, h;
        if (fe_prompt_rect(&x, &y, &w, &h)) wb[wn++] = (FeBox){x, y, w, h};
    }

    /* What the game drew over the room, and whether the room is dark. */
    long dark = 0, lit = 0;
    for (int y = 0; y < 240; y++)
        for (int c = 0; c < pw; c++) {
            size_t i = (size_t)y * pw + c;
            uint32_t o = out[i] | 0xff000000u, r = room[i];
            int inside = c >= at + 8 && c < at + 256;
            mask[i] = inside && o != r;
            if (inside && (r & 0xffffff) && !(wn && in_boxes(wb, wn, c - at, y))) {
                if (!(o & 0xffffff)) dark++;
                else if (o == r) lit++;
            }
        }
    /* A scripted scene can show something other than the room: then only
     * where most of the picture outside the windows is the room. */
    if (ram[0x51] == 9) {
        long inside = 0, same = 0;
        for (int y = 8; y < 232; y++)
            for (int x = 8; x < 256; x++) {
                if (wn && in_boxes(wb, wn, x, y)) continue;
                size_t i = (size_t)y * pw + at + x;
                inside++;
                same += (out[i] | 0xff000000u) == room[i] || sprites[y * 256 + x];
            }
        if (!inside || same * 10 < inside * 8) return;
    }
    int leader = cart[0x179] < 5 ? cart[0x179] : 0;
    float px[5], py[5], weight[5];
    int people = 0;
    for (int id = 0; id < 5; id++) {
        if (!ram[0x400 + id] || cart[0x1fd + id] != ram[0x4b]) continue;
        px[people] = (float)((ram[0x451 + id] << 8 | ram[0x46c + id]) - vx);
        py[people] = (float)((ram[0x4a2 + id] << 8 | ram[0x4bd + id]) - vy) - 4;
        weight[people++] = id == leader ? 1.0f : 0.7f;
    }
    build_walls(vx, vy, pw, cart, px, py, people);
    build_ao(vx, vy, pw);
    int look = fe_light_look(ram[0x4b]);
    make_curve(look);
    const Grade *gd = &grade;
    float radius_in = gd->radius * 0.1f;
    float cx = (float)((ram[0x451 + leader] << 8 | ram[0x46c + leader]) - vx);
    float cy = (float)((ram[0x4a2 + leader] << 8 | ram[0x4bd + leader]) - vy) - 4;

    /* The candle's patch can be large (160 pixels in the East Wing's $45), so
     * a third dark is enough; windows are left out of the count. */
    /* With the game's windows open (mode 4) the picture between and around
     * them is black, so the room keeps the last field frame's verdict. */
    int is_dark = windows ? field_dark : dark * 3 > lit && dark > 4000;
    if (!opening && !windows) field_dark = is_dark;
    if (is_dark) {
        if (opening && !field_dark) return;   /* a lit room fading to black, not a dark room */
        fe_light_dark_room = 1;
        if (cart[0x27d + leader] != 0x26) return;   /* no candle: the game's darkness */
        if (windows && !fe_room_windows(wb, &moved_dx)) return;   /* a window in place */
        float flicker = 1.0f + 0.035f * sinf((float)ticks * 0.21f) + 0.02f * sinf((float)ticks * 0.53f + 1.3f);
        float radius = 96 * flicker;
        for (int y = 0; y < 240; y++)
            for (int c = 0; c < pw; c++) {
                size_t i = (size_t)y * pw + c;
                float dx = c - cx, dy = y - cy, d = sqrtf(dx * dx + dy * dy);
                float f = smooth(radius, radius * 0.2f, d), core = 1 + 0.14f * smooth(radius * 0.55f, 0, d);
                int gc = c - at, sprite = gc >= 0 && gc < 256 && sprites[y * 256 + gc];
                uint32_t src = sprite ? out[i] : room[i];
                if (!sprite && f > 0) f *= 1 - AO_CANDLE * occlusion(c, y, vx, vy);
                out[i] = f <= 0 ? 0xff000000u : scale_rgb(src, f * core * 1.2f, f * core * 0.95f, f * core * 0.64f);
            }
        static const float warm[3] = {1.10f, 0.98f, 0.80f};   /* the candle */
        post(out, pw, at, wb, 0, 0.45f, 0.30f, warm, 120, 0.35f);
        return;
    }

    /* The grade, the glow and the shadows (the mask, blurred, moved 2 right
     * and 3 down). */
    memcpy(keep, out, n * 4);
    if (look == COLD) {
        float w2[5];
        for (int p = 0; p < people; p++) w2[p] = weight[p] >= 1 ? 1.0f : 0.8f;
        pool_grade(out, pw, at, wb, wn, vx, vy, px, py, w2, people);
        return;
    }
    for (int y = 0; y < 240; y++)
        for (int c = 0; c < pw; c++) {
            size_t i = (size_t)y * pw + c;
            int gc = c - at, in_win = 0;
            for (int w = 0; w < wn && !in_win; w++)
                in_win = gc >= wb[w].x && gc < wb[w].x + wb[w].w && y >= wb[w].y && y < wb[w].y + wb[w].h;
            if (in_win) continue;
            float g = 0;
            for (int p = 0; p < people; p++) {
                float dx = c - px[p], dy = y - py[p];
                float v = weight[p] * gd->gk * smooth(gd->radius, radius_in, sqrtf(dx * dx + dy * dy));
                if (v > g) g = v;
            }
            float shade = 1;
            if (!mask[i]) {
                int hits = 0;
                for (int j = -1; j <= 1; j++)
                    for (int k = -1; k <= 1; k++) {
                        int sy = y - 3 + j, sc = c - 2 + k;
                        if (sy >= 0 && sy < 240 && sc >= 0 && sc < pw && mask[(size_t)sy * pw + sc]) hits++;
                    }
                shade = 1 - gd->shadow * hits / 9.0f;
                float o = occlusion(c, y, vx, vy);
                shade *= 1 - AO_GRADE * o;
                fe_light_occluded += o * AO_GRADE >= 0.33f;
            }
            uint32_t v = keep[i];
            float r = (float)(v >> 16 & 255), gr = (float)(v >> 8 & 255), b = (float)(v & 255);
            float l = 0.299f * r + 0.587f * gr + 0.114f * b, desat = (1 - gd->sat) * (1 - 0.5f * g);
            r += (l - r) * desat; gr += (l - gr) * desat; b += (l - b) * desat;
            /* The room's curve away from the characters, their glow near them. */
            float a = 1 - g;
            int ir = (int)((a * curve[0][(int)r] + g * gd->gr * r) * shade);
            int ig = (int)((a * curve[1][(int)gr] + g * gd->gg * gr) * shade);
            int ib = (int)((a * curve[2][(int)b] + g * gd->gb * b) * shade);
            if (ir > 255) ir = 255;
            if (ig > 255) ig = 255;
            if (ib > 255) ib = 255;
            out[i] = 0xff000000u | (uint32_t)ir << 16 | (uint32_t)ig << 8 | (uint32_t)ib;
        }
    const float tone[3] = {gd->br, gd->bg, gd->bb};
    post(out, pw, at, wb, wn, 0.40f, gd->vig, tone, 120, 0.35f);
}
