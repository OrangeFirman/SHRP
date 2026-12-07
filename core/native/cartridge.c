#include "cartridge.h"
#include <stdio.h>
#include <string.h>
#include "recomp_mod/sha256.h"

/* The SH_V<i>_* versions come from roms/manifest.json at configure time
 * (tools/native_flags.py identity()). */

static const ShVersion versions[] = {
    {SH_V0_ID, SH_V0_NAME, SH_V0_SOURCE, SH_V0_PRG, SH_V0_HEADER, SH_V0_PATCH},
#if SH_VERSION_COUNT > 1
    {SH_V1_ID, SH_V1_NAME, SH_V1_SOURCE, SH_V1_PRG, SH_V1_HEADER, SH_V1_PATCH},
#endif
#if SH_VERSION_COUNT > 2
    {SH_V2_ID, SH_V2_NAME, SH_V2_SOURCE, SH_V2_PRG, SH_V2_HEADER, SH_V2_PATCH},
#endif
#if SH_VERSION_COUNT > 3
    {SH_V3_ID, SH_V3_NAME, SH_V3_SOURCE, SH_V3_PRG, SH_V3_HEADER, SH_V3_PATCH},
#endif
};
_Static_assert(SH_VERSION_COUNT == sizeof(versions) / sizeof(versions[0]) && SH_VERSION_COUNT <= SH_MAX_VERSIONS,
               "roms/manifest.json lists more versions than cartridge.c reads");

int sh_version_count(void) { return SH_VERSION_COUNT; }
const ShVersion *sh_version(int index) { return index >= 0 && index < SH_VERSION_COUNT ? &versions[index] : NULL; }

void sh_version_file(const ShVersion *version, const char *path, char *out, size_t n) {
    const char *slash = strrchr(path, '/'), *back = strrchr(path, '\\'), *dot = strrchr(path, '.');
    if (back > slash) slash = back;
    if (!version || version == &versions[0] || !dot || (slash && dot < slash)) { snprintf(out, n, "%s", path); return; }
    snprintf(out, n, "%.*s-%s%s", (int)(dot - path), path, version->id, dot);
}

void sh_hex(const uint8_t *bytes, size_t n, char *out) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = digits[bytes[i] >> 4];
        out[i * 2 + 1] = digits[bytes[i] & 15];
    }
    out[n * 2] = 0;
}

static int matches(const uint8_t *bytes, size_t n, const char *expected) {
    uint8_t hash[32];
    char text[65];
    rmod_sha256_compute(bytes, n, hash);
    sh_hex(hash, 32, text);
    return strcmp(text, expected) == 0;
}

const ShVersion *sh_version_of_patched(const uint8_t *prg) {
    for (int v = 0; v < SH_VERSION_COUNT; v++)
        if (matches(prg, SH_PRG_BYTES, versions[v].patched_prg)) return &versions[v];
    return NULL;
}

static void runtime_header(const ShVersion *version, uint8_t header[16]) {
    const char *hex = version->header;
    for (int i = 0; i < 16; i++) {
        unsigned value = 0;
        sscanf(hex + i * 2, "%2x", &value);
        header[i] = (uint8_t)value;
    }
}

int sh_apply_ips(uint8_t *image, size_t image_len, const uint8_t *patch, size_t patch_len, char *error, size_t error_len) {
    size_t pos = 5;
#define FAIL(msg) do { snprintf(error, error_len, "%s", msg); return 0; } while (0)
#define NUMBER(size, out) do { \
        if (pos + (size) > patch_len) FAIL("Truncated IPS record."); \
        size_t v_ = 0; for (int k_ = 0; k_ < (size); k_++) v_ = v_ * 256 + patch[pos++]; \
        (out) = v_; } while (0)
    if (patch_len < 5 || memcmp(patch, "PATCH", 5)) FAIL("Invalid IPS signature.");
    for (;;) {
        size_t offset, count, length, fill;
        NUMBER(3, offset);
        if (offset == 0x454f46) break;
        NUMBER(2, count);
        if (count) length = count; else NUMBER(2, length);
        /* The supported patch only replaces bytes within the normalized PRG. */
        if (!length || offset < 16 || offset + length > image_len) FAIL("IPS write outside PRG.");
        if (count) {
            if (pos + count > patch_len) FAIL("Truncated IPS data.");
            memcpy(image + offset, patch + pos, count);
            pos += count;
        } else {
            NUMBER(1, fill);
            memset(image + offset, (int)fill, length);
        }
    }
    if (pos != patch_len) FAIL("Unsupported IPS trailer.");
    return 1;
#undef NUMBER
#undef FAIL
}

/* Finds the PRG under any header (16-byte iNES, 528 with a trainer, or
 * none) and which version it is, untranslated (kind 1) or translated (2). */
static int identify(const uint8_t *rom, size_t rom_len, size_t *offset, const ShVersion **version) {
    static const size_t offsets[] = {16, 528, 0};
    uint8_t hash[32];
    char text[65];
    for (int i = 0; i < 3; i++) {
        if (offsets[i] + SH_PRG_BYTES > rom_len) continue;
        rmod_sha256_compute(rom + offsets[i], SH_PRG_BYTES, hash);
        sh_hex(hash, 32, text);
        for (int v = 0; v < SH_VERSION_COUNT; v++) {
            int kind = !strcmp(text, versions[v].source_prg) ? 1 : !strcmp(text, versions[v].patched_prg) ? 2 : 0;
            if (kind) { *offset = offsets[i]; *version = &versions[v]; return kind; }
        }
    }
    return 0;
}

int sh_rom_kind(const uint8_t *rom, size_t rom_len) {
    size_t offset;
    const ShVersion *version;
    return identify(rom, rom_len, &offset, &version);
}

int sh_source_matches(const uint8_t *rom, size_t rom_len) { return sh_rom_kind(rom, rom_len) != 0; }

int sh_patch_matches(const uint8_t *ips, size_t ips_len) {
    uint8_t hash[32];
    char text[65];
    rmod_sha256_compute(ips, ips_len, hash);
    sh_hex(hash, 32, text);
    for (int v = 0; v < SH_VERSION_COUNT; v++)
        if (!strcmp(text, versions[v].patch)) return 1;
    return 0;
}

int sh_prepare(const uint8_t *rom, size_t rom_len, const uint8_t *ips, size_t ips_len, ShCartridge *out) {
    /* Hash plausible payloads even when a header lies about its size or trainer. */
    size_t offset = 0;
    const ShVersion *version = NULL;
    out->log[0] = out->error[0] = 0;
    out->version = NULL;
    out->prepatched = 0;
    int kind = identify(rom, rom_len, &offset, &version);
    if (!kind) {
        snprintf(out->error, sizeof(out->error),
            "Unsupported ROM. Choose Sweet Home (Japan): the original cartridge dump or its mapper 2 conversion, untranslated or with a supported English translation applied.");
        return 0;
    }
    char claimed[33] = "headerless";
    if (offset) sh_hex(rom, 16, claimed);
    runtime_header(version, out->image);
    memcpy(out->image + 16, rom + offset, SH_PRG_BYTES);
    snprintf(out->log, sizeof(out->log), "Version %s (%s)%s. PRG offset %u. Header %s -> %s. Byte 8 declares one 8 KiB PRG RAM unit.",
        version->id, version->name, kind == 2 ? ", already translated: the IPS is not used" : "",
        (unsigned)offset, claimed, version->header);
    if (kind == 2) {   /* identify() matched the patched PRG hash */
        out->version = version;
        out->prepatched = 1;
        return 1;
    }
    if (!ips || !ips_len) {
        snprintf(out->error, sizeof(out->error),
            "This ROM is not translated yet. Choose an English patch too: SH100.IPS from Gaijin Productions' Patch 1.00, or the .ips of JMN and TheSiege's translation 2.0.");
        return 0;
    }
    /* The same dump with the translation this IPS makes (identify() found
     * the first version of the dump). */
    const ShVersion *chosen = NULL;
    uint8_t hash[32];
    char text[65];
    rmod_sha256_compute(ips, ips_len, hash);
    sh_hex(hash, 32, text);
    for (int v = 0; v < SH_VERSION_COUNT && !chosen; v++)
        if (!strcmp(versions[v].source_prg, version->source_prg) && !strcmp(versions[v].patch, text)) chosen = &versions[v];
    if (!chosen) {
        snprintf(out->error, sizeof(out->error),
            "Unsupported IPS. Choose SH100.IPS from Gaijin Productions' Patch 1.00, or the .ips of JMN and TheSiege's translation 2.0.");
        return 0;
    }
    if (chosen != version) {
        version = chosen;
        runtime_header(version, out->image);
        snprintf(out->log, sizeof(out->log), "Version %s (%s). PRG offset %u. Header %s -> %s. Byte 8 declares one 8 KiB PRG RAM unit.",
            version->id, version->name, (unsigned)offset, claimed, version->header);
    }
    if (!sh_apply_ips(out->image, SH_IMAGE_BYTES, ips, ips_len, out->error, sizeof(out->error))) return 0;
    if (!matches(out->image + 16, SH_PRG_BYTES, version->patched_prg)) {
        snprintf(out->error, sizeof(out->error), "Patched PRG mismatch. Restore the matching patch and build manifest.");
        return 0;
    }
    out->version = version;
    return 1;
}
