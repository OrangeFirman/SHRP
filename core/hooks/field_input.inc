/* Field shortcuts as direct entries into the game's own commands, and fast
 * text. Addresses refer to the verified English PRG; the routines are mapped
 * in symbols/routines.md.
 *
 * A shortcut waits for the field input poll at $D069, the point where the
 * game itself tests Confirm and queues the command window. There, instead of
 * faking Confirm and the row choice, it writes the dispatcher state that
 * choosing the row would produce ($51=4, $52=2 "run", $53 row, $54 the
 * command's first step) and hides that frame's Confirm and Back from the
 * poll. The next frame runs the game's own command handler, which ends
 * through the common return $DD1C/$DD2B/$DD8E. No command window is drawn. */
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE /* The native host calls these directly. */
#endif
#include <stdlib.h>
#include "hw_internal.h"
#include "cyc_recomp.h"

enum { PARTY=1, ITEM, TEAM, LOOK, PARTY_PICK };
enum { REQUEST=1, ENTERED };
/* Notices for the front end: 1 no one to invite, 2 no one to switch to,
 * 4 shortcuts need the field. */
typedef struct {
    uint8_t action, stage, remaining, actor, fast_page, consume_confirm;
} FieldInput;
static FieldInput input;
static int fast_setting, input_notice;
#define RAM hw.ram
#define CART(addr) hw_cart.wram[(addr)-0x6000]
#define REQUEST_FRAMES 30   /* a request waits this long for the field's next input poll */

/* The target's row in the Party list: available characters other than the
 * active one, in ID order ($D978). Without a pick, the next ID after the
 * active one, wrapping. */
static int next_party_row(void) {
    unsigned active = CART(0x6179);
    int first = -1, row = 0;
    for (unsigned id = 0; id < 5; id++) {
        if (id == active || CART(0x6296 + id)) continue;
        if (first < 0) first = row;
        if (input.action == PARTY_PICK ? id == input.actor : id > active) return row;
        row++;
    }
    return input.action == PARTY_PICK ? -1 : first;
}

static int tile(int id, int high, int low) {
    return (RAM[high + id] << 4) | (RAM[low + id] >> 4);
}

/* Team only looks at the tile the leader faces ($EA09). Choose an adjacent
 * character that $DB63 could accept: same room and plane, present, in the
 * party, not already led by the leader, and within the three-person limit.
 * Prefer the current facing when two are adjacent. Returns the direction
 * (0 right, 1 left, 2 down, 3 up) or -1. */
static int invite_direction(void) {
    int active = CART(0x6179), best = -1;
    if (active >= 5 || CART(0x618f + active) || CART(0x616a + active) >= 2) return -1;
    for (int id = 4; id >= 0; id--) {
        if (id == active || !RAM[0x400 + id] || RAM[0x400 + id] >= 128 ||
            CART(0x618f + id) || CART(0x61fd + id) != RAM[0x4b] ||
            (CART(0x621b + id) ^ CART(0x621b + active)) == 3 ||
            CART(0x6296 + id)) continue;
        int leader = CART(0x616a + id) >= 128 ? CART(0x616f + id) : id;
        if (leader >= 5 || leader == active ||
            CART(0x616a + leader) + CART(0x616a + active) >= 2) continue;
        int dx = tile(id,0x451,0x46c) - tile(active,0x451,0x46c);
        int dy = tile(id,0x4a2,0x4bd) - tile(active,0x4a2,0x4bd);
        if (abs(dx) + abs(dy) != 1) continue;
        int direction = dx == 1 ? 0 : dx == -1 ? 1 : dy == 1 ? 2 : 3;
        if (best < 0 || direction == RAM[0x55f + active]) {
            best = direction;
            input.actor = id;
            if (direction == RAM[0x55f + active]) break;
        }
    }
    return best;
}

static void end_shortcut(void) {
    input.action = input.stage = input.remaining = 0;
}

static int field_ready(void) {
    return RAM[0x51] == 2 && !RAM[0x88] && !RAM[0xc8];
}

/* Runs at $D069 with the game about to test Confirm. */
static void enter_command(void) {
    static const uint8_t rows[] = {0, 0, 1, 3, 4, 0}, first_step[] = {0, 3, 0, 0, 0, 3};
    unsigned action = input.action, active = CART(0x6179);
    int party_row = action == PARTY || action == PARTY_PICK ? next_party_row() : 0;
    int direction = action == TEAM ? invite_direction() : 0;
    if (party_row < 0 || direction < 0) {
        input_notice = action == TEAM ? 1 : 2;
        end_shortcut();
        return;
    }
    if (action == TEAM) RAM[0x55f + active] = RAM[0x595 + active] = (uint8_t)direction;   /* as a direction press turns */
    if (action == PARTY || action == PARTY_PICK) RAM[0x89] = (uint8_t)party_row;          /* Party step 3 reads it */
    CART(0x6029) = (uint8_t)active;   /* the request argument $EBD5 would store: X=$6179 ($D037) */
    RAM[0x88] = 0;
    RAM[0x51] = 4;
    RAM[0x52] = 2;
    RAM[0x53] = rows[action];
    RAM[0x54] = first_step[action];
    RAM[0x55] = 0;
    input.stage = ENTERED;
}

static uint8_t field_operand(uint16_t pc, uint16_t address, uint8_t value) {
    if ((fast_setting || input.fast_page) && pc == 0xc580 && address == 0x39)
        return value & ~3; /* Bypass the glyph delay, including automatic text. */
    if (pc == 0xc6da) input.fast_page = 0;
    if (input.stage == REQUEST && pc == 0xd069 && address == 0xfb) {
        enter_command();
        /* The poll must not also queue the command window or Back. */
        return input.stage == ENTERED ? value & ~0xc0 : value;
    }
    if (input.stage == ENTERED && pc == 0xd077 && address == 0xfb) return value & ~0x40;
    return value;
}

static void request_action(unsigned action) {
    input.action = action;
    input.stage = REQUEST;
    input.remaining = REQUEST_FRAMES;
}
EMSCRIPTEN_KEEPALIVE void sh_shortcut(unsigned action) {
    if (input.action || action < PARTY || action > LOOK) return;
    if (!field_ready()) { input_notice = 4; return; }
    if (action == TEAM && invite_direction() < 0) { input_notice = 1; return; }
    request_action(action);
    if ((action == PARTY) && next_party_row() < 0) { input_notice = 2; end_shortcut(); }
}
EMSCRIPTEN_KEEPALIVE unsigned sh_roster(void) {
    unsigned mask = 0;
    for (unsigned id = 0; id < 5; id++) if (!CART(0x6296 + id)) mask |= 1u << id;
    return mask;
}
EMSCRIPTEN_KEEPALIVE int sh_active_actor(void) { return CART(0x6179); }
EMSCRIPTEN_KEEPALIVE const uint8_t *sh_names(void) { return &CART(0x6128); }
EMSCRIPTEN_KEEPALIVE int sh_wheel_ready(void) { return !input.action && field_ready(); }
EMSCRIPTEN_KEEPALIVE int sh_choose_actor(unsigned id) {
    if (!sh_wheel_ready() || id >= 5 || id == CART(0x6179) || !(sh_roster() & (1u << id))) return 0;
    input.actor = id;
    request_action(PARTY_PICK);
    return 1;
}
EMSCRIPTEN_KEEPALIVE int sh_dark_field(void) {
    unsigned active = CART(0x6179);
    return active < 5 && RAM[0x4b] == 1 && RAM[0x51] == 2 && !RAM[0xc8] && CART(0x627d + active) != 0x26;
}
EMSCRIPTEN_KEEPALIVE int sh_notice(void) {
    int notice = input_notice;
    input_notice = 0;
    return notice;
}
EMSCRIPTEN_KEEPALIVE void sh_confirm_press(void) {
    if (RAM[0xc8] && RAM[0xc9] < 4) {
        input.fast_page = 1;
        input.consume_confirm = 1;
    }
}
EMSCRIPTEN_KEEPALIVE void sh_fast_text(int enabled) { fast_setting = enabled; }

static unsigned prepare_input(unsigned buttons) {
    if (!RAM[0xc8] || RAM[0xc9] == 4) input.fast_page = 0;
    if (!(buttons & 128)) input.consume_confirm = 0;
    cyc_cpu_ram_read_policy = (input.action || fast_setting || input.fast_page) ? field_operand : NULL;
    return input.consume_confirm ? buttons & ~128u : buttons;
}
static void finish_input(void) {
    /* The game took the command: the rest is its own. */
    if (input.stage == ENTERED) end_shortcut();
    /* The field never polled (a step, a window or text came first). */
    else if (input.remaining && !--input.remaining) { input_notice = 4; end_shortcut(); }
    cyc_cpu_ram_read_policy = NULL;
}
