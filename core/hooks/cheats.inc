/* Cheats (docs/frontend.md, "Cheats"). Included by field_input.inc, which
 * owns the RAM read policy these share. Every cheat changes game state on
 * purpose; none runs unless the player turned it on in the Cheats tab.
 *
 *   Infinite HP       current HP ($6194/$6199+i) kept at maximum ($619E/$61A3+i)
 *                     for living characters; a defeated one (negative) stays so
 *   No random battles random encounters ($0D:ABD2): each step adds $617F ($FF
 *                     while stepping, $0E:81BA) to the countdown $617D, and a
 *                     battle starts when it goes negative. $617D is kept at
 *                     $40 or more between frames. Also, the field's check ($D0AE) starts a battle when
 *                     $06E3 is negative (the game writes $FF, or 8 on some
 *                     tiles) or its countdown ($D0B8, $D0BD) runs out. $06E3 is
 *                     kept at 2 between frames, and the check's two reads of it
 *                     ($D0B3, $D0BD) see at least 2, so it never starts one.
 *                     The one-time ambushes are skipped too, without their
 *                     flags, so they come back with the cheat off: places
 *                     (0B:$B845, flags $659F, enemy 7) and room objects such
 *                     as the courtyard's mirrors (0E:$9543, flags $659E,
 *                     enemies $18+): hooks return from them as when the
 *                     party is not there. Battles started elsewhere
 *                     ($0D:AC0D from a room's event list, $0E:B260 in room
 *                     $0B) still run
 *   One-hit wins      enemy HP ($6252 low, $6250 high; $0E:AAAF subtracts the
 *                     damage and the enemy falls when the high byte goes
 *                     negative) is kept at 0, so any hit wins
 *   Full Pray         Pray points ($61C6+i) never drop below the highest value
 *                     seen since the cheat was turned on
 *   Teleport          the door transition (0D:$A8E5, game mode 5) looks up
 *                     the door under the leader in the room's door list and
 *                     follows its destination. A teleport enters mode 5 as a
 *                     door object does ($51 = 5, $52 = 0, 0E:$89CA) once the
 *                     field is idle. The list is in ROM, out of the read
 *                     policy's sight, so at the first comparison the list
 *                     pointer ($17) is moved to RAM ($0700): the comparisons
 *                     with the leader's tile are answered as a match, and the
 *                     reads of the door ($A921) and room ($A925) give door 0
 *                     of the chosen room. From there the
 *                     game's own code reads the destination's list, places
 *                     the party and loads the room. Owner request, December
 *                     5, 2026; it replaced Walk through walls, which set off
 *                     the game's rescue of a stranded character.
 */
#include "cyc_mod.h"
#include "mod_function_hooks.h"
enum { CHEAT_HP = 1, CHEAT_BATTLES = 2, CHEAT_ONEHIT = 8, CHEAT_PRAY = 16 };   /* 4 was Walk through walls */
static unsigned cheat_flags;
static uint8_t pray_keep[5];
static int warp_room = -1, warp_door, warp_target, warp_target_door, warp_step;   /* warp_step 0: none, 1-7: answering the lookup */

EMSCRIPTEN_KEEPALIVE void sh_cheats(unsigned flags) {
    if (!(flags & CHEAT_PRAY)) memset(pray_keep, 0, sizeof(pray_keep));
    cheat_flags = flags;
}

/* The item in the active character's first empty carry slot ($625A, then
 * $625F; the second is replaced when both are full). Weapons ($34 and up,
 * as the game's own pickup decides at $D71F) go to the weapon slot $6264,
 * replacing the one held: in a carry slot the game could never move them. */
EMSCRIPTEN_KEEPALIVE int sh_cheat_give(unsigned item) {
    unsigned a = CART(0x6179);
    if (a >= 5 || !item || item >= 0x48) return 0;
    if (item >= 0x34) { CART(0x6264 + a) = (uint8_t)item; CART(0x6278 + a) = 0; }
    else if (!CART(0x625a + a)) CART(0x625a + a) = (uint8_t)item;
    else CART(0x625f + a) = (uint8_t)item;
    return 1;
}

/* Teleport: to door `door` of a room of the door table ($00-$5F; the front
 * end offers only the real rooms, at a door that is open: fe_map_warp_door).
 * Waits for the field. */
EMSCRIPTEN_KEEPALIVE int sh_cheat_warp_door(unsigned room, unsigned door) {
    if (room > 0x5f || door > 15 || (RAM[0x51] != 2 && RAM[0x51] != 4)) return 0;
    warp_room = (int)room;
    warp_door = (int)door;
    return 1;
}
EMSCRIPTEN_KEEPALIVE int sh_cheat_warp(unsigned room) { return sh_cheat_warp_door(room, 0); }

static void cheats_before_frame(void) {
    if (warp_room >= 0 && RAM[0x51] == 2 && !RAM[0x88] && !RAM[0xc8] && CART(0x6179) < 5) {
        if (warp_room != RAM[0x4b]) {
            RAM[0x51] = 5;
            RAM[0x52] = 0;
            warp_target = warp_room;
            warp_target_door = warp_door;
            warp_step = 1;
        }
        warp_room = -1;
    }
    if (!cheat_flags) return;
    if (cheat_flags & CHEAT_HP)
        for (int i = 0; i < 5; i++)
            if (!(CART(0x6199 + i) & 0x80)) { CART(0x6194 + i) = CART(0x619e + i); CART(0x6199 + i) = CART(0x61a3 + i); }
    if (cheat_flags & CHEAT_BATTLES) {
        if (RAM[0x6e3] < 2 || RAM[0x6e3] >= 0x80) RAM[0x6e3] = 2;
        if (CART(0x617d) < 0x40 || CART(0x617d) >= 0x80) CART(0x617d) = 0x40;
    }
    if ((cheat_flags & CHEAT_ONEHIT) && RAM[0x51] == 10 && !(CART(0x6250) & 0x80)) CART(0x6252) = CART(0x6250) = 0;
    if (cheat_flags & CHEAT_PRAY)
        for (int i = 0; i < 5; i++) {
            if (CART(0x61c6 + i) > pray_keep[i]) pray_keep[i] = CART(0x61c6 + i);
            CART(0x61c6 + i) = pray_keep[i];
        }
}

/* The read policy is needed in the field for battles, and for a teleport. */
static int cheat_policy(void) { return ((cheat_flags & CHEAT_BATTLES) && RAM[0x51] == 2) || warp_step; }

static uint8_t cheat_operand(uint16_t pc, uint16_t address, uint8_t value) {
    if (warp_step && RAM[0x51] == 5) {
        /* The door list is in ROM, which the read policy does not see. At the
         * first comparison the list pointer ($17) is moved to RAM ($0700), so
         * the game's reads of the door and room come here; the comparisons of
         * the leader's tile with the first entry are answered as a match. */
        unsigned id = CART(0x6179);
        if (pc == 0xa8f5 && warp_step == 1) { RAM[0x17] = 0x00; RAM[0x18] = 0x07; warp_step = 2; }
        if (pc == 0xa8fa && warp_step == 2) { warp_step = 3; return (uint8_t)(RAM[0x46c + id] & 0xf0); }
        if (pc == 0xa901 && warp_step == 3) { warp_step = 4; return RAM[0x451 + id]; }
        if (pc == 0xa90d && warp_step == 4) { warp_step = 5; return (uint8_t)(RAM[0x4bd + id] & 0xf0); }
        if (pc == 0xa914 && warp_step == 5) { warp_step = 6; return RAM[0x4a2 + id]; }
        if (pc == 0xa921 && warp_step == 6) { warp_step = 7; return (uint8_t)warp_target_door; }
        if (pc == 0xa925 && warp_step == 7) { warp_step = 0; return (uint8_t)warp_target; }
    }
    if ((cheat_flags & CHEAT_BATTLES) && address == 0x6e3 && (pc == 0xd0b3 || pc == 0xd0bd) && (value < 2 || value >= 0x80))
        return 2;
    return value;
}

/* No random battles: the ambush checks return at once (see the top). */
static int hook_no_ambush(uint16_t addr) {
    if (!(cheat_flags & CHEAT_BATTLES)) return 0;
    if (addr == 0x9543) {
        /* One already fought goes on to the game's own clean-up ($EE39). */
        CycModRegs r;
        cyc_mod_regs(&r);
        uint8_t bit = cyc_mod_peek((uint16_t)(0xc000 + RAM[0x55f + r.x]));
        if (CART(0x659e) & bit) return 0;
    }
    return 1;   /* as when the party is not there: return */
}

typedef struct { const char *id; uint16_t addr; NESModFunctionEntryCallback cb; } CheatSite;
static const CheatSite cheat_sites[] = {
    {"sh.cheats.ambush-place", 0xb845, hook_no_ambush},
    {"sh.cheats.ambush-object", 0x9543, hook_no_ambush},
};

static void cheats_attach(void) {
    static int registered;
    if (!registered) {
        for (size_t i = 0; i < sizeof(cheat_sites) / sizeof(cheat_sites[0]); i++)
            nes_mod_register_function_entry_plugin(cheat_sites[i].id, cheat_sites[i].addr, cheat_sites[i].cb);
        registered = 1;
    }
    for (size_t i = 0; i < sizeof(cheat_sites) / sizeof(cheat_sites[0]); i++)
        nes_mod_set_function_hook_enabled(cheat_sites[i].id, 1);
}
