#include "persist.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "utf8_path.h"
#include "recomp_persistence/atomic_file.h"
#include "recomp_mod/sha256.h"
#include "machine.h"

#define HEADER_BYTES (8 + 4 + 64 + 64 + 8 + 32)
static const char magic[8] = {'S','H','S','T','A','T','E',0};

/* A state belongs to the version that booted: its patched PRG hash. */
static const char *state_prg(void) {
    const ShVersion *v = sh_machine_version();
    return v ? v->patched_prg : "0000000000000000000000000000000000000000000000000000000000000000";
}

static int ensure_dir(const char *path, char *error, size_t error_len) {
    if (sh_mkdir(path) == 0 || errno == EEXIST) return 1;
    snprintf(error, error_len, "Cannot create the folder %s.", path);
    return 0;
}

int sh_data_dir(const char *override, char *out, size_t out_len, char *error, size_t error_len) {
    if (override) snprintf(out, out_len, "%s", override);
    else {
        char base[1024];
        if (!sh_getenv("LOCALAPPDATA", base, sizeof(base)) || !*base) {
            snprintf(error, error_len, "LOCALAPPDATA is not set; cannot place saves."); return 0;
        }
        snprintf(out, out_len, "%s\\SweetHomeRecomp", base);
    }
    char sub[1024];
    if (!ensure_dir(out, error, error_len)) return 0;
    snprintf(sub, sizeof(sub), "%s/battery", out);
    if (!ensure_dir(sub, error, error_len)) return 0;
    snprintf(sub, sizeof(sub), "%s/states", out);
    return ensure_dir(sub, error, error_len);
}

void sh_battery_path(const char *data_dir, char *out, size_t out_len) {
    /* One battery save for every version (roms/manifest.json, saveId): the
     * first version's patched PRG hash, as the browser's storage key was. */
    snprintf(out, out_len, "%s/battery/%.16s.sav", data_dir, SH_SAVE_ID);
}

void sh_state_path(const char *data_dir, const char *name, char *out, size_t out_len) {
    snprintf(out, out_len, "%s/states/%s.state", data_dir, name);
}

static uint8_t *read_all(const char *path, size_t *len, int *missing) {
    FILE *f = sh_fopen(path, "rb");
    *len = 0;
    if (missing) *missing = !f && errno == ENOENT;
    if (!f) return NULL;
    uint8_t *data = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long size = ftell(f);
        if (size >= 0 && fseek(f, 0, SEEK_SET) == 0) {
            data = malloc(size ? (size_t)size : 1);
            if (data && fread(data, 1, (size_t)size, f) == (size_t)size) *len = (size_t)size;
            else { free(data); data = NULL; }
        }
    }
    fclose(f);
    return data;
}

int sh_battery_load(const char *path, uint8_t out[8192], char *error, size_t error_len) {
    size_t len;
    int missing;
    uint8_t *data = read_all(path, &len, &missing);
    if (!data) {
        if (missing) return 0;
        snprintf(error, error_len, "Cannot read the battery save %s.", path);
        return -1;
    }
    if (len != 8192) {
        free(data);
        snprintf(error, error_len, "The battery save %s is %u bytes; expected 8192. It was left untouched.", path, (unsigned)len);
        return -1;
    }
    memcpy(out, data, 8192);
    free(data);
    return 1;
}

int sh_battery_store(const char *path, const uint8_t data[8192], char *error, size_t error_len) {
    if (recomp_atomic_file_store(path, data, 8192) == 1) return 1;
    snprintf(error, error_len, "Could not write the battery save %s. Check free space and permissions.", path);
    return 0;
}

static void put_le(uint8_t *p, uint64_t v, int bytes) { for (int i = 0; i < bytes; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint64_t get_le(const uint8_t *p, int bytes) {
    uint64_t v = 0;
    for (int i = bytes - 1; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

int sh_state_write(const char *path, const uint8_t *payload, size_t len, char *error, size_t error_len) {
    uint8_t *file = malloc(HEADER_BYTES + len);
    if (!file) { snprintf(error, error_len, "Not enough memory for a save state."); return 0; }
    memset(file, 0, HEADER_BYTES);
    memcpy(file, magic, 8);
    put_le(file + 8, SH_STATE_FORMAT, 4);
    memcpy(file + 12, SH_CORE_ID, strlen(SH_CORE_ID) < 64 ? strlen(SH_CORE_ID) : 64);
    memcpy(file + 76, state_prg(), 64);
    put_le(file + 140, len, 8);
    rmod_sha256_compute(payload, len, file + 148);
    memcpy(file + HEADER_BYTES, payload, len);
    int ok = recomp_atomic_file_store(path, file, HEADER_BYTES + len) == 1;
    free(file);
    if (!ok) snprintf(error, error_len, "Could not write the save state %s. Check free space and permissions.", path);
    return ok;
}

int sh_state_read(const char *path, uint8_t **payload, size_t *len, char *error, size_t error_len) {
    size_t size;
    int missing;
    uint8_t *file = read_all(path, &size, &missing);
    *payload = NULL; *len = 0;
    if (!file) {
        snprintf(error, error_len, missing ? "That slot is empty." : "Cannot read this save state.");
        return 0;
    }
    char field[65] = {0};
    uint8_t hash[32];
    const char *problem = NULL;
    if (size < HEADER_BYTES || memcmp(file, magic, 8)) problem = "This file is not a Sweet Home save state.";
    else if (get_le(file + 8, 4) != SH_STATE_FORMAT) problem = "This state uses another file format version.";
    else {
        memcpy(field, file + 12, 64);
        if (strcmp(field, SH_CORE_ID)) problem = "Made by a different build of the game core.";
        else if (memcmp(file + 76, state_prg(), 64)) problem = "This state is from another version of the game.";
        else if (get_le(file + 140, 8) != size - HEADER_BYTES) problem = "This state is incomplete.";
        else {
            rmod_sha256_compute(file + HEADER_BYTES, size - HEADER_BYTES, hash);
            if (memcmp(hash, file + 148, 32)) problem = "This state is damaged.";
        }
    }
    if (problem) {
        free(file);
        snprintf(error, error_len, "%s", problem);
        return 0;
    }
    *len = size - HEADER_BYTES;
    *payload = malloc(*len ? *len : 1);
    if (!*payload) { free(file); snprintf(error, error_len, "Not enough memory for a save state."); return 0; }
    memcpy(*payload, file + HEADER_BYTES, *len);
    free(file);
    return 1;
}
