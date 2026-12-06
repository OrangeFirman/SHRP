/* Scene table. Classification uses symbols/README.md: $51 game mode, $88
 * window mode, $C8 text active, $E7 automatic text. It follows the browser's
 * verified partyPanelAt() in the removed browser player, except game mode 7,
 * which has no native evidence yet and stays unclassified. */
#include "layout.h"

int fe_battle_intro_before(void);   /* frontend.c: a battle's opening, before the battle's picture */

static const SceneLayout scenes[SCENE_COUNT] = {
    [SCENE_UNCLASSIFIED] = {"unclassified", "title, narration, cutscenes and anything not listed", 0, {{0}}},
    [SCENE_FIELD] = {"field", "game mode 2; foyer and main hall captures", 4, {
        {EL_LIFE, ANCHOR_LEFT_TOP, 8, 1}, {EL_TOOL, ANCHOR_RIGHT_TOP, 8, 1}, {EL_MAP, ANCHOR_RIGHT_FOOT, 8, 1},
        {EL_HINTS, ANCHOR_LEFT_BOTTOM, 8, 1}}},
    [SCENE_FIELD_WINDOW] = {"field-window", "game mode 4 with a window or text waiting; command list, Look, Life", 4, {
        {EL_LIFE, ANCHOR_LEFT_TOP, 8, 1}, {EL_TOOL, ANCHOR_RIGHT_TOP, 8, 1}, {EL_MAP, ANCHOR_RIGHT_FOOT, 8, 1},
        {EL_HINTS, ANCHOR_LEFT_BOTTOM, 8, 1}}},
    /* The corridor widens across the frame (wide.c), so Life and Tool move
     * down beside the game's windows. The field shortcuts do nothing in a
     * battle, so their hints are not shown. */
    [SCENE_BATTLE] = {"battle", "game mode 10; attack, Tool, Pray, Call and Run turns", 2, {
        {EL_LIFE, ANCHOR_LEFT_WINDOWS, 8, 1}, {EL_TOOL, ANCHOR_RIGHT_WINDOWS, 8, 1}}},
};

int fe_scene(const uint8_t *r) {
    switch (r[0x51]) {
    case 2: return SCENE_FIELD;
    case 4: return r[0x88] || (r[0xc8] && !r[0xe7]) ? SCENE_FIELD_WINDOW : SCENE_UNCLASSIFIED;
    case 10: return fe_battle_intro_before() ? SCENE_FIELD : SCENE_BATTLE;   /* the opening still shows the field */
    default: return SCENE_UNCLASSIFIED;
    }
}

const SceneLayout *fe_scene_layout(int scene) {
    return &scenes[scene >= 0 && scene < SCENE_COUNT ? scene : SCENE_UNCLASSIFIED];
}
