/* Source identity and in-memory patching for the native host.
 * Mirrors the removed browser player's cartridge.mjs: accept any dump whose
 * PRG matches one of the supported versions in roms/manifest.json, normalize
 * the header in memory, verify and apply the IPS, then verify the patched
 * PRG. A version is a dump with one translation: the same dump takes either
 * supported IPS, and the IPS decides the version. A dump that already
 * carries a translation needs no IPS. Nothing here writes a file. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SH_PRG_BYTES 262144u
#define SH_IMAGE_BYTES (16u + SH_PRG_BYTES)
#define SH_MAX_VERSIONS 4

/* One supported version of the game (roms/manifest.json, "versions"). */
typedef struct {
    const char *id;            /* "hm02", "original", "hm02-siege", "original-siege" */
    const char *name;          /* for messages and logs */
    const char *source_prg;    /* SHA-256 of the untranslated PRG */
    const char *patched_prg;   /* SHA-256 of the translated PRG: what a build is made from */
    const char *header;        /* the iNES header used in memory, hex */
    const char *patch;         /* SHA-256 of the IPS that translates it */
} ShVersion;

int sh_version_count(void);
const ShVersion *sh_version(int index);
/* The version whose patched PRG this is, or NULL. */
const ShVersion *sh_version_of_patched(const uint8_t *prg);
/* Tests: the reference file recorded on this version. The first version uses
 * path itself; another inserts its id, so frames.json becomes
 * frames-original.json. Timing differs between versions (docs/versions.md). */
void sh_version_file(const ShVersion *version, const char *path, char *out, size_t n);

typedef struct {
    uint8_t image[SH_IMAGE_BYTES];  /* normalized header + patched PRG */
    const ShVersion *version;       /* which supported version */
    int prepatched;                 /* the ROM already carried the patch */
    char log[512];                  /* the header transformation, for logs */
    char error[256];                /* actionable message on failure */
} ShCartridge;

/* Returns 1 and fills out->image on success; 0 with out->error set. The IPS
 * may be NULL when the ROM is already translated; it is ignored then. An
 * untranslated dump becomes the version of that dump the IPS belongs to. */
int sh_prepare(const uint8_t *rom, size_t rom_len, const uint8_t *ips, size_t ips_len, ShCartridge *out);

/* For choosing files in a folder. sh_rom_kind: 0 not supported, 1 a
 * supported untranslated dump (needs the IPS), 2 already translated. */
int sh_rom_kind(const uint8_t *rom, size_t rom_len);
int sh_source_matches(const uint8_t *rom, size_t rom_len);   /* sh_rom_kind != 0 */
int sh_patch_matches(const uint8_t *ips, size_t ips_len);   /* any supported translation */

/* Exposed for unit tests. Returns 1 on success, 0 with error set. */
int sh_apply_ips(uint8_t *image, size_t image_len, const uint8_t *patch, size_t patch_len, char *error, size_t error_len);
void sh_hex(const uint8_t *bytes, size_t n, char *out);
