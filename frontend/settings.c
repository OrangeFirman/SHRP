/* settings.ini in the data folder: "key=value" lines, written atomically.
 * Unknown keys are ignored. Out-of-range values and conflicting bindings are
 * reset to defaults, and the caller shows the message. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fe_internal.h"
#include "utf8_path.h"
#include "recomp_persistence/atomic_file.h"

#define FIELD(name, lo, hi, def) {#name, offsetof(FeSettings, name), lo, hi, def}
const FeSettingField fe_setting_fields[] = {
    FIELD(fullscreen, 0, 1, 0), FIELD(integer_scale, 0, 1, 1), FIELD(tv_aspect, 0, 1, 0),
    FIELD(steady_sprites, 0, 1, 1), FIELD(volume, 0, 10, 7), FIELD(mute, 0, 1, 0),
    FIELD(labels, 0, 3, 0), FIELD(fast_text, 0, 1, 0), FIELD(focus_pause, 0, 1, 1),
    FIELD(room_hints, 0, 1, 1), FIELD(prompts, 0, 1, 1), FIELD(ui_large, 0, 1, 0),
    FIELD(ff_toggle, 0, 1, 0), FIELD(ff_speed, 0, 3, 2),
    FIELD(display_mode, 0, 1, 0), FIELD(safe_full, 0, 1, 0), FIELD(party_panels, 0, 1, 1), FIELD(tool_icons, 0, 1, 1),
    FIELD(side_fill, 0, 1, 0), FIELD(control_hints, 0, 1, 1), FIELD(ui_sounds, 0, 1, 1),
    FIELD(map_panel, 0, 1, 0),
};
const int fe_setting_field_count = (int)(sizeof(fe_setting_fields) / sizeof(fe_setting_fields[0]));

int *fe_setting_ptr(FeSettings *s, const char *key) {
    for (int i = 0; i < fe_setting_field_count; i++)
        if (!strcmp(fe_setting_fields[i].key, key)) return (int *)((char *)s + fe_setting_fields[i].offset);
    return NULL;
}

void fe_settings_default(FeSettings *s) {
    memset(s, 0, sizeof(*s));
    for (int i = 0; i < fe_setting_field_count; i++)
        *(int *)((char *)s + fe_setting_fields[i].offset) = fe_setting_fields[i].fallback;
    fe_default_bindings(s->bind);
}

int fe_settings_load(const char *path, FeSettings *s, char *message, size_t message_len) {
    fe_settings_default(s);
    message[0] = 0;
    FILE *f = sh_fopen(path, "rb");
    if (!f) return 0;
    char line[256];
    int bad = 0;
    uint8_t seen_key[ACT_COUNT] = {0}, seen_pad[ACT_COUNT] = {0};
    long bindings_version = 1;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '='), *end;
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        char *value = eq + 1;
        value[strcspn(value, "\r\n")] = 0;
        if (!strcmp(line, "version")) continue;
        if (!strcmp(line, "bindings")) { bindings_version = strtol(value, NULL, 10); continue; }
        if (!strncmp(line, "key.", 4) || !strncmp(line, "pad.", 4)) {
            int a = 0;
            while (a < ACT_COUNT && strcmp(fe_actions[a].id, line + 4)) a++;
            if (a == ACT_COUNT) continue;
            if (line[0] == 'k') {
                long k0 = strtol(value, &end, 10), k1 = 0;
                if (*end == ',') k1 = strtol(end + 1, &end, 10);
                if (*end || k0 < 0 || k0 > 511 || k1 < 0 || k1 > 511) { bad = 1; continue; }
                seen_key[a] = 1;
                s->bind[a].key[0] = (int16_t)k0;
                s->bind[a].key[1] = (int16_t)k1;
            } else {
                long p = strtol(value, &end, 10);
                if (*end || p < -1 || p >= FE_PAD_COUNT) { bad = 1; continue; }
                seen_pad[a] = 1;
                s->bind[a].pad = (int16_t)p;
            }
            continue;
        }
        int *field = fe_setting_ptr(s, line);
        if (!field) continue;
        long v = strtol(value, &end, 10);
        for (int i = 0; i < fe_setting_field_count; i++) {
            const FeSettingField *d = &fe_setting_fields[i];
            if (strcmp(d->key, line)) continue;
            if (*end || !*value || v < d->min || v > d->max) bad = 1;
            else *field = (int)v;
        }
    }
    fclose(f);
    /* Version 1 defaults upgrade to the current ones; a player's own choices
     * stay, and an upgraded default yields where they took its input. */
    if (bindings_version < FE_BINDINGS_VERSION) {
        FeBinding fresh[ACT_COUNT];
        fe_default_bindings(fresh);
        for (int a = 0; a < ACT_COUNT; a++) {
            const FeBinding *old = &fe_defaults_v1[a];
            if (seen_key[a] && s->bind[a].key[0] == old->key[0] && s->bind[a].key[1] == old->key[1]) {
                s->bind[a].key[0] = fresh[a].key[0]; s->bind[a].key[1] = fresh[a].key[1]; seen_key[a] = 0;
            }
            if (seen_pad[a] && s->bind[a].pad == old->pad) { s->bind[a].pad = fresh[a].pad; seen_pad[a] = 0; }
        }
    }
    /* An action this file predates keeps its defaults only where they are free. */
    for (int a = 0; a < ACT_COUNT; a++) {
        if (!seen_pad[a] && fe_binding_owner(s->bind, 1, s->bind[a].pad, a) >= 0) s->bind[a].pad = -1;
        for (int k = 0; k < FE_KEYS; k++)
            if (!seen_key[a] && fe_binding_owner(s->bind, 0, s->bind[a].key[k], a) >= 0) s->bind[a].key[k] = 0;
        if (!s->bind[a].key[0]) { s->bind[a].key[0] = s->bind[a].key[1]; s->bind[a].key[1] = 0; }
    }
    if (!fe_bindings_valid(s->bind)) {
        fe_default_bindings(s->bind);
        snprintf(message, message_len, "Saved controls conflicted. Default controls are active.");
        return -1;
    }
    if (bad) {
        snprintf(message, message_len, "Some settings could not be read and were reset.");
        return -1;
    }
    return 1;
}

int fe_settings_save(const char *path, const FeSettings *s, char *error, size_t error_len) {
    char text[4096];
    int n = snprintf(text, sizeof(text), "# Sweet Home settings. Change them in the game's menu (Esc, or Start on a gamepad).\nversion=1\nbindings=%d\n",
                     FE_BINDINGS_VERSION);
    for (int i = 0; i < fe_setting_field_count; i++)
        n += snprintf(text + n, sizeof(text) - (size_t)n, "%s=%d\n", fe_setting_fields[i].key,
                      *(const int *)((const char *)s + fe_setting_fields[i].offset));
    for (int a = 0; a < ACT_COUNT; a++)
        n += snprintf(text + n, sizeof(text) - (size_t)n, "key.%s=%d,%d\npad.%s=%d\n", fe_actions[a].id,
                      s->bind[a].key[0], s->bind[a].key[1], fe_actions[a].id, s->bind[a].pad);
    if (recomp_atomic_file_store(path, text, (size_t)n) == 1) return 1;
    snprintf(error, error_len, "Settings could not be saved. Check disk space.");
    return 0;
}
