/* Battery saves and save-state files for the native build.
 *
 * Everything lives under one data directory: %LOCALAPPDATA%\SweetHomeRecomp
 * by default, never beside the user's ROM or the install. Every write is
 * atomic (recomp-persistence-core): an interrupted write leaves the previous
 * file, never a partial one.
 *
 * A save-state file is a fixed header followed by the machine state:
 *   "SHSTATE\0"            8 bytes  magic
 *   format version         4 bytes  little endian, SH_STATE_FORMAT
 *   core id               64 bytes  SH_CORE_ID, zero padded
 *   patched PRG SHA-256   64 bytes  hex
 *   payload length         8 bytes  little endian
 *   payload SHA-256       32 bytes
 *   payload                         sh_machine_save output
 * States are refused, never migrated silently, when any field differs. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SH_STATE_FORMAT 1u
/* Bump the suffix when hooks change what the machine state contains. */
#define SH_CORE_ID "nesrecomp-" SH_NESRECOMP_REV "/sh-machine-2"   /* 2: direct shortcuts (Phase 5) */

/* Resolves and creates the data directory. override may be NULL. */
int sh_data_dir(const char *override, char *out, size_t out_len, char *error, size_t error_len);
/* <data>/battery/<patched PRG hash prefix>.sav and <data>/states/<name>.state */
void sh_battery_path(const char *data_dir, char *out, size_t out_len);
void sh_state_path(const char *data_dir, const char *name, char *out, size_t out_len);

/* Returns 1 and fills out when a battery file exists, 0 when none exists,
 * -1 with error set when it exists but cannot be used. */
int sh_battery_load(const char *path, uint8_t out[8192], char *error, size_t error_len);
int sh_battery_store(const char *path, const uint8_t data[8192], char *error, size_t error_len);

int sh_state_write(const char *path, const uint8_t *payload, size_t len, char *error, size_t error_len);
/* Validates the whole file. On success *payload is malloc'd; caller frees. */
int sh_state_read(const char *path, uint8_t **payload, size_t *len, char *error, size_t error_len);
