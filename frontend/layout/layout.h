/* The wide layout's scene table (AGENTS.md, "Wide UI layout").
 *
 * Each scene is recognised from named state in the symbol map. A classified
 * scene lists the runtime-drawn UI elements it shows and where each is
 * anchored. Anything unclassified keeps the original centred composition:
 * the playfield in the middle, no panels, never a half-moved state.
 *
 * Sweet Home draws all of its own UI (command lists, dialogue, Life, Items,
 * combat) through the playfield, as overlays that overwrite room tiles, so
 * none of it moves: those stay attached to the playfield and scale with it.
 * The elements here are the front end's own party panels. */
#pragma once
#include <stdint.h>

enum { SCENE_UNCLASSIFIED, SCENE_FIELD, SCENE_FIELD_WINDOW, SCENE_BATTLE, SCENE_COUNT };
enum { EL_LIFE, EL_TOOL, EL_HINTS, EL_COUNT };
/* Anchors: an edge of the safe area (centred 16:9, or the whole frame) and
 * the playfield's top, centre or bottom. */
enum { ANCHOR_LEFT_CENTER, ANCHOR_RIGHT_CENTER, ANCHOR_LEFT_TOP, ANCHOR_RIGHT_TOP, ANCHOR_LEFT_BOTTOM, ANCHOR_RIGHT_BOTTOM };

typedef struct {
    int element, anchor;
    int margin;      /* UI pixels from the anchor edge */
    int scale;       /* multiple of the UI scale */
} LayoutRule;

typedef struct {
    const char *id;
    const char *evidence;   /* where the classification was verified */
    int rule_count;
    LayoutRule rules[EL_COUNT];
} SceneLayout;

int fe_scene(const uint8_t *ram);
const SceneLayout *fe_scene_layout(int scene);
