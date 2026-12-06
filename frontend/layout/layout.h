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
 * The elements here are the front end's own panels: Life, Tool, the
 * control hints and the map (docs/map.md). */
#pragma once
#include <stdint.h>

enum { SCENE_UNCLASSIFIED, SCENE_FIELD, SCENE_FIELD_WINDOW, SCENE_BATTLE, SCENE_COUNT };
enum { EL_LIFE, EL_TOOL, EL_HINTS, EL_MAP, EL_BATTLE, EL_INVENTORY, EL_COUNT };   /* EL_BATTLE: the redesigned battle's centre window; EL_INVENTORY: the inventory panel */
/* Anchors: an edge of the safe area (centred 16:9, or the whole frame) and
 * the playfield's top, centre or bottom. ANCHOR_RIGHT_FOOT is the right edge
 * at the window's bottom, for the map under Tool. The WINDOWS anchors put a
 * panel's top level with the battle windows' top (BATTLE_WINDOWS_ROW), so the
 * panels sit beside them, under the widened corridor. */
enum { ANCHOR_LEFT_CENTER, ANCHOR_RIGHT_CENTER, ANCHOR_LEFT_TOP, ANCHOR_RIGHT_TOP, ANCHOR_LEFT_BOTTOM, ANCHOR_RIGHT_BOTTOM,
       ANCHOR_RIGHT_FOOT, ANCHOR_LEFT_WINDOWS, ANCHOR_RIGHT_WINDOWS };

/* The battle screen (game mode 10), in picture pixels: the corridor view
 * fills rows 32-143 between columns 32 and 223; the game's windows start at
 * row 144. Measured over attack, Tool, Pray, Call and Run turns (docs/wide.md). */
#define BATTLE_VIEW_TOP 32
#define BATTLE_VIEW_BOTTOM 144     /* exclusive */
#define BATTLE_VIEW_LEFT 32
#define BATTLE_VIEW_RIGHT 224      /* exclusive */
#define BATTLE_WINDOWS_ROW 144
#define BATTLE_VIEW_ROWS (BATTLE_VIEW_BOTTOM - BATTLE_VIEW_TOP)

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
