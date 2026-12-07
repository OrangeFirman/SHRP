/* Native core tests (Phase 1). Ports the native-relevant checks of
 * the removed browser core test and adds the file formats that only the native build has.
 *
 *   sweet-home-test.exe --rom <file.nes> --ips <SH100.IPS> --data-dir <scratch folder>
 *       [--foreign-state <states/test.state written by another build>]
 *       [--golden tests/fixtures/frames.json]   pictures recorded on the opening route
 *       [--update-golden]   record this version's file instead (the frames listed in --golden)
 *       [--miss-log <file>]   ROM addresses the interpreter ran, as seeds (docs/versions.md)
 *
 * Another version than the first reads its own golden file, frames-<id>.json
 * (sh_version_file): its timing differs (docs/versions.md).
 *
 * Shortcuts, prompts, menus and the wide layout have their own suites
 * (actions_test.c, frontend_test.c, layout_test.c). The golden frames were
 * recorded on the browser core, which matched this one frame for frame until
 * it was removed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cartridge.h"
#include "machine.h"
#include "persist.h"
#include "recomp_mod/sha256.h"

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* JMN and TheSiege's translation reaches the idle field at frame 5720 on this
 * route; from there its Confirm presses would open and close the field's
 * menus in another rhythm, so they stop, and so does the Back that closes
 * them (the other versions are unchanged). */
static int route_siege(void) {
    const ShVersion *v = sh_machine_version();
    return v && strstr(v->id, "-siege") != NULL;
}
/* the scripted opening route (originally tests/fixtures/opening.mjs) */
static unsigned opening(unsigned f) {
    if (f >= 360 && f < 373) return 16;
    if (f >= 540 && f < 550) return 1;
    if (f >= 575 && f <= 6500 && f % 36 < 7 && !(f >= 5720 && route_siege())) return 128;
    if (f > 6500 && f < 6507 && !route_siege()) return 64;
    if (f >= 6600 && f < 6640) return 8;
    if (f >= 6680 && f < 6710) return 2;
    if (f >= 6740 && f < 6746) return 128;
    if (f >= 6800 && f < 6806) return 4;
    return 0;
}

static long peak;
static unsigned long long samples;
static void frame(unsigned buttons) {
    const int16_t *pcm;
    sh_machine_frame(buttons);
    size_t n = sh_machine_audio(&pcm);
    for (size_t i = 0; i < n; i++) { long v = labs((long)pcm[i]); if (v > peak) peak = v; }
    samples += n;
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

static int write_file(const char *path, const uint8_t *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, len, f) == len;
    return fclose(f) == 0 && ok;
}

static void digest(const char *path, uint8_t out[32]) {
    size_t len;
    uint8_t *data = read_file(path, &len);
    memset(out, 0, 32);
    if (data) rmod_sha256_compute(data, len, out);
    free(data);
}

/* Write a copy of a state file with one byte changed and expect a refusal. */
static void expect_refused(const char *good, const char *bad, size_t offset, int truncate, const char *expect) {
    size_t len;
    uint8_t *data = read_file(good, &len), *payload;
    size_t payload_len;
    char error[512] = "";
    if (!data) { CHECK(0, "cannot read %s", good); return; }
    if (truncate) len = offset; else data[offset] ^= 0x5a;
    write_file(bad, data, len);
    free(data);
    int ok = sh_state_read(bad, &payload, &payload_len, error, sizeof(error));
    CHECK(!ok, "tampered state at %u was accepted", (unsigned)offset);
    CHECK(strstr(error, expect) != NULL, "refusal at %u said \"%s\", expected \"%s\"", (unsigned)offset, error, expect);
    if (ok) free(payload);
}

int main(int argc, char **argv) {
    const char *golden_path = NULL;
    const char *rom_path = NULL, *ips_path = NULL, *data_override = NULL, *foreign = NULL, *miss_path = NULL;
    int update_golden = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--update-golden")) { update_golden = 1; continue; }
        if (i + 1 >= argc) break;
        if (!strcmp(argv[i], "--rom")) rom_path = argv[++i];
        else if (!strcmp(argv[i], "--foreign-state")) foreign = argv[++i];
        else if (!strcmp(argv[i], "--ips")) ips_path = argv[++i];
        else if (!strcmp(argv[i], "--data-dir")) data_override = argv[++i];
        else if (!strcmp(argv[i], "--golden")) golden_path = argv[++i];
        else if (!strcmp(argv[i], "--miss-log")) miss_path = argv[++i];
    }
    if (!rom_path || !ips_path || !data_override) {
        fprintf(stderr, "usage: sweet-home-test --rom <file.nes> --ips <SH100.IPS> --data-dir <scratch folder>\n");
        return 2;
    }
    uint8_t rom_before[32], ips_before[32], rom_after[32], ips_after[32];
    digest(rom_path, rom_before);
    digest(ips_path, ips_before);
    size_t rom_len, ips_len;
    uint8_t *rom = read_file(rom_path, &rom_len), *ips = read_file(ips_path, &ips_len);
    static ShCartridge cart, other;
    char error[512], data_dir[1024], path[1024], bad[1024];
    if (!rom || !ips || !sh_prepare(rom, rom_len, ips, ips_len, &cart)) {
        fprintf(stderr, "Cannot prepare the cartridge: %s\n", cart.error);
        return 1;
    }
    /* Golden frames: {"frame": "sha256 of the RGBA picture", ...}. They were
     * recorded on the WebAssembly core, which matched the native one on every
     * frame until the browser build was removed (docs/native-build.md).
     * Another version's file was recorded on this core (docs/versions.md). */
    unsigned golden_frame[64];
    char golden_hash[64][65];
    int golden_count = 0, golden_matched = 0;
    char golden_file[1024] = "";
    if (golden_path) {
        size_t n;
        /* --update-golden takes the frame list from the first version's file. */
        sh_version_file(cart.version, golden_path, golden_file, sizeof(golden_file));
        const char *source = update_golden ? golden_path : golden_file;
        char *json = (char *)read_file(source, &n);
        if (!json) { fprintf(stderr, "Cannot read %s\n", source); return 2; }
        json = realloc(json, n + 1); json[n] = 0;
        for (char *q = json; golden_count < 64 && (q = strchr(q, '"')); ) {
            unsigned f; char h[65];
            if (sscanf(q, "\"%u\": \"%64[0-9a-f]\"", &f, h) == 2) { golden_frame[golden_count] = f; strcpy(golden_hash[golden_count++], h); q = strchr(q + 1, ','); if (!q) break; }
            else q++;
        }
        free(json);
    }

    /* Source identity: headerless and trainer-sized prefixes are accepted. */
    {
        uint8_t *variant = malloc(SH_PRG_BYTES + 528);
        memset(variant, 0xff, 512);
        memcpy(variant + 512, rom, 16);
        memcpy(variant + 528, rom + 16, SH_PRG_BYTES);
        CHECK(sh_prepare(variant, SH_PRG_BYTES + 528, ips, ips_len, &other), "trainer-prefixed dump refused: %s", other.error);
        CHECK(!memcmp(other.image, cart.image, SH_IMAGE_BYTES), "trainer-prefixed dump patched differently");
        CHECK(sh_prepare(rom + 16, SH_PRG_BYTES, ips, ips_len, &other), "headerless dump refused: %s", other.error);
        CHECK(!memcmp(other.image, cart.image, SH_IMAGE_BYTES), "headerless dump patched differently");
        CHECK(strstr(other.log, "headerless") != NULL, "headerless log: %s", other.log);
        variant[528 + 100] ^= 1;
        CHECK(!sh_prepare(variant, SH_PRG_BYTES + 528, ips, ips_len, &other) &&
              strstr(other.error, "Unsupported ROM"), "altered PRG accepted");
        free(variant);
        uint8_t ips_fixture[] = {'P','A','T','C','H',0,0,0x10,0,0,0,3,0xaa,'E','O','F'};
        uint8_t image[20] = {0};
        CHECK(sh_apply_ips(image, 20, ips_fixture, sizeof(ips_fixture), error, sizeof(error)) &&
              image[16] == 0xaa && image[18] == 0xaa && image[19] == 0, "IPS repeated-byte record");
        CHECK(!sh_apply_ips(image, 20, ips_fixture, 13, error, sizeof(error)) && strstr(error, "Truncated"),
              "truncated IPS accepted");
        /* A ROM that already carries the patch needs no IPS, under any
         * header, and an untranslated one asks for it. */
        CHECK(cart.version && !cart.prepatched && sh_rom_kind(rom, rom_len) == 1, "untranslated dump identified");
        CHECK(sh_prepare(cart.image, SH_IMAGE_BYTES, NULL, 0, &other) && other.prepatched && other.version == cart.version &&
              !memcmp(other.image, cart.image, SH_IMAGE_BYTES), "translated ROM without IPS refused: %s", other.error);
        CHECK(sh_prepare(cart.image + 16, SH_PRG_BYTES, ips, ips_len, &other) && other.prepatched &&
              !memcmp(other.image, cart.image, SH_IMAGE_BYTES), "headerless translated ROM with an IPS: %s", other.error);
        CHECK(sh_rom_kind(cart.image, SH_IMAGE_BYTES) == 2, "translated ROM identified");
        CHECK(!sh_prepare(rom, rom_len, NULL, 0, &other) && strstr(other.error, "not translated"),
              "untranslated ROM without IPS: %s", other.error);
        printf("Version: %s, %s.\n", cart.version->id, cart.version->name);
    }
    free(rom);
    free(ips);

    CHECK(sh_data_dir(data_override, data_dir, sizeof(data_dir), error, sizeof(error)), "data dir: %s", error);
    CHECK(sh_machine_boot(cart.image, sizeof(cart.image), NULL, 0, error, sizeof(error)), "boot: %s", error);
    /* --miss-log: the ROM instructions the interpreter ran, as generator seeds
     * (`4k:BB:AAAA count`, game.toml cycle_seed_file). */
    if (miss_path) sh_machine_miss_start();
    {
        uint8_t wrong[SH_IMAGE_BYTES];
        memcpy(wrong, cart.image, sizeof(wrong));
        wrong[20] ^= 1;
        /* A refused image must not disturb the machine already running. */
        CHECK(!sh_machine_boot(wrong, sizeof(wrong), NULL, 0, error, sizeof(error)), "altered patched PRG booted");
    }

    /* Opening route to the first controllable room and the command menu. */
    uint8_t *checkpoint = NULL, *menu = NULL;
    size_t checkpoint_len = 0, menu_len = 0;
    uint64_t after[110], checkpoint_hash = 0;
    for (unsigned f = 1; f <= 6830; f++) {
        frame(opening(f));
        for (int g = 0; g < golden_count; g++)
            if (golden_frame[g] == f) {
                uint8_t h[32]; char hex[65];
                rmod_sha256_compute(sh_machine_rgba(), 256 * 240 * 4, h);
                sh_hex(h, 32, hex);
                if (update_golden) strcpy(golden_hash[g], hex);
                CHECK(!strcmp(hex, golden_hash[g]), "golden frame %u", f);
                golden_matched += !strcmp(hex, golden_hash[g]);
            }
        const uint8_t *ram = sh_machine_ram();
        if (f == 6590) CHECK(ram[0x46d] == 88 && ram[0x4be] == 120, "foyer start (%u,%u)", ram[0x46d], ram[0x4be]);
        if (f == 6650) CHECK(ram[0x46d] == 88 && ram[0x4be] == 104, "after north (%u,%u)", ram[0x46d], ram[0x4be]);
        if (f == 6720) {
            CHECK(ram[0x46d] == 72 && ram[0x4be] == 104, "after west (%u,%u)", ram[0x46d], ram[0x4be]);
            CHECK(sh_machine_save(&checkpoint, &checkpoint_len, error, sizeof(error)), "save: %s", error);
            checkpoint_hash = sh_machine_memory_hash();
        }
        if (f == 6775) CHECK(ram[0x89] == 0, "command row at 6775 is %u", ram[0x89]);
        if (f == 6830) CHECK(ram[0x89] == 1, "command row at 6830 is %u", ram[0x89]);
        if (f > 6720) after[f - 6721] = sh_machine_memory_hash();
    }
    /* Read before the second boot: upstream keeps counting native cycles
     * across power-on while the cycle counter restarts. */
    double share = sh_machine_compiled_share();
    CHECK(share > 0.99, "compiled share %f", share);
    CHECK(peak > 1000 && samples > 5000000, "audio peak %ld, samples %llu", peak, samples);
    CHECK(sh_machine_save(&menu, &menu_len, error, sizeof(error)), "menu save: %s", error);

    /* Deterministic restore, and a truncated state changes nothing. */
    uint64_t before = sh_machine_memory_hash();
    CHECK(!sh_machine_restore(checkpoint, 64, error, sizeof(error)), "truncated state accepted");
    CHECK(sh_machine_memory_hash() == before, "a refused restore changed the machine");
    CHECK(sh_machine_restore(checkpoint, checkpoint_len, error, sizeof(error)), "restore: %s", error);
    CHECK(sh_machine_memory_hash() == checkpoint_hash, "restored hash differs from the saved frame");
    int replay_ok = 1;
    for (unsigned f = 6721; f <= 6830; f++) {
        frame(opening(f));
        if (sh_machine_memory_hash() != after[f - 6721]) replay_ok = 0;
    }
    CHECK(replay_ok, "replay after restore diverged");

    /* A state file written by another compiler's build at the same frame. */
    if (foreign) {
        uint8_t *payload;
        size_t len;
        CHECK(sh_state_read(foreign, &payload, &len, error, sizeof(error)), "foreign state: %s", error);
        if (len) {
            CHECK(sh_machine_restore(payload, len, error, sizeof(error)), "foreign restore: %s", error);
            CHECK(sh_machine_memory_hash() == checkpoint_hash, "foreign state restored to a different machine");
            free(payload);
        }
    }

    /* Save-state files: round trip, then every kind of mismatch is refused. */
    sh_state_path(data_dir, "test", path, sizeof(path));
    sh_state_path(data_dir, "tampered", bad, sizeof(bad));
    CHECK(sh_state_write(path, checkpoint, checkpoint_len, error, sizeof(error)), "state write: %s", error);
    {
        uint8_t *payload;
        size_t len;
        CHECK(sh_state_read(path, &payload, &len, error, sizeof(error)), "state read: %s", error);
        CHECK(len == checkpoint_len && !memcmp(payload, checkpoint, len), "state file round trip changed the payload");
        CHECK(sh_machine_restore(payload, len, error, sizeof(error)) && sh_machine_memory_hash() == checkpoint_hash,
              "restoring from the file");
        free(payload);
        expect_refused(path, bad, 0, 0, "not a Sweet Home save state");
        expect_refused(path, bad, 8, 0, "file format version");
        expect_refused(path, bad, 20, 0, "different build of the game core");
        expect_refused(path, bad, 80, 0, "another version of the game");
        expect_refused(path, bad, 200 + 1000, 0, "damaged");
        expect_refused(path, bad, 200 + 1000, 1, "incomplete");
        expect_refused(path, bad, 40, 1, "not a Sweet Home save state");
        sh_state_path(data_dir, "missing", bad, sizeof(bad));
        remove(bad);
        CHECK(!sh_state_read(bad, &payload, &len, error, sizeof(error)) && strstr(error, "empty"), "missing slot: %s", error);
    }

    /* Battery: save in the game, store the file, boot again from it. */
    CHECK(sh_machine_restore(menu, menu_len, error, sizeof(error)), "menu restore: %s", error);
    for (unsigned f = 1; f <= 500; f++) {
        int down = (f >= 10 && f < 14) || (f >= 40 && f < 44) || (f >= 70 && f < 74) || (f >= 100 && f < 104);
        int confirm = (f >= 145 && f < 149) || (f >= 250 && f < 254);
        frame(down ? 4 : confirm ? 128 : 0);
    }
    uint8_t battery[8192], loaded[8192], exported[8192];
    int nonzero = 0;
    CHECK(sh_machine_battery(battery), "battery export");
    for (int i = 0; i < 8192; i++) nonzero |= battery[i];
    CHECK(nonzero, "the in-game save left battery RAM empty");
    sh_battery_path(data_dir, path, sizeof(path));
    remove(path);
    CHECK(sh_battery_load(path, loaded, error, sizeof(error)) == 0, "missing battery file not reported as absent");
    CHECK(sh_battery_store(path, battery, error, sizeof(error)), "battery store: %s", error);
    CHECK(sh_battery_load(path, loaded, error, sizeof(error)) == 1 && !memcmp(loaded, battery, 8192), "battery file round trip");
    CHECK(sh_machine_boot(cart.image, sizeof(cart.image), loaded, 8192, error, sizeof(error)), "boot with battery: %s", error);
    CHECK(sh_machine_battery(exported) && !memcmp(exported, battery, 8192), "battery bytes changed at boot");
    for (unsigned f = 1; f <= 500; f++) frame(f >= 360 && f < 373 ? 16 : 0);
    {
        const uint8_t *ram = sh_machine_ram();
        CHECK(ram[0x46d] == 72 && ram[0x4be] == 104, "new machine did not load the in-game save (%u,%u)", ram[0x46d], ram[0x4be]);
    }
    sh_state_path(data_dir, "short-battery", bad, sizeof(bad));
    write_file(bad, battery, 100);
    CHECK(sh_battery_load(bad, loaded, error, sizeof(error)) == -1 && strstr(error, "expected 8192"), "short battery: %s", error);

    digest(rom_path, rom_after);
    digest(ips_path, ips_after);
    CHECK(!memcmp(rom_before, rom_after, 32) && !memcmp(ips_before, ips_after, 32), "source files changed during the run");
    free(checkpoint);
    free(menu);
    if (golden_count && update_golden) {
        FILE *gf = fopen(golden_file, "wb");
        for (int g = 0; gf && g < golden_count; g++)
            fprintf(gf, "%s  \"%u\": \"%s\"%s", g ? "" : "{\n", golden_frame[g], golden_hash[g], g + 1 < golden_count ? ",\n" : "\n}\n");
        CHECK(gf && !fclose(gf), "cannot write %s", golden_file);
        printf("Wrote %d golden frames to %s\n", golden_count, golden_file);
    } else if (golden_count) printf("Golden frames: %d of %d match (%s).\n", golden_matched, golden_count, golden_file);
    if (miss_path) {
        int n = sh_machine_miss_write(miss_path);
        CHECK(n >= 0, "cannot write %s", miss_path);
        printf("Interpreted ROM addresses: %d (%s).\n", n, miss_path);
    }
    printf("%d of %d checks passed. Audio peak %ld over %llu samples. Compiled share %.6f.\n",
           checks - failures, checks, peak, samples, share);
    return failures ? 1 : 0;
}
