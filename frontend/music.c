/* Music under sound effects (owner request, December 6, 2026: "Fix the
 * sound"; getting hurt cut into the music).
 *
 * The game's sound driver (bank $0B, update at $823D, called each frame from
 * $C146) keeps four channel records at $0150 (pulse 1, pulse 2, triangle,
 * noise), each with a music stream and an effect stream. While an effect
 * holds a channel its bit is set in the low nibble of $0F: the music stream
 * still advances, but the driver skips that channel's register writes, so
 * the NES plays the effect instead of the music, as the hardware's five
 * channels force.
 *
 * Here, every frame, the driver's update runs a second time on a copy of the
 * RAM taken before the frame, with the effect bits cleared, in a small 6502
 * interpreter reading the player's own ROM. Its register writes go to a
 * second APU of our own (pulse, triangle, noise), and the channels an effect
 * holds in the real machine are mixed back from it under the effect. The
 * game's state is never touched: the copy is thrown away. Presentation only;
 * Settings, Audio, Music under effects turns it off. (Menu sounds are sound.c.)
 */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "fe_internal.h"
#include "../core/native/machine.h"

#define RATE 48000.0
#define CPU_HZ 1789773.0

const uint8_t *fe_room_prg(void);
int apu_console(void);   /* upstream hw_apu.c: 1 NES, 2 Famicom (the output stage) */

/* ---- A 6502 for the driver: official opcodes, RAM copy, ROM, APU writes ---- */

static uint8_t mem[0x800];
static const uint8_t *prg;
static void apu_put(uint16_t a, uint8_t v);

static uint8_t rd(uint16_t a) {
    if (a < 0x2000) return mem[a & 0x7ff];
    if (a >= 0x8000 && a < 0xc000) return prg[0x0b * 0x4000 + (a - 0x8000)];
    if (a >= 0xc000) return prg[0x0f * 0x4000 + (a - 0xc000)];
    return 0;
}
static void wr(uint16_t a, uint8_t v) {
    if (a < 0x2000) mem[a & 0x7ff] = v;
    else if (a >= 0x4000 && a <= 0x4017) apu_put(a, v);
}

static struct { uint8_t a, x, y, s, p; uint16_t pc; } c;
enum { FC = 1, FZ = 2, FI = 4, FD = 8, FB = 16, FV = 64, FN = 128 };

static void nz(uint8_t v) { c.p = (uint8_t)((c.p & ~(FZ | FN)) | (v ? 0 : FZ) | (v & FN)); }
static void push(uint8_t v) { mem[0x100 + c.s--] = v; }
static uint8_t pull(void) { return mem[0x100 + ++c.s]; }
static uint16_t rd16(uint16_t a) { return (uint16_t)(rd(a) | rd((uint16_t)(a + 1)) << 8); }
static uint16_t zp16(uint8_t a) { return (uint16_t)(mem[a] | mem[(uint8_t)(a + 1)] << 8); }

static void adc(uint8_t v) {
    unsigned s = c.a + v + (c.p & FC);
    c.p = (uint8_t)((c.p & ~(FC | FV)) | (s > 0xff ? FC : 0) | ((~(c.a ^ v) & (c.a ^ s) & 0x80) ? FV : 0));
    c.a = (uint8_t)s;
    nz(c.a);
}
static void cmp(uint8_t r, uint8_t v) { c.p = (uint8_t)((c.p & ~FC) | (r >= v ? FC : 0)); nz((uint8_t)(r - v)); }

/* Runs from entry until its RTS. Returns 0 on an opcode it does not know
 * or a runaway loop, so a surprise in the ROM only silences the layer. */
static int run(uint16_t entry, int cap) {
    c.s = 0xfd;
    c.pc = entry;
    push(0xff); push(0xfe);   /* the RTS lands on $FFFF: done */
    while (cap-- > 0) {
        if (c.pc == 0xffff) return 1;
        uint8_t op = rd(c.pc++);
        uint16_t ea = 0;
        /* Addressing, from the opcode's low five bits (the 6502's regular
         * layout). Jumps, returns and implied opcodes take no operand here. */
        if (op != 0x00 && op != 0x20 && op != 0x40 && op != 0x60 && op != 0x4c && op != 0x6c) {
            int y_index = op == 0x96 || op == 0xb6 || op == 0xbe;   /* STX/LDX zp,Y and LDX abs,Y */
            switch (op & 0x1f) {
            case 0x01: ea = zp16((uint8_t)(rd(c.pc++) + c.x)); break;                                   /* (zp,X) */
            case 0x04: case 0x05: case 0x06: ea = rd(c.pc++); break;                                  /* zp */
            case 0x00: case 0x02: case 0x09: ea = c.pc++; break;                                      /* #imm */
            case 0x0c: case 0x0d: case 0x0e: ea = rd16(c.pc); c.pc += 2; break;                       /* abs */
            case 0x11: ea = (uint16_t)(zp16(rd(c.pc++)) + c.y); break;                                /* (zp),Y */
            case 0x14: case 0x15: case 0x16: ea = (uint8_t)(rd(c.pc++) + (y_index ? c.y : c.x)); break;   /* zp,X */
            case 0x19: ea = (uint16_t)(rd16(c.pc) + c.y); c.pc += 2; break;                           /* abs,Y */
            case 0x1c: case 0x1d: case 0x1e: ea = (uint16_t)(rd16(c.pc) + (y_index ? c.y : c.x)); c.pc += 2; break;   /* abs,X */
            }
        }
        switch (op) {
        case 0xa9: case 0xa5: case 0xb5: case 0xad: case 0xbd: case 0xb9: case 0xa1: case 0xb1: c.a = rd(ea); nz(c.a); break;
        case 0xa2: case 0xa6: case 0xb6: case 0xae: case 0xbe: c.x = rd(ea); nz(c.x); break;
        case 0xa0: case 0xa4: case 0xb4: case 0xac: case 0xbc: c.y = rd(ea); nz(c.y); break;
        case 0x85: case 0x95: case 0x8d: case 0x9d: case 0x99: case 0x81: case 0x91: wr(ea, c.a); break;
        case 0x86: case 0x96: case 0x8e: wr(ea, c.x); break;
        case 0x84: case 0x94: case 0x8c: wr(ea, c.y); break;
        case 0x69: case 0x65: case 0x75: case 0x6d: case 0x7d: case 0x79: case 0x61: case 0x71: adc(rd(ea)); break;
        case 0xe9: case 0xe5: case 0xf5: case 0xed: case 0xfd: case 0xf9: case 0xe1: case 0xf1: adc((uint8_t)~rd(ea)); break;
        case 0x29: case 0x25: case 0x35: case 0x2d: case 0x3d: case 0x39: case 0x21: case 0x31: c.a &= rd(ea); nz(c.a); break;
        case 0x09: case 0x05: case 0x15: case 0x0d: case 0x1d: case 0x19: case 0x01: case 0x11: c.a |= rd(ea); nz(c.a); break;
        case 0x49: case 0x45: case 0x55: case 0x4d: case 0x5d: case 0x59: case 0x41: case 0x51: c.a ^= rd(ea); nz(c.a); break;
        case 0xc9: case 0xc5: case 0xd5: case 0xcd: case 0xdd: case 0xd9: case 0xc1: case 0xd1: cmp(c.a, rd(ea)); break;
        case 0xe0: case 0xe4: case 0xec: cmp(c.x, rd(ea)); break;
        case 0xc0: case 0xc4: case 0xcc: cmp(c.y, rd(ea)); break;
        case 0x24: case 0x2c: { uint8_t v = rd(ea); c.p = (uint8_t)((c.p & ~(FZ | FV | FN)) | ((c.a & v) ? 0 : FZ) | (v & (FV | FN))); break; }
        case 0xe6: case 0xf6: case 0xee: case 0xfe: { uint8_t v = (uint8_t)(rd(ea) + 1); wr(ea, v); nz(v); break; }
        case 0xc6: case 0xd6: case 0xce: case 0xde: { uint8_t v = (uint8_t)(rd(ea) - 1); wr(ea, v); nz(v); break; }
        case 0x06: case 0x16: case 0x0e: case 0x1e: { uint8_t v = rd(ea); c.p = (uint8_t)((c.p & ~FC) | (v >> 7)); v <<= 1; wr(ea, v); nz(v); break; }
        case 0x46: case 0x56: case 0x4e: case 0x5e: { uint8_t v = rd(ea); c.p = (uint8_t)((c.p & ~FC) | (v & 1)); v >>= 1; wr(ea, v); nz(v); break; }
        case 0x26: case 0x36: case 0x2e: case 0x3e: { uint8_t v = rd(ea), o = c.p & FC; c.p = (uint8_t)((c.p & ~FC) | (v >> 7)); v = (uint8_t)(v << 1 | o); wr(ea, v); nz(v); break; }
        case 0x66: case 0x76: case 0x6e: case 0x7e: { uint8_t v = rd(ea), o = (uint8_t)((c.p & FC) << 7); c.p = (uint8_t)((c.p & ~FC) | (v & 1)); v = (uint8_t)(v >> 1 | o); wr(ea, v); nz(v); break; }
        case 0x0a: c.p = (uint8_t)((c.p & ~FC) | (c.a >> 7)); c.a <<= 1; nz(c.a); break;
        case 0x4a: c.p = (uint8_t)((c.p & ~FC) | (c.a & 1)); c.a >>= 1; nz(c.a); break;
        case 0x2a: { uint8_t o = c.p & FC; c.p = (uint8_t)((c.p & ~FC) | (c.a >> 7)); c.a = (uint8_t)(c.a << 1 | o); nz(c.a); break; }
        case 0x6a: { uint8_t o = (uint8_t)((c.p & FC) << 7); c.p = (uint8_t)((c.p & ~FC) | (c.a & 1)); c.a = (uint8_t)(c.a >> 1 | o); nz(c.a); break; }
        case 0xaa: c.x = c.a; nz(c.x); break;
        case 0xa8: c.y = c.a; nz(c.y); break;
        case 0x8a: c.a = c.x; nz(c.a); break;
        case 0x98: c.a = c.y; nz(c.a); break;
        case 0xba: c.x = c.s; nz(c.x); break;
        case 0x9a: c.s = c.x; break;
        case 0xe8: nz(++c.x); break;
        case 0xc8: nz(++c.y); break;
        case 0xca: nz(--c.x); break;
        case 0x88: nz(--c.y); break;
        case 0x18: c.p &= (uint8_t)~FC; break;
        case 0x38: c.p |= FC; break;
        case 0x58: c.p &= (uint8_t)~FI; break;
        case 0x78: c.p |= FI; break;
        case 0xb8: c.p &= (uint8_t)~FV; break;
        case 0xd8: c.p &= (uint8_t)~FD; break;
        case 0xf8: c.p |= FD; break;   /* no decimal mode on the NES */
        case 0x48: push(c.a); break;
        case 0x68: c.a = pull(); nz(c.a); break;
        case 0x08: push(c.p | FB | 0x20); break;
        case 0x28: c.p = pull(); break;
        case 0xea: break;
        case 0x4c: c.pc = rd16(c.pc); break;
        case 0x6c: { uint16_t p = rd16(c.pc); c.pc = (uint16_t)(rd(p) | rd((uint16_t)((p & 0xff00) | ((p + 1) & 0xff))) << 8); break; }
        case 0x20: { uint16_t t = rd16(c.pc); uint16_t r = (uint16_t)(c.pc + 1); push((uint8_t)(r >> 8)); push((uint8_t)r); c.pc = t; break; }
        case 0x60: { uint16_t r = pull(); r |= (uint16_t)(pull() << 8); c.pc = (uint16_t)(r + 1); break; }
        case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xb0: case 0xd0: case 0xf0: {
            static const uint8_t flag[4] = {FN, FV, FC, FZ};
            int8_t d = (int8_t)rd(c.pc++);
            int set = (c.p & flag[op >> 6]) != 0;
            if (set == ((op >> 5) & 1)) c.pc = (uint16_t)(c.pc + d);
            break;
        }
        default: return 0;
        }
    }
    return 0;
}

/* ---- A second APU: pulse, triangle and noise, for the music only ---- */

static const uint8_t length_table[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                         12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint16_t noise_period[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const uint8_t duty_table[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0}, {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};

typedef struct { int start, divider, decay, period, loop, constant, volume; } Envelope;
typedef struct {
    int on, duty, seq, length, halt, timer;
    double acc;
    Envelope env;
    int sweep_on, sweep_period, sweep_neg, sweep_shift, sweep_reload, sweep_div, ones;
} Pulse;
typedef struct { int on, seq, length, halt, timer, linear, linear_reload, reload_flag; double acc; } Triangle;
typedef struct { int on, length, halt, mode, period; unsigned lfsr; double acc; Envelope env; } Noise;

static struct {
    Pulse p[2];
    Triangle t;
    Noise n;
    double seq_acc;   /* quarter frames */
    float gain[4];    /* fade per channel */
    double f[7];      /* the output stage's filters */
} apu;

static void apu_reset(void) {
    memset(&apu, 0, sizeof(apu));
    apu.p[1].ones = 1;
    apu.n.lfsr = 1;
}

static void apu_put(uint16_t a, uint8_t v) {
    if (a < 0x4008) {
        Pulse *p = &apu.p[(a >> 2) & 1];
        switch (a & 3) {
        case 0: p->duty = v >> 6; p->halt = p->env.loop = (v >> 5) & 1; p->env.constant = (v >> 4) & 1; p->env.period = v & 15; break;
        case 1: p->sweep_on = v >> 7; p->sweep_period = (v >> 4) & 7; p->sweep_neg = (v >> 3) & 1; p->sweep_shift = v & 7; p->sweep_reload = 1; break;
        case 2: p->timer = (p->timer & 0x700) | v; break;
        case 3: p->timer = (p->timer & 0xff) | (v & 7) << 8; if (p->on) p->length = length_table[v >> 3]; p->seq = 0; p->env.start = 1; break;
        }
    } else if (a < 0x400c) {
        Triangle *t = &apu.t;
        switch (a & 3) {
        case 0: t->halt = v >> 7; t->linear_reload = v & 0x7f; break;
        case 2: t->timer = (t->timer & 0x700) | v; break;
        case 3: t->timer = (t->timer & 0xff) | (v & 7) << 8; if (t->on) t->length = length_table[v >> 3]; t->reload_flag = 1; break;
        }
    } else if (a < 0x4010) {
        Noise *n = &apu.n;
        switch (a & 3) {
        case 0: n->halt = n->env.loop = (v >> 5) & 1; n->env.constant = (v >> 4) & 1; n->env.period = v & 15; break;
        case 2: n->mode = v >> 7; n->period = noise_period[v & 15]; break;
        case 3: if (n->on) n->length = length_table[v >> 3]; n->env.start = 1; break;
        }
    } else if (a == 0x4015) {
        apu.p[0].on = v & 1; apu.p[1].on = (v >> 1) & 1; apu.t.on = (v >> 2) & 1; apu.n.on = (v >> 3) & 1;
        if (!apu.p[0].on) apu.p[0].length = 0;
        if (!apu.p[1].on) apu.p[1].length = 0;
        if (!apu.t.on) apu.t.length = 0;
        if (!apu.n.on) apu.n.length = 0;
    }
}

static void envelope_clock(Envelope *e) {
    if (e->start) { e->start = 0; e->decay = 15; e->divider = e->period; return; }
    if (e->divider) { e->divider--; return; }
    e->divider = e->period;
    if (e->decay) e->decay--;
    else if (e->loop) e->decay = 15;
}
static int sweep_target(const Pulse *p) {
    int change = p->timer >> p->sweep_shift;
    return p->sweep_neg ? p->timer - change - p->ones : p->timer + change;
}
static void quarter(int half) {
    envelope_clock(&apu.p[0].env);
    envelope_clock(&apu.p[1].env);
    envelope_clock(&apu.n.env);
    Triangle *t = &apu.t;
    if (t->reload_flag) t->linear = t->linear_reload;
    else if (t->linear) t->linear--;
    if (!t->halt) t->reload_flag = 0;
    if (!half) return;
    for (int i = 0; i < 2; i++) {
        Pulse *p = &apu.p[i];
        if (p->length && !p->halt) p->length--;
        if (p->sweep_div == 0 && p->sweep_on && p->sweep_shift && p->timer >= 8 && sweep_target(p) <= 0x7ff) p->timer = sweep_target(p);
        if (p->sweep_div == 0 || p->sweep_reload) { p->sweep_div = p->sweep_period; p->sweep_reload = 0; }
        else p->sweep_div--;
    }
    if (t->length && !t->halt) t->length--;
    if (apu.n.length && !apu.n.halt) apu.n.length--;
}

static int pulse_level(Pulse *p, double cycles) {
    p->acc += cycles;
    double period = (p->timer + 1) * 2.0;
    while (p->acc >= period) { p->acc -= period; p->seq = (p->seq + 1) & 7; }
    if (!p->on || !p->length || p->timer < 8 || (!p->sweep_neg && sweep_target(p) > 0x7ff)) return 0;
    if (!duty_table[p->duty][p->seq]) return 0;
    return p->env.constant ? p->env.period : p->env.decay;
}
static int triangle_level(Triangle *t, double cycles) {
    static const uint8_t wave[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                     0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    if (t->on && t->length && t->linear && t->timer >= 2) {
        t->acc += cycles;
        double period = t->timer + 1.0;
        while (t->acc >= period) { t->acc -= period; t->seq = (t->seq + 1) & 31; }
    }
    return wave[t->seq];
}
static int noise_level(Noise *n, double cycles) {
    n->acc += cycles;
    if (n->period)
        while (n->acc >= n->period) {
            n->acc -= n->period;
            unsigned bit = (n->lfsr ^ (n->lfsr >> (n->mode ? 6 : 1))) & 1;
            n->lfsr = (n->lfsr >> 1) | bit << 14;
        }
    if (!n->on || !n->length || (n->lfsr & 1)) return 0;
    return n->env.constant ? n->env.period : n->env.decay;
}

/* ---- The layer ---- */

static int ready, failed;
static int layered;   /* channels mixed in during the last frame, for the tests */

void fe_sound_reset(void) {
    apu_reset();
    ready = 0;
    failed = 0;
    layered = 0;
}

void fe_sound_before(void) {
    memcpy(mem, sh_machine_ram(), sizeof(mem));
    ready = 1;
}

int fe_sound_layered(void) { return layered; }

/* After the frame: the music's frame on the second APU, and the channels an
 * effect holds added to the frame's samples (before the volume). */
void fe_sound_after(int16_t *pcm, size_t n) {
    prg = fe_room_prg();
    layered = 0;
    if (!ready || !prg || failed) return;
    ready = 0;
    const uint8_t *ram = sh_machine_ram();
    int held = ram[0x0f] & 15;   /* the channels an effect holds now */
    /* The driver's update on the copy, with no effect anywhere. $04 set
     * means a request was being made when the frame began: the driver
     * returns at once, and so does the copy. */
    mem[0x0f] &= 0xf0;
    c.a = c.x = c.y = 0;
    c.p = FI;
    if (!run(0x823d, 40000)) { failed = 1; return; }
    if (!fe.s.layered_sound) held = 0;
    /* The machine's own mixer and output stage (upstream hw_apu.c): the
     * DAC curves, then two high-passes and a low-pass for a NES (one 37 Hz
     * high-pass for a Famicom), so the music comes back at its own level. */
    const double pi = 3.14159265358979, dt = 1.0 / RATE;
    double rc90 = 1 / (2 * pi * 90), rc440 = 1 / (2 * pi * 440), rc14k = 1 / (2 * pi * 14000), rc37 = 1 / (2 * pi * 37);
    double hp90 = rc90 / (rc90 + dt), hp440 = rc440 / (rc440 + dt), lp = dt / (rc14k + dt), hp37 = rc37 / (rc37 + dt);
    int famicom = apu_console() == 2;
    double sub = CPU_HZ / RATE / 4;
    double quarter_len = n ? (double)n / 4.0 : 1;
    int q = 0;
    for (size_t i = 0; i < n; i++) {
        while (q < 4 && (double)i >= quarter_len * (q + 1) - 1) { quarter(q & 1); q++; }
        for (int k = 0; k < 4; k++) {   /* 5 ms fades, no clicks */
            float want = (held >> k) & 1 ? 1.0f : 0.0f;
            if (apu.gain[k] < want) { apu.gain[k] += 1.0f / 240.0f; if (apu.gain[k] > want) apu.gain[k] = want; }
            else if (apu.gain[k] > want) { apu.gain[k] -= 1.0f / 240.0f; if (apu.gain[k] < want) apu.gain[k] = want; }
        }
        double level = 0;
        for (int j = 0; j < 4; j++) {   /* four points a sample, averaged */
            double l0 = pulse_level(&apu.p[0], sub) * apu.gain[0], l1 = pulse_level(&apu.p[1], sub) * apu.gain[1];
            double lt = triangle_level(&apu.t, sub) * apu.gain[2], ln = noise_level(&apu.n, sub) * apu.gain[3];
            double ps = l0 + l1, ts = 3 * lt + 2 * ln;
            level += (ps > 0 ? 95.52 / (8128.0 / ps + 100) : 0) + (ts > 0 ? 163.67 / (24329.0 / ts + 100) : 0);
        }
        level /= 4;
        double h1 = hp90 * (apu.f[1] + level - apu.f[0]);
        apu.f[0] = level; apu.f[1] = h1;
        double h2 = hp440 * (apu.f[3] + h1 - apu.f[2]);
        apu.f[2] = h1; apu.f[3] = h2;
        apu.f[4] += lp * (h2 - apu.f[4]);
        double fam = hp37 * (apu.f[6] + level - apu.f[5]);
        apu.f[5] = level; apu.f[6] = fam;
        double y = (famicom ? fam : apu.f[4]) * 30000.0;
        int s = pcm[i] + (int)y;
        pcm[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
    while (q < 4) { quarter(q & 1); q++; }
    for (int k = 0; k < 4; k++) if (apu.gain[k] > 0) layered |= 1 << k;
}
