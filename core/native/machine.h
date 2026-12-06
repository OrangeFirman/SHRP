/* Native machine glue: the contract the removed browser core (core/hooks/browser.c) also had. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "cartridge.h"

int sh_machine_reset(char *error, size_t error_len);   /* Reset: back to the title, battery RAM kept */
int sh_machine_boot(const uint8_t *image, size_t len, const uint8_t *battery, size_t battery_len,
                    char *error, size_t error_len);
/* The supported version that booted, or NULL before a boot. */
const ShVersion *sh_machine_version(void);
void sh_machine_frame(unsigned buttons);
/* The 256x240 picture as ARGB8888 (SDL) and as RGBA bytes (matches the
 * browser core's sh_pixels for parity hashes). */
const uint32_t *sh_machine_argb(void);
const uint8_t *sh_machine_rgba(void);
size_t sh_machine_audio(const int16_t **samples);
uint64_t sh_machine_memory_hash(void);
double sh_machine_compiled_share(void);
int sh_machine_battery(uint8_t out[8192]);
const uint8_t *sh_machine_ram(void);
/* Tests only: writes CPU RAM ($0000-$07FF) or cartridge RAM ($6000-$7FFF). */
void sh_machine_poke(unsigned address, uint8_t value);
/* Tests only: log the ROM addresses the interpreter runs from now on, and
 * write them as seeds. Returns the count, or -1 if the file cannot be written. */
void sh_machine_miss_start(void);
int sh_machine_miss_write(const char *path);
/* Machine state in the browser core's format: the NESRecomp state followed by
 * the shortcut state and "SHI1". Save returns a malloc'd buffer the caller
 * frees. Restore changes nothing on failure. */
int sh_machine_save(uint8_t **out, size_t *len, char *error, size_t error_len);
int sh_machine_restore(const uint8_t *bytes, size_t len, char *error, size_t error_len);

/* Hooks from core/hooks/field_input.inc (same names as the browser exports). */
void sh_shortcut(unsigned action);
void sh_confirm_press(void);
void sh_fast_text(int enabled);
int sh_choose_actor(unsigned id);
int sh_notice(void);
int sh_dark_field(void);
int sh_wheel_ready(void);       /* the field accepts a character switch now */
int sh_item_windows(int out[5]);   /* party.inc: the Item command's window owners, in order */
int sh_party_size(int id);      /* party.inc: the size of the group id is in (1-5) */
unsigned sh_roster(void);       /* bit i: character i can take over */
int sh_active_actor(void);
/* cheats.inc: flags (1 HP, 2 no random battles, 4 walls, 8 one-hit, 16 Pray), and an item
 * into the active character's carry slots. */
void sh_cheats(unsigned flags);
int sh_cheat_give(unsigned item);
int sh_cheat_warp_door(unsigned room, unsigned door);   /* teleport to that door of a room */
int sh_cheat_warp(unsigned room);   /* teleport to a room ($00-$5F) once the field is idle; 0 when not possible */

/* Front-end views. Reading them never changes machine state. */
const uint32_t *sh_machine_field_argb(void);   /* sprite_display.inc: sprites past the 8-per-line limit */
const uint8_t *sh_machine_ciram(void);         /* 2 KiB of nametable RAM */
/* What the PPU used for each of the 240 lines (cyc_core.h CycLine, same layout). */
typedef struct { uint16_t v; uint8_t fine_x, ctrl, mask, pad; } ShLine;
const ShLine *sh_machine_lines(void);
int sh_machine_mirroring(void);                /* 0 horizontal, 1 vertical, 2 screen A, 3 screen B */
uint8_t sh_machine_chr(unsigned address);      /* pattern memory $0000-$1FFF through the current mapping */
const uint8_t *sh_machine_palette(void);       /* the PPU's 32 bytes of palette RAM */
void sh_machine_sprite_cover(uint8_t *out);    /* 256x240: 1 where a sprite pixel shows in the last picture */
