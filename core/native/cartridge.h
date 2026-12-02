/* Source identity and in-memory patching for the native host.
 * Mirrors the removed browser player's cartridge.mjs: accept any dump whose PRG matches the
 * manifest, normalize the header in memory, verify and apply the IPS,
 * then verify the patched PRG. Nothing here writes a file. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SH_PRG_BYTES 262144u
#define SH_IMAGE_BYTES (16u + SH_PRG_BYTES)

typedef struct {
    uint8_t image[SH_IMAGE_BYTES];  /* normalized header + patched PRG */
    char log[512];                  /* the header transformation, for logs */
    char error[256];                /* actionable message on failure */
} ShCartridge;

/* Returns 1 and fills out->image on success; 0 with out->error set. */
int sh_prepare(const uint8_t *rom, size_t rom_len, const uint8_t *ips, size_t ips_len, ShCartridge *out);

/* For choosing files in a folder: does this file hold the supported source
 * PRG (any header), and is this the supported IPS? */
int sh_source_matches(const uint8_t *rom, size_t rom_len);
int sh_patch_matches(const uint8_t *ips, size_t ips_len);

/* Exposed for unit tests. Returns 1 on success, 0 with error set. */
int sh_apply_ips(uint8_t *image, size_t image_len, const uint8_t *patch, size_t patch_len, char *error, size_t error_len);
void sh_hex(const uint8_t *bytes, size_t n, char *out);
