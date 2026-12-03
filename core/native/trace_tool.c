/* Developer tracer for the routine map (Phase 2). Not shipped.
 *
 *   sweet-home-trace.exe --rom <file.nes> --ips <SH100.IPS> --input <events> [--checkpoint N]
 *       --from F --to T [--watch LO:HI]... [--calls max-depth] [--out file]
 *       [--dump F --dump-file path]   CPU RAM, cartridge RAM and picture after frame F
 *       [--state file.state]          start from a front-end save state instead of power-on
 * Extra probe events: 16+row enters the Party command's final step from the field.
 *
 * Runs the same input and event records as `sweet-home --headless --events`
 * (see core/native/main.c). During frames F..T it runs the interpreter, so
 * the program counter is exact at every instruction. The interpreter matches
 * the compiled code frame for frame (the browser-era parity tests, and the native suites since).
 * It reports:
 *   - every change to a watched address, with the writing PC and the call chain
 *   - every subroutine entered, with its first frame and call count
 *   - with --calls, each call, NMI and computed jump, indented by depth
 *
 * tools/build_trace.py compiles upstream cyc_trace.c with
 * cyc_trace_instruction renamed, so this file sees each instruction start. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cyc_core.h"
#include "cyc_run.h"
#include "cyc_trace.h"
#include "cpu6502.h"
#include "hw_internal.h"
#include "cartridge.h"
#include "machine.h"
#include "cyc_mod.h"
#include "persist.h"

void sh_trace_instruction_original(uint16_t pc, uint8_t a, uint8_t x, uint8_t y, uint8_t s, uint8_t p);

typedef struct { uint16_t entry, ret; uint8_t bank, s0; } Frame;
static Frame stack[256];
static int depth;
static uint16_t cur_pc;
static uint8_t last_op, cur_a, cur_x, cur_y;
static unsigned frame_no;
static FILE *out;
static uint8_t watched[65536], shadow[65536];
static int log_calls, call_depth_limit = 64;

typedef struct { uint16_t entry; uint8_t bank; unsigned first, count; } Entry;
static Entry entries[4096];
static int entry_count;

static uint8_t peek(uint16_t addr) {
    if (addr < 0x2000) return hw.ram[addr & 0x7ff];
    if (addr >= 0x8000) return hw_cart_prg_read(addr);
    if (addr >= 0x6000) return hw_cart.wram[(addr - 0x6000) % (hw_cart.wram_len ? hw_cart.wram_len : 1)];
    return 0;
}

static uint8_t sh_machine_battery_byte(uint16_t offset) { return hw_cart.wram[offset]; }

static uint8_t bank_of(uint16_t addr) {
    if (addr >= 0xc000) return (uint8_t)(hw_prg_bank4(addr) / 4);
    if (addr >= 0x8000) return (uint8_t)(hw_prg_bank4(addr) / 4);
    return 0xff; /* RAM */
}

static void note_entry(uint16_t entry, uint8_t bank) {
    for (int i = 0; i < entry_count; i++)
        if (entries[i].entry == entry && entries[i].bank == bank) { entries[i].count++; return; }
    if (entry_count < 4096) entries[entry_count++] = (Entry){entry, bank, frame_no, 1};
}

static void push(uint16_t entry, uint16_t ret, uint8_t s0, const char *kind) {
    if (log_calls && depth < call_depth_limit)
        fprintf(out, "F%u %*s%s %02X:%04X\n", frame_no, depth * 2, "", kind, bank_of(entry), entry);
    if (depth < 256) stack[depth++] = (Frame){entry, ret, bank_of(entry), s0};
    note_entry(entry, bank_of(entry));
}

void cyc_trace_instruction(uint16_t pc, uint8_t a, uint8_t x, uint8_t y, uint8_t s, uint8_t p) {
    sh_trace_instruction_original(pc, a, x, y, s, p);
    /* A frame ends once the stack pointer is back at or above its caller's.
     * An RTS that lands anywhere but the return address is a computed jump
     * (the $EC30 inline jump tables): log where it went. */
    int returned = 0;
    uint16_t expected = 0;
    while (depth && s >= stack[depth - 1].s0) { expected = stack[depth - 1].ret; depth--; returned = 1; }
    if (log_calls && returned && last_op == 0x60 && pc != expected && depth < call_depth_limit)
        fprintf(out, "F%u %*sJUMP %02X:%04X (from %04X)\n", frame_no, depth * 2, "", bank_of(pc), pc, cur_pc);
    /* JMP (ind): the $EC30 jump tables end this way. */
    if (log_calls && last_op == 0x6c && depth < call_depth_limit)
        fprintf(out, "F%u %*sJUMP %02X:%04X (from %04X)\n", frame_no, depth * 2, "", bank_of(pc), pc, cur_pc);
    uint16_t nmi = (uint16_t)(peek(0xfffa) | peek(0xfffb) << 8);
    uint16_t irq = (uint16_t)(peek(0xfffe) | peek(0xffff) << 8);
    if (last_op == 0x20) push(pc, (uint16_t)(cur_pc + 3), (uint8_t)(s + 2), "CALL");
    else if (pc == nmi || pc == irq) push(pc, 0, (uint8_t)(s + 3), pc == nmi ? "NMI" : "IRQ");
    cur_pc = pc; cur_a = a; cur_x = x; cur_y = y;
    last_op = peek(pc);
}

static void chain(char *buf, size_t n) {
    size_t used = 0;
    buf[0] = 0;
    for (int i = 0; i < depth && used + 12 < n; i++)
        used += (size_t)snprintf(buf + used, n - used, "%s%02X:%04X", i ? ">" : "", stack[i].bank, stack[i].entry);
}

static void cycle_hook(const CycTraceCycle *c) {
    if (c->kind != 'W' || c->dma || !watched[c->addr]) return;
    if (shadow[c->addr] == c->value) return;
    char calls[1024];
    chain(calls, sizeof(calls));
    fprintf(out, "F%u W $%04X %02X->%02X pc=%02X:%04X A=%02X X=%02X Y=%02X  %s\n", frame_no, c->addr,
            shadow[c->addr], c->value, bank_of(cur_pc), cur_pc, cur_a, cur_x, cur_y, calls);
    shadow[c->addr] = c->value;
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = malloc(size > 0 ? (size_t)size : 1);
    if (data && fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); data = NULL; }
    fclose(f);
    *len = data ? (size_t)size : 0;
    return data;
}

int main(int argc, char **argv) {
    const char *rom_path = NULL, *ips_path = NULL, *input_path = NULL, *out_path = NULL;
    unsigned from = 0, to = 0, checkpoint = 0, dump_at = 0;
    const char *dump_path = NULL, *state_path = NULL;
    out = stdout;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--rom")) rom_path = argv[i + 1];
        else if (!strcmp(argv[i], "--ips")) ips_path = argv[i + 1];
        else if (!strcmp(argv[i], "--input")) input_path = argv[i + 1];
        else if (!strcmp(argv[i], "--out")) out_path = argv[i + 1];
        else if (!strcmp(argv[i], "--from")) from = (unsigned)strtoul(argv[i + 1], NULL, 10);
        else if (!strcmp(argv[i], "--to")) to = (unsigned)strtoul(argv[i + 1], NULL, 10);
        else if (!strcmp(argv[i], "--checkpoint")) checkpoint = (unsigned)strtoul(argv[i + 1], NULL, 10);
        else if (!strcmp(argv[i], "--dump")) { dump_at = (unsigned)strtoul(argv[i + 1], NULL, 10); }
        else if (!strcmp(argv[i], "--dump-file")) { dump_path = argv[i + 1]; }
        else if (!strcmp(argv[i], "--state")) { state_path = argv[i + 1]; }
        else if (!strcmp(argv[i], "--calls")) { log_calls = 1; call_depth_limit = atoi(argv[i + 1]); }
        else if (!strcmp(argv[i], "--watch")) {
            unsigned lo, hi;
            if (sscanf(argv[i + 1], "%x:%x", &lo, &hi) != 2 || lo > hi || hi > 0xffff) { fprintf(stderr, "bad --watch\n"); return 2; }
            for (unsigned a = lo; a <= hi; a++) watched[a] = 1;
        } else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (!rom_path || !ips_path || !input_path || !from || to < from) {
        fprintf(stderr, "usage: sweet-home-trace --rom <nes> --ips <ips> --input <events> --from F --to T [--checkpoint N] [--watch LO:HI]... [--out file]\n");
        return 2;
    }
    if (out_path && !(out = fopen(out_path, "w"))) { fprintf(stderr, "cannot write %s\n", out_path); return 1; }
    size_t rom_len, ips_len, input_len;
    uint8_t *rom = read_file(rom_path, &rom_len), *ips = read_file(ips_path, &ips_len), *input = read_file(input_path, &input_len);
    static ShCartridge cart;
    char error[512];
    if (!rom || !ips || !input || !sh_prepare(rom, rom_len, ips, ips_len, &cart)) { fprintf(stderr, "inputs: %s\n", cart.error); return 1; }
    if (!sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error))) { fprintf(stderr, "%s\n", error); return 1; }
    if (state_path) {
        uint8_t *payload;
        size_t payload_len;
        if (!sh_state_read(state_path, &payload, &payload_len, error, sizeof(error)) ||
            !sh_machine_restore(payload, payload_len, error, sizeof(error))) { fprintf(stderr, "%s: %s\n", state_path, error); return 1; }
        free(payload);
    }
    uint8_t *raw = NULL;
    size_t raw_len = 0;
    for (size_t pos = 0; pos < input_len; ) {
        uint8_t buttons = input[pos++], count = input[pos++];
        frame_no++;
        for (uint8_t i = 0; i < count; i++) {
            uint8_t e = input[pos++];
            if (e >= 1 && e <= 4) sh_shortcut(e);
            else if (e == 5) sh_confirm_press();
            else if (e == 6 || e == 7) sh_fast_text(e == 6);
            else if (e == 8 && raw) sh_machine_restore(raw, raw_len, error, sizeof(error));
            else if (e >= 16 && e < 21) {
                /* Probe: enter the Party command's final step ($D974) directly
                 * from the field, with the Party-list row already chosen. */
                cyc_mod_poke(0x51, 4); cyc_mod_poke(0x52, 2); cyc_mod_poke(0x53, 0);
                cyc_mod_poke(0x54, 3); cyc_mod_poke(0x88, 0); cyc_mod_poke(0x89, (uint8_t)(e - 16));
            } else if (e >= 40 && e < 44) {
                /* Probe: turn the active character (0 east, 1 west, 2 south,
                 * 3 north), as the Team shortcut does before submitting. */
                uint8_t active = sh_machine_battery_byte(0x179);
                cyc_mod_poke((uint16_t)(0x55f + active), (uint8_t)(e - 40));
                cyc_mod_poke((uint16_t)(0x595 + active), (uint8_t)(e - 40));
            } else if (e >= 24 && e <= 26) {
                /* Probe: run command row 1 (Item), 4 (Look) or 3 (Team) from
                 * its first step, as if chosen in the command window. */
                static const uint8_t rows[] = {1, 4, 3};
                cyc_mod_poke(0x51, 4); cyc_mod_poke(0x52, 2); cyc_mod_poke(0x53, rows[e - 24]);
                cyc_mod_poke(0x54, 0); cyc_mod_poke(0x55, 0); cyc_mod_poke(0x88, 0);
            }
            fprintf(out, "F%u event %u\n", frame_no, e);
        }
        int tracing = frame_no >= from && frame_no <= to;
        if (tracing && frame_no == from) {
            for (unsigned a = 0; a < 65536; a++) if (watched[a]) shadow[a] = peek((uint16_t)a);
            depth = 0; last_op = 0;
        }
        cyc_trace_enabled = tracing;
        cyc_run_native = !tracing;
        cyc_trace_cycle_hook = tracing ? cycle_hook : NULL;
        if (tracing && buttons) fprintf(out, "F%u buttons %02X\n", frame_no, buttons);
        sh_machine_frame(buttons);
        const int16_t *pcm;
        sh_machine_audio(&pcm);
        if (frame_no == checkpoint) { free(raw); sh_machine_save(&raw, &raw_len, error, sizeof(error)); }
        if (frame_no == dump_at && dump_path) {
            /* CPU RAM, 8 KiB cartridge RAM, then the 256x240 RGBA picture. */
            FILE *d = fopen(dump_path, "wb");
            if (d) {
                fwrite(sh_machine_ram(), 1, 2048, d);
                uint8_t battery[8192];
                sh_machine_battery(battery);
                fwrite(battery, 1, 8192, d);
                fwrite(sh_machine_rgba(), 1, 256 * 240 * 4, d);
                fclose(d);
            }
        }
        if (frame_no == to) break;
    }
    fprintf(out, "# subroutines entered in frames %u-%u (bank:entry first-frame count)\n", from, to);
    for (int i = 0; i < entry_count; i++)
        fprintf(out, "SUB %02X:%04X F%u x%u\n", entries[i].bank, entries[i].entry, entries[i].first, entries[i].count);
    if (out != stdout) fclose(out);
    return 0;
}
