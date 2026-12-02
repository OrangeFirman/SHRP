#include "cartridge.h"
#include <stdio.h>
#include <string.h>
#include "recomp_mod/sha256.h"

/* SH_SOURCE_PRG_SHA256, SH_PATCH_SHA256, SH_PRG_SHA256 and SH_RUNTIME_HEADER
 * come from roms/manifest.json at configure time. */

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

static void runtime_header(uint8_t header[16]) {
    const char *hex = SH_RUNTIME_HEADER;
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

int sh_source_matches(const uint8_t *rom, size_t rom_len) {
    static const size_t offsets[] = {16, 528, 0};
    for (int i = 0; i < 3; i++)
        if (offsets[i] + SH_PRG_BYTES <= rom_len && matches(rom + offsets[i], SH_PRG_BYTES, SH_SOURCE_PRG_SHA256)) return 1;
    return 0;
}

int sh_patch_matches(const uint8_t *ips, size_t ips_len) { return matches(ips, ips_len, SH_PATCH_SHA256); }

int sh_prepare(const uint8_t *rom, size_t rom_len, const uint8_t *ips, size_t ips_len, ShCartridge *out) {
    /* Hash plausible payloads even when a header lies about its size or trainer. */
    static const size_t offsets[] = {16, 528, 0};
    int found = -1;
    out->log[0] = out->error[0] = 0;
    for (int i = 0; i < 3 && found < 0; i++) {
        if (offsets[i] + SH_PRG_BYTES > rom_len) continue;
        if (matches(rom + offsets[i], SH_PRG_BYTES, SH_SOURCE_PRG_SHA256)) found = i;
    }
    if (found < 0) {
        snprintf(out->error, sizeof(out->error),
            "Unsupported source PRG. Choose the original Japanese dump before applying the English patch.");
        return 0;
    }
    size_t offset = offsets[found];
    char claimed[33] = "headerless";
    if (offset) sh_hex(rom, 16, claimed);
    runtime_header(out->image);
    memcpy(out->image + 16, rom + offset, SH_PRG_BYTES);
    snprintf(out->log, sizeof(out->log), "PRG offset %u. Header %s -> %s. Byte 8 declares one 8 KiB PRG RAM unit.",
        (unsigned)offset, claimed, SH_RUNTIME_HEADER);
    if (!matches(ips, ips_len, SH_PATCH_SHA256)) {
        snprintf(out->error, sizeof(out->error),
            "Unsupported IPS. Extract SH100.IPS from Gaijin Productions' Patch 1.00.");
        return 0;
    }
    if (!sh_apply_ips(out->image, SH_IMAGE_BYTES, ips, ips_len, out->error, sizeof(out->error))) return 0;
    if (!matches(out->image + 16, SH_PRG_BYTES, SH_PRG_SHA256)) {
        snprintf(out->error, sizeof(out->error), "Patched PRG mismatch. Restore the matching patch and build manifest.");
        return 0;
    }
    return 1;
}
