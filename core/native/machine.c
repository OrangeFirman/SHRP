#include "machine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cyc_core.h"
#include "cyc_state.h"
#include "hw_internal.h"
#include "cyc_recomp.h"
#include "cyc_run.h"
#include "recomp_mod/sha256.h"
#include "cartridge.h"

#include "../hooks/field_input.inc"

/* The browser's steady-sprite view, reused unchanged. It writes into this
 * file's own ARGB buffer instead of the browser's RGBA one. */
extern uint32_t hw_palette_argb[512];
static uint32_t field_argb[256 * 240];
#define API static
#define rgba field_argb
#define to_rgba(p) (p)
#define sh_pixels() memcpy(field_argb, cyc_frame_argb(), sizeof(field_argb))
#include "../hooks/sprite_display.inc"
#undef sh_pixels
#undef to_rgba
#undef rgba
#undef API
const uint32_t *sh_machine_field_argb(void) { return sh_field_pixels(); }
const uint8_t *sh_machine_ciram(void) { size_t n; return cyc_ppu_ciram(&n); }
_Static_assert(sizeof(ShLine) == sizeof(CycLine), "ShLine mirrors CycLine");
const ShLine *sh_machine_lines(void) { return (const ShLine *)cyc_frame_lines(); }
int sh_machine_mirroring(void) { return (int)hw_cart.mirroring; }

static int16_t pcm[2048];
static uint8_t rgba[256 * 240 * 4];
static const ShVersion *booted;

const ShVersion *sh_machine_version(void) { return booted; }

int sh_machine_boot(const uint8_t *image, size_t len, const uint8_t *battery, size_t battery_len,
                    char *error, size_t error_len) {
    if (len != SH_IMAGE_BYTES) { snprintf(error, error_len, "Unexpected cartridge size."); return 0; }
    /* One of the supported translated versions, and the one this executable's
     * generated code was compiled from (NESRecomp embeds its PRG hash). */
    const ShVersion *version = sh_version_of_patched(image + 16);
    if (!version) { snprintf(error, error_len, "This is not a supported patched PRG."); return 0; }
    if (!cyc_load_ines(image, len)) { snprintf(error, error_len, "The machine refused the cartridge."); return 0; }
    if (cyc_prg_hash() != cyc_native_prg_hash) {
        snprintf(error, error_len, "This build was compiled from a different version of the game (yours is %s). Rebuild.", version->name);
        return 0;
    }
    booted = version;
    if (cyc_nvram_size(0) != 8192) { snprintf(error, error_len, "Expected 8 KiB battery RAM."); return 0; }
    if (battery_len && !cyc_nvram_import(0, battery, battery_len)) {
        snprintf(error, error_len, "The battery save does not match this cartridge."); return 0;
    }
    cyc_power_on(0);
    cyc_run_power_on();
    if (!cyc_audio_enable(48000)) { snprintf(error, error_len, "Audio could not start."); return 0; }
    return 1;
}

void sh_machine_frame(unsigned buttons) {
    cyc_set_controller(0, (uint8_t)prepare_input(buttons));
    cyc_run_frame();
    finish_input();
}

const uint32_t *sh_machine_argb(void) { return cyc_frame_argb(); }

const uint8_t *sh_machine_rgba(void) {
    const uint32_t *src = cyc_frame_argb();
    for (size_t i = 0; i < 256 * 240; i++) {
        uint32_t p = src[i];
        rgba[i * 4] = (uint8_t)(p >> 16);
        rgba[i * 4 + 1] = (uint8_t)(p >> 8);
        rgba[i * 4 + 2] = (uint8_t)p;
        rgba[i * 4 + 3] = 255;
    }
    return rgba;
}

size_t sh_machine_audio(const int16_t **samples) {
    *samples = pcm;
    return cyc_audio_read(pcm, 2048);
}

uint64_t sh_machine_memory_hash(void) { return cyc_mem_state_hash(); }

double sh_machine_compiled_share(void) {
    uint64_t all = cyc_cycle_count();
    return all ? (double)cyc_run_native_cycles / (double)all : 0;
}

int sh_machine_battery(uint8_t out[8192]) { return cyc_nvram_export(0, out, 8192); }

const uint8_t *sh_machine_ram(void) { return cyc_cpu_ram(); }
/* Tests only: build a situation the scripted routes do not reach. */
void sh_machine_poke(unsigned address, uint8_t value) {
    if (address < 0x800) hw.ram[address] = value;
    else if (address >= 0x6000 && address < 0x8000) hw_cart.wram[address - 0x6000] = value;
}

/* Tests only: the ROM instructions the interpreter ran, written as generator
 * seeds (`4k:BB:AAAA count`, game.toml cycle_seed_file; docs/versions.md). */
void sh_machine_miss_start(void) {
    if (!cyc_run_miss) cyc_run_miss = calloc(cyc_run_miss_slots(), sizeof(uint32_t));
}
int sh_machine_miss_write(const char *path) {
    FILE *f = cyc_run_miss ? fopen(path, "w") : NULL;
    if (!f) return -1;
    int n = 0;
    for (size_t i = 0; i < cyc_run_miss_slots(); i++) {
        if (!cyc_run_miss[i]) continue;
        unsigned bank;
        uint16_t addr;
        cyc_run_miss_decode((unsigned)i, &bank, &addr);
        fprintf(f, "4k:%02X:%04X %u\n", bank, addr, cyc_run_miss[i]);
        n++;
    }
    return fclose(f) ? -1 : n;
}

int sh_machine_save(uint8_t **out, size_t *len, char *error, size_t error_len) {
    uint8_t *state = NULL;
    size_t state_len = 0;
    *out = NULL; *len = 0;
    if (!cyc_state_save(&state, &state_len, error, error_len)) return 0;
    uint8_t *wrapped = realloc(state, state_len + sizeof(input) + 4);
    if (!wrapped) { free(state); snprintf(error, error_len, "Not enough memory for a save state."); return 0; }
    memcpy(wrapped + state_len, &input, sizeof(input));
    memcpy(wrapped + state_len + sizeof(input), "SHI1", 4);
    *out = wrapped;
    *len = state_len + sizeof(input) + 4;
    return 1;
}

int sh_machine_restore(const uint8_t *bytes, size_t len, char *error, size_t error_len) {
    FieldInput restored = {0};
    if (len >= sizeof(restored) + 4 && !memcmp(bytes + len - 4, "SHI1", 4)) {
        len -= sizeof(restored) + 4;
        memcpy(&restored, bytes + len, sizeof(restored));
        if (restored.action > PARTY_PICK || restored.stage > ENTERED || restored.actor >= 5 ||
            restored.fast_page > 1 || restored.consume_confirm > 1) {
            snprintf(error, error_len, "Invalid shortcut state.");
            return 0;
        }
    }
    if (!cyc_state_load(bytes, len, error, error_len)) return 0;
    input = restored;
    input_notice = 0;
    return 1;
}
