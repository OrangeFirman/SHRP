/* A party of five (owner request, December 5, 2026; symbols/routines.md,
 * "Groups, and a party of five"). Included by machine.c.
 *
 * The game's group record holds a leader and two followers: $616A is the
 * leader's follower count (0-2), or $FF for a follower; $616F and $6174 are
 * the leader's first and second followers, or, for a follower, its leader
 * and its place (1 or 2). A fourth and fifth member extend that record
 * without moving it: the leader keeps count 2, and a follower in place 3 or 4
 * has $616A = $FF, $616F = its leader and $6174 = 3 or 4. Every routine that
 * reads the record still sees a valid group of three (the leader and places
 * 1-2), and treats places 3-4 as followers of someone, so it leaves them
 * alone. The hooks below add the extra members where the game handles a
 * group as a whole: joining, walking, doors, drawing, battles, items.
 *
 * Each hook does nothing (the game's own code runs) unless the group it is
 * about has a fourth member, so a party of three or fewer plays exactly as
 * the original.
 *
 * Hook sites: symbols/hook-sites.txt lists them and tools/hook_sites.py
 * writes them into core/game.toml (addresses, and for a switched bank a
 * CRC32 key so the site fires only in that bank; no game bytes). */
#include "mod_function_hooks.h"
#include "cyc_hooks.h"
#include "cyc_mod.h"

static const uint8_t *party_prg;   /* the patched PRG (header stripped), set at boot */

#define PR(a) cyc_mod_peek((uint16_t)(a))
static void pw(unsigned addr, unsigned value) { cyc_mod_poke((uint16_t)addr, (uint8_t)value); }

/* The bank (16 KiB, $8000-$BFFF) mapped now is `bank`: the 8 bytes at addr
 * equal the PRG's. The fixed bank ($C000-$FFFF) is always mapped. (The
 * sites' content keys already make the scheduler check this.) */
static int bank_is(unsigned bank, uint16_t addr) {
    if (addr >= 0xc000) return 1;
    if (!party_prg) return 0;
    for (unsigned k = 0; k < 8; k++)
        if (PR(addr + k) != party_prg[bank * 0x4000 + ((addr + k) & 0x3fff)]) return 0;
    return 1;
}

/* ---- the group record ---- */

static int party_leader_of(int c) {
    return PR(0x616a + c) >= 0x80 ? PR(0x616f + c) % 5 : c;
}

/* The members of leader's group in walking order: the leader, places 1-4.
 * Returns how many (1-5). */
static int party_line(int leader, int out[5]) {
    int n = 0;
    out[n++] = leader;
    unsigned count = PR(0x616a + leader);
    if (count >= 0x80) return n;
    if (count >= 1) out[n++] = PR(0x616f + leader) % 5;
    if (count >= 2) out[n++] = PR(0x6174 + leader) % 5;
    if (count != 2) return n;
    for (int place = 3; place <= 4; place++) {
        int found = -1;
        for (int id = 0; id < 5; id++)
            if (PR(0x616a + id) == 0xff && PR(0x616f + id) == leader && PR(0x6174 + id) == place) found = id;
        if (found < 0) break;
        out[n++] = found;
    }
    return n;
}

/* The group led by `leader` has a fourth member. */
static int party_big(int leader) {
    int m[5];
    return leader < 5 && PR(0x616a + leader) == 2 && party_line(leader, m) > 3;
}

/* Rewrites the record for the line m[0..n-1] (m[0] leads). */
static void party_write(const int *m, int n) {
    pw(0x616a + m[0], n - 1 > 2 ? 2 : n - 1);
    if (n > 1) pw(0x616f + m[0], m[1]);
    if (n > 2) pw(0x6174 + m[0], m[2]);
    for (int i = 1; i < n; i++) {
        pw(0x616a + m[i], 0xff);
        pw(0x616f + m[i], m[0]);
        pw(0x6174 + m[i], i);
    }
}

/* Continue at `addr` when the routine being handled returns: the
 * scheduler's return pulls this address (minus one, as JSR pushes it). */
static void party_push(CycModRegs *r, uint16_t addr) {
    uint16_t v = (uint16_t)(addr - 1);
    pw(0x100 + r->s, v >> 8);
    r->s--;
    pw(0x100 + r->s, v & 0xff);
    r->s--;
}

/* 0F:$FB02: y stands where x stands. */
static void party_copy_position(int x, int y) {
    static const uint16_t pos[] = {0x451, 0x46c, 0x4a2, 0x4bd};
    for (int i = 0; i < 4; i++) pw(pos[i] + y, PR(pos[i] + x));
}

/* 0F:$FB1B: y takes x's plane, step direction, facing, room and the rest. */
static void party_copy_state(int x, int y) {
    static const uint16_t st[] = {0x621b, 0x6220, 0x55f, 0x61fd, 0x595, 0x658a, 0x65ad};
    for (int i = 0; i < 7; i++) pw(st[i] + y, PR(st[i] + x));
    pw(0x5b0 + y, 0);
}

/* 0E:$B116 (through 0F:$EC07): x and y swap planes ($621B) and saved
 * attributes ($03F0, bit 4 cleared). */
static void party_swap_plane(int x, int y) {
    uint8_t px = PR(0x621b + x), ax = PR(0x3f0 + x);
    pw(0x621b + x, PR(0x621b + y));
    pw(0x3f0 + x, PR(0x3f0 + y) & 0xef);
    pw(0x621b + y, px);
    pw(0x3f0 + y, ax & 0xef);
}

/* 0E:$B0F5 (through 0F:$EBFC): the same with the live attributes $0436. */
static void party_swap_live_plane(int x, int y) {
    uint8_t px = PR(0x621b + x), ax = PR(0x436 + x);
    pw(0x621b + x, PR(0x621b + y));
    pw(0x436 + x, PR(0x436 + y) & 0xef);
    pw(0x621b + y, px);
    pw(0x436 + y, ax & 0xef);
}

/* x and y trade tiles (0F:$D9E5: $FB02 one way, the saved position back). */
static void party_swap_tiles(int x, int y) {
    static const uint16_t pos[] = {0x451, 0x46c, 0x4a2, 0x4bd};
    for (int i = 0; i < 4; i++) {
        uint8_t v = PR(pos[i] + x);
        pw(pos[i] + x, PR(pos[i] + y));
        pw(pos[i] + y, v);
    }
}

/* Takes x out of its group (0F:$FC07's rule, for any size): the members
 * ahead of x stay with the leader, x is alone, and the members behind x
 * form a group led by the first of them. */
static void party_remove(int x) {
    int m[5], n = party_line(party_leader_of(x), m), p = 0;
    while (p < n && m[p] != x) p++;
    if (p >= n) return;
    if (p > 0) party_write(m, p);
    pw(0x616a + x, 0);
    if (p + 1 < n) party_write(m + p + 1, n - p - 1);
}

/* 00:$BCC1: the direction (0 right, 1 left, 2 down, 3 up) from y, behind,
 * to x, ahead, into x's $6220. */
static void party_face(int x, int y) {
    unsigned ax = PR(0x451 + x) << 8 | PR(0x46c + x), bx = PR(0x451 + y) << 8 | PR(0x46c + y);
    unsigned d;
    pw(0x18, PR(0x46c + x) - PR(0x46c + y));
    if (ax != bx) d = ax < bx;
    else {
        unsigned ay = PR(0x4a2 + x) << 8 | PR(0x4bd + x), by = PR(0x4a2 + y) << 8 | PR(0x4bd + y);
        d = 2 + (ay < by);
    }
    pw(0x17, d);
    pw(0x6220 + x, d);
}

/* 0E:$8A5B/$8A6A: y, behind x, steps the way x last stepped unless it
 * already stands there. */
static void party_follow(int x, int y) {
    if (PR(0x46c + x) == PR(0x46c + y) && PR(0x4bd + x) == PR(0x4bd + y)) return;
    uint8_t d = PR(0x6220 + x);
    pw(0x6220 + y, d);
    pw(0x55f + y, d);
    pw(0x595 + y, d);
    pw(0x5e6 + y, 1);
    pw(0x5b0 + y, 0);
    pw(0x6216 + y, PR(0x6216 + PR(0x3e)));
}

/* ---- the hooks ---- */

/* 0F:$DB9D, inside Team (internal site): the game refuses groups that would
 * exceed three. X is the active leader, Y the target. Up to five join here:
 * the active line, then the target, then the rest of the target's group.
 * When the active character already leads others, they turn round as the
 * game's own $DC2F does for two: the active character steps onto the
 * target's tile, each member onto the one ahead, and the target with its
 * group onto the last member's tile. Then the game's own ending: $54 = 1,
 * $DD11 (step directions) and $DCD4 (draw order). */
static int hook_team_join(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int active = PR(0x6179) % 5, target = r.y % 5;
    int a[5], t[5], na = party_line(active, a), nt = party_line(party_leader_of(target), t);
    if (na + nt <= 3 || na + nt > 5) return 0;
    int line[5], n = 0;
    for (int i = 0; i < na; i++) line[n++] = a[i];
    line[n++] = target;
    for (int i = 0; i < nt; i++)
        if (t[i] != target) line[n++] = t[i];
    if (na >= 2) {
        uint8_t saved[4] = {PR(0x451 + target), PR(0x46c + target), PR(0x4a2 + target), PR(0x4bd + target)};
        party_copy_position(a[na - 1], target);
        party_swap_plane(a[na - 1], target);
        for (int i = na - 1; i >= 1; i--) {
            party_copy_position(a[i - 1], a[i]);
            party_swap_plane(a[i - 1], a[i]);
        }
        pw(0x451 + active, saved[0]);
        pw(0x46c + active, saved[1]);
        pw(0x4a2 + active, saved[2]);
        pw(0x4bd + active, saved[3]);
        for (int i = na + 1; i < n; i++) {
            party_copy_position(target, line[i]);
            pw(0x621b + line[i], PR(0x621b + target));
            pw(0x3f0 + line[i], PR(0x3f0 + target));
        }
    }
    party_write(line, n);
    pw(0x54, 1);
    party_push(&r, 0xdcd4);
    party_push(&r, 0xdd11);
    r.x = (uint8_t)active;
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$DC7A: x leads lone y. The game's rescue ($DBC1) uses it for a
 * stranded character even when x already leads others, which would drop
 * them; the rescued character joins the end of the line instead. */
static int hook_join_two(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int x = r.x % 5, y = r.y % 5, m[5];
    if (PR(0x616a + x) >= 0x80 || PR(0x616a + x) == 0) return 0;
    int n = party_line(x, m);
    if (n >= 5) return 0;
    m[n++] = y;
    party_write(m, n);
    return 1;
}

/* 0F:$DCEC: the draw-order list $6225 gets x's group from Y on. */
static int hook_draw_order(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int x = r.x % 5, m[5];
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 0; i < n && r.y < 5; i++) pw(0x6225 + r.y++, m[i]);
    cyc_mod_set_regs(&r);
    return 1;
}

/* 00:$BCAD (from 0F:$DD11): each member's step direction toward the one
 * ahead, for the whole line. */
static int hook_face_line(uint16_t addr) {
    if (!bank_is(0x00, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 0; i + 1 < n; i++) party_face(m[i], m[i + 1]);
    return 1;
}

/* 0E:$8A35: the line follows its leader, from the tail forward. Places 4
 * and 3 step first, then the game's own code moves places 2 and 1. */
static int hook_chain(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = n - 1; i >= 3; i--) party_follow(m[i - 1], m[i]);
    return 0;
}

/* 0D:$A96D (a door) and 02:$BA27 (game mode 14's last step): the leader X
 * has moved; places 1-2 were copied onto it, and so are 3-4 now. */
static int party_gather_on(int x) {
    int m[5];
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n; i++) {
        party_copy_position(x, m[i]);
        party_copy_state(x, m[i]);
    }
    return 0;
}
static int hook_door(uint16_t addr) {
    if (!bank_is(0x0d, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    return party_gather_on(r.x % 5);
}
static int hook_mode14(uint16_t addr) {
    if (!bank_is(0x02, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    return party_gather_on(r.x % 5);
}

/* 0E:$8565, a scripted walk of the group to ($030B, $030C): it waits until
 * the leader and places 1-2 stand still; places 3-4 too. */
static int hook_walk_wait(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x) || PR(0x5e6 + x) < 0x80) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n; i++)
        if (PR(0x5e6 + m[i]) < 0x80) return 1;
    return 0;
}

/* 0E:$85A8 (internal): the walk ends when everyone is there, places 3-4
 * included; otherwise return as $85AB does. */
static int hook_walk_done(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n; i++)
        if (PR(0x46c + m[i]) != PR(0x30b) || PR(0x4bd + m[i]) != PR(0x30c)) return 1;
    return 0;
}

/* 0E:$8628 (internal): the walk's end copies the leader's $061C/$0637 to
 * places 1-2 ($853F); to 3-4 as well. */
static int hook_walk_end(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n; i++) {
        pw(0x61c + m[i], PR(0x61c + x));
        pw(0x637 + m[i], PR(0x637 + x));
    }
    return 0;
}

/* 0E:$86E9 (internal), a floor that gives way under weight: SBC $616A,X
 * (carry clear) takes the leader's count + 1 people; take places 3-4 too. */
static int hook_weight(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = r.x % 5;
    if (!party_big(x)) return 0;
    r.a = (uint8_t)(r.a - (party_line(x, m) - 3));
    cyc_mod_set_regs(&r);
    return 0;
}

/* 0E:$A1E3 (internal): the battle's fighter list ($622C, count $622A) has
 * the leader $6179 and places 1-2; places 3-4 fight too. */
static int hook_fighters(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    int m[5], x = PR(0x6179) % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n && r.y < 5; i++) pw(0x622c + r.y++, m[i]);
    cyc_mod_set_regs(&r);
    return 0;
}

/* 0E:$B233 (internal): a battle's start gives the group the encounter
 * cooldown $65A8 = $3F; places 3-4 too. */
static int hook_battle_cooldown(uint16_t addr) {
    if (!bank_is(0x0e, addr)) return 0;
    int m[5], x = PR(0x6179) % 5;
    if (!party_big(x)) return 0;
    int n = party_line(x, m);
    for (int i = 3; i < n; i++) pw(0x65a8 + m[i], 0x3f);
    return 0;
}

/* 0F:$FC07: take X out of its group (battles, Run, Call, a rescue, a
 * fall). For a group of four or five, party_remove's rule, which is the
 * game's own for three; X and Y leave as the game's paths leave them. */
static int hook_remove(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int x = r.x % 5, leader = party_leader_of(x);
    if (!party_big(leader)) return 0;
    int m[5], n = party_line(leader, m);
    party_remove(x);
    if (x == leader) { r.x = PR(0x3e); r.y = (uint8_t)m[1]; }
    else {
        r.y = (uint8_t)leader;
        if (x == m[1]) r.x = PR(0x3e);
    }
    (void)n;
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$D9B9 (Party, and a battle's end through $CB87): X, now active,
 * leads its group. The game's rule for three: the first follower trades
 * tiles and places with the leader; the last one reverses the line, so
 * nobody moves. For four or five: the last member reverses the line, any
 * other trades tiles and places with the leader. Then $DD11, as the game
 * ends. */
static int hook_make_leader(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int x = r.x % 5;
    if (PR(0x616a + x) < 0x80) return 0;
    int leader = party_leader_of(x);
    if (!party_big(leader)) return 0;
    int m[5], n = party_line(leader, m), p = 0, line[5];
    while (p < n && m[p] != x) p++;
    if (p >= n) return 0;
    if (p == n - 1)
        for (int i = 0; i < n; i++) line[i] = m[n - 1 - i];
    else {
        for (int i = 0; i < n; i++) line[i] = m[i];
        line[0] = x;
        line[p] = leader;
        party_swap_tiles(x, leader);
        party_swap_live_plane(x, leader);
    }
    party_write(line, n);
    party_push(&r, 0xdd11);
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$DC92, Team facing nobody: the active leader X leaves its group. The
 * rest follow the first follower, who is named in the message ($6029). */
static int hook_split(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int x = r.x % 5;
    if (!party_big(x)) return 0;
    int m[5], n = party_line(x, m);
    party_remove(x);
    pw(0x6029, m[1]);
    pw(0x54, 1);
    pw(0x6c, 2);
    (void)n;
    r.y = (uint8_t)m[1];
    cyc_mod_set_regs(&r);
    return 1;
}

/* 00:$BC58, Call in a battle: if anyone in the callee's group already
 * fights, the callee leaves its group ($FC07). The game checks the leader
 * and places 1-2; places 3-4 count too. */
static int hook_call(uint16_t addr) {
    if (!bank_is(0x00, addr)) return 0;
    int callee = PR(0x6179) % 5, leader = party_leader_of(callee);
    if (!party_big(leader)) return 0;
    int m[5], n = party_line(leader, m), count = PR(0x622a), fights = 0;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < count && k < 5; k++)
            if (PR(0x622c + k) == m[i]) fights = 1;
    if (fights) party_remove(callee);
    return 1;
}

/* ---- the Item command with four or five windows ----
 *
 * Item (0F:$D57A) opens one window per group member with the game's window
 * call $F428 (inline parameters: window id, template | $80 for "of $6029"):
 * window 5 (template 7, at x 16, y 16) for the active leader, 7 (template
 * 8, x 80) for place 1 and 8 (template $0A, x 144) for place 2. Templates 8
 * and $0A are template 7's body at another position. The cursor walks the
 * list ($8D) of window 8, four rows per window, Left/Right four rows at a
 * time (0A:$BAF7), and $D634 turns the row $89 into the owner ($06F3 + row
 * / 4) and slot (owner + 0, 5, 10 or 15).
 *
 * Places 3 and 4 get windows of their own on a second row, at x 16 and 80,
 * y 128 (two rows of 112 lines fill the picture; the Use/Move window at x
 * 176 stays clear of them). They are opened by the same call with the same
 * parameters as place 2's (the bytes after $D5F9's JSR), while the template
 * header's position byte reads as the second row's (a PRG read override,
 * removed as soon as $F428 has read it). The cursor list of all the windows
 * is served at PARTY_LIST through the RAM read policy, for the two reads of
 * the list (0A:$BB4D moves, 0A:$BB94 draws); the RAM there is never read
 * or written otherwise. */
#define PARTY_LIST 0x07e0
static uint32_t party_override_at;   /* PRG offset of the overridden byte, or 0 */

/* The Item command's windows are those of the active leader's group of
 * four or five: returns the group size (4-5) and its line, or 0. */
static int party_items(int m[5]) {
    if (PR(0x51) != 4 || PR(0x53) != 1) return 0;
    int a = PR(0x6179) % 5;
    if (!party_big(a)) return 0;
    int n = party_line(a, m);
    if (PR(0x6f3) != a || PR(0x6f4) != m[1] || PR(0x6f5) != m[2]) return 0;
    return n;
}

static int party_list_byte(int n, unsigned i) {
    static const uint8_t rows[2][4] = {{2, 4, 5, 7}, {9, 11, 12, 14}};
    static const uint8_t cols[5] = {1, 5, 9, 1, 5};
    if (i >= (unsigned)n * 4) return 0;
    return cols[i / 4] << 4 | rows[i / 4 >= 3][i % 4];
}


static int party_prompt(int m[5]);
static int party_prompt_byte(int n, unsigned i);

static int party_policy(void) {
    int m[5];
    return party_items(m) != 0 || (PR(0x88) == 0x12 && party_prompt(m) != 0);
}

static uint8_t party_operand(uint16_t pc, uint16_t address, uint8_t value) {
    if ((pc != 0xbb4d && pc != 0xbb94) || address < (PARTY_LIST & 0x7ff) || address >= (PARTY_LIST & 0x7ff) + 21) return value;
    int m[5], n;
    if (PR(0x8d) != (PARTY_LIST & 0xff) || PR(0x8e) != PARTY_LIST >> 8) return value;
    if (PR(0x88) == 0x12 && (n = party_prompt(m)) != 0) return (uint8_t)party_prompt_byte(n, address - (PARTY_LIST & 0x7ff));
    if (!(n = party_items(m))) return value;
    return (uint8_t)party_list_byte(n, address - (PARTY_LIST & 0x7ff));
}

/* Opens one more window with the game's call $F428, as the JSR before
 * params_at does (its two parameter bytes: window id, template | $80),
 * with the template's position byte read as pos. The window shows $6029's
 * items. Called from a handled hook: $F428 ends by returning from the
 * routine that called it. */
static int party_open_window(uint16_t params_at, unsigned window, unsigned template, uint8_t pos) {
    if (!party_prg || PR(params_at) != window || PR(params_at + 1) != (template | 0x80)) return 0;
    unsigned table = 0x4000 + 0x1b60 + 2 * template;             /* bank 1 $9B60: template pointers */
    uint32_t at = 0x4000 + ((party_prg[table] | party_prg[table + 1] << 8) & 0x3fff) + 1;
    if (!cyc_mod_set_prg_read_override(at, party_prg[at], pos)) return 0;
    party_override_at = at;
    CycModRegs r;
    cyc_mod_regs(&r);
    party_push(&r, params_at);   /* $F428 reads its parameters after this "return address" */
    party_push(&r, 0xf428);
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$D5FE, Item's opening ends ($55 = 2: the group's windows; $56 = 2
 * after place 2's). Places 3 and 4 open first: $55 = 3 with $56 = 2 means
 * place 3's is open, $56 = 3 place 4's (step 3, $D5FE, is the same end). */
static int hook_items_open(uint16_t addr) {
    (void)addr;
    int m[5], n = party_items(m);
    unsigned s55 = PR(0x55), s56 = PR(0x56);
    int place;
    if (!n || PR(0x54) != 0) return 0;
    if (s55 == 2 && s56 == 2) place = 3;
    else if (s55 == 3 && s56 == 2 && n == 5) place = 4;
    else return 0;
    uint8_t saved = PR(0x6029);
    pw(0x6029, m[place]);
    /* $D5F9: JSR $F428, window 8, template $0A (x 144, y 16) */
    if (!party_open_window(0xd5fc, 8, 0x0a, place == 3 ? 0x18 : 0x58)) { pw(0x6029, saved); return 0; }
    if (place == 3) pw(0x55, 3);
    else pw(0x56, 3);
    return 1;
}

/* ---- the scripted "use an item here" prompt with four or five ----
 *
 * 01:$9F28 (0D:$91F6's step 4) opens windows $10-$12 (templates $17-$19,
 * x 32, 96 and 160, y 144, 80 lines high) for the active leader and places
 * 1-2, then the cursor walks window $12's list (three rows per window) and
 * $9F90 turns the row into the owner and slot. The prompt runs over a
 * picture (a fresco): above y 144 the screen shows the picture's own tiles,
 * so no window can open there. Places 3 and 4 share window $12 with place
 * 2 instead: their rows sit where place 2's do, and when the cursor moves
 * to another of the three, window $12 opens again in place for that member
 * ($9F83's call and parameters, $6029 = the owner it shows). */
static int party_prompt(int m[5]) {
    int a = PR(0x6179) % 5;
    if (!party_big(a)) return 0;
    int n = party_line(a, m);
    if (PR(0x6f4) != m[1] || PR(0x6f5) != m[2]) return 0;
    return n;
}

static int party_prompt_byte(int n, unsigned i) {
    static const uint8_t rows[3] = {10, 12, 13};
    static const uint8_t cols[5] = {2, 6, 10, 10, 10};
    if (i >= (unsigned)n * 3) return 0;
    return cols[i / 3] << 4 | rows[i % 3];
}

/* 01:$9F88 (step 3, each frame of the cursor walk): window $12 shows the
 * member of places 2-4 the cursor is on, or was last on. */
static int prompt_row = -1;   /* the cursor row to put back once $12 is open again */
static int hook_prompt_open(uint16_t addr) {
    if (!bank_is(0x01, addr)) return 0;
    int m[5], n = party_prompt(m);
    if (!n || PR(0xb8) || PR(0x88) != 0x12) { if (!n) prompt_row = -1; return 0; }
    unsigned row = PR(0x89), place = row / 3;
    if (prompt_row >= 0) {
        if (row != (unsigned)prompt_row) { pw(0x89, prompt_row); row = prompt_row; place = row / 3; }
        prompt_row = -1;
    }
    if (place < 2 || place >= (unsigned)n || PR(0x6029) == m[place]) return 0;
    uint8_t shown = PR(0x6029);
    pw(0x6029, m[place]);
    /* $9F83: JSR $F428, window $12, template $19 (x 160, y 144), its own position */
    unsigned table = 0x4000 + 0x1b60 + 2 * 0x19;
    uint8_t pos = party_prg ? party_prg[0x4000 + ((party_prg[table] | party_prg[table + 1] << 8) & 0x3fff) + 1] : 0;
    if (!party_open_window(0x9f86, 0x12, 0x19, pos)) { pw(0x6029, shown); return 0; }
    prompt_row = (int)row;
    return 1;
}

/* 01:$9F90 (internal): the chosen row $89 to its owner and slot: $06F3 =
 * the item, $6122 = the slot, next step, as $9FAA-$9FBE do. */
static int hook_prompt_pick(uint16_t addr) {
    if (!bank_is(0x01, addr)) return 0;
    int m[5], n = party_prompt(m);
    unsigned row = PR(0x89);
    if (!n || row / 3 >= (unsigned)n) return 0;
    unsigned slot = m[row / 3] + 5 * (row % 3);
    pw(0x6f3, PR(0x6255 + slot));
    pw(0x6122, slot);
    pw(0x54, PR(0x54) + 1);
    pw(0x55, 0);
    return 1;
}

/* 0F:$F4C1 (internal): $F428 has read the template header. */
static int hook_window_read(uint16_t addr) {
    (void)addr;
    if (party_override_at) {
        cyc_mod_remove_prg_read_override(party_override_at);
        party_override_at = 0;
    }
    return 0;
}

/* 0A:$BA72 (internal): the cursor list of window 8 was set; with four or
 * five windows it is ours. */
static int hook_cursor_list(uint16_t addr) {
    if (!bank_is(0x0a, addr)) return 0;
    int m[5];
    if (!(PR(0x88) == 8 && party_items(m)) && !(PR(0x88) == 0x12 && party_prompt(m))) return 0;
    pw(0x8d, PARTY_LIST & 0xff);
    pw(0x8e, PARTY_LIST >> 8);
    return 0;
}

/* 0F:$D634: row $89 to owner ($17) and slot (A); Y = row & 3. Rows 12-19
 * are places 3 and 4. */
static int hook_item_slot(uint16_t addr) {
    (void)addr;
    int m[5], n = party_items(m);
    unsigned row = PR(0x89);
    if (!n || row < 12 || row / 4 >= (unsigned)n) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    unsigned owner = m[row / 4];
    pw(0x17, owner);
    r.y = (uint8_t)(row & 3);
    r.a = (uint8_t)(owner + 5 * (row & 3));
    r.p = (uint8_t)((r.p & ~0x82) | (r.a == 0 ? 0x02 : 0) | (r.a & 0x80));
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$FE8E: does the active group carry item A ($17 = A)? The game looks
 * at the first three slots ($6255 + id + 0, 5, 10) of the leader $6179 and
 * places 1-2: Z set when found, Y the slot. Places 3-4 count too. X = $3E
 * on return, flags kept. */
static int hook_carried(uint16_t addr) {
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int a = PR(0x6179) % 5;
    if (!party_big(a)) return 0;
    int m[5], n = party_line(a, m), found = 0;
    pw(0x17, r.a);
    for (int i = 0; i < n && !found; i++)
        for (int k = 0; k < 3 && !found; k++)
            if (PR(0x6255 + m[i] + 5 * k) == r.a) { found = 1; r.y = (uint8_t)(m[i] + 5 * k); }
    if (!found) { r.a = 1; r.y = (uint8_t)(m[n - 1] + 15); }
    r.x = PR(0x3e);
    r.p = (uint8_t)((r.p & ~0x82) | (found ? 0x02 : 0));
    cyc_mod_set_regs(&r);
    return 1;
}

/* 0F:$DD2B: each group's light ($627D, the lit Wax Candle) goes out unless
 * someone in the group carries it ($625A/$625F), then everyone in the
 * group shares the leader's. Whole groups, places 3-4 included. */
static int hook_light(uint16_t addr) {
    (void)addr;
    int big = 0;
    for (int id = 0; id < 5; id++) big |= party_big(id);
    if (!big) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    for (int x = 4; x >= 0; x--) {
        if (PR(0x616a + x) >= 0x80) continue;
        int m[5], n = party_line(x, m), held = 0;
        uint8_t light = PR(0x627d + x);
        for (int i = 0; i < n; i++)
            if (light == PR(0x625a + m[i]) || light == PR(0x625f + m[i])) held = 1;
        if (!held) pw(0x627d + x, light = 0);
        for (int i = 0; i < n; i++) pw(0x627d + m[i], light);
    }
    r.x = 0xff;
    cyc_mod_set_regs(&r);
    return 1;
}

/* ---- items that act on the whole group ---- */

/* 05:$AAA1 (internal), the full-restore item: $FF0C ran for the leader
 * $6179 and places 1-2 with $17 = 3 (HP $6194/$6199 from $619E/$61A3, and
 * $61C6/$61CB from $61B2/$61B7); places 3-4 too. */
static int hook_restore(uint16_t addr) {
    if (!bank_is(0x05, addr)) return 0;
    int m[5], a = PR(0x6179) % 5;
    if (!party_big(a)) return 0;
    int n = party_line(a, m);
    for (int i = 3; i < n; i++) {
        int y = m[i];
        if (PR(0x17) & 1) { pw(0x6199 + y, PR(0x61a3 + y)); pw(0x6194 + y, PR(0x619e + y)); }
        if (PR(0x17) & 2) { pw(0x61cb + y, PR(0x61b7 + y)); pw(0x61c6 + y, PR(0x61b2 + y)); }
    }
    return 0;
}

/* The curing item (05:$A6FA, items $04 and $09) lists the user and, with
 * nobody in front of the user, places 1-2 ($06D0, $FF-terminated, count
 * $06D4), the ones that are ailing ($A73E), then cures one per pass. Its
 * list has room for three: a fourth entry's terminator would land on the
 * count. Places 3-4 are cured after the list, one more pass each, while
 * any is still ailing ($A73E's test; a cure clears $6180). */
static int party_ailing(int y) {
    if (PR(0x400 + y) >= 0x80 || !PR(0x6180 + y)) return 0;
    return PR(0x6180 + y) != 5 || PR(0x61c + y) == 7;
}
static int party_cure_next(void) {
    int m[5], a = PR(0x6179) % 5;
    if (!party_big(a) || team_target(a, PR(0x55f + a) & 3) >= 0) return -1;
    int n = party_line(a, m);
    for (int i = 3; i < n; i++)
        if (party_ailing(m[i])) return m[i];
    return -1;
}

/* 05:$A72F (internal): step 0's list is made; if it is empty, a place 3-4
 * member who is ailing starts it. */
static int hook_cure_list(uint16_t addr) {
    if (!bank_is(0x05, addr)) return 0;
    int e;
    if (PR(0x6d4) || (e = party_cure_next()) < 0) return 0;
    pw(0x6d0, e);
    pw(0x6d1, 0xff);
    pw(0x6d4, 1);
    return 0;
}

/* 05:$A763 (internal): the list is done; cure the next ailing place 3-4
 * member with another pass ($A766) before the step ends. */
static int hook_cure_more(uint16_t addr) {
    if (!bank_is(0x05, addr)) return 0;
    int e = party_cure_next();
    if (e < 0) return 0;
    pw(0x6d0, e);
    pw(0x6d1, 0xff);
    pw(0x6d4, 0);
    CycModRegs r;
    cyc_mod_regs(&r);
    party_push(&r, 0xa766);
    cyc_mod_set_regs(&r);
    return 1;
}

typedef struct { const char *id; uint16_t addr; NESModFunctionEntryCallback cb; } PartySite;
static const PartySite party_sites[] = {
    {"sh.party.team-join", 0xdb9d, hook_team_join},
    {"sh.party.join-two", 0xdc7a, hook_join_two},
    {"sh.party.draw-order", 0xdcec, hook_draw_order},
    {"sh.party.face-line", 0xbcad, hook_face_line},
    {"sh.party.chain", 0x8a35, hook_chain},
    {"sh.party.door", 0xa96d, hook_door},
    {"sh.party.mode14", 0xba27, hook_mode14},
    {"sh.party.walk-wait", 0x8565, hook_walk_wait},
    {"sh.party.walk-done", 0x85a8, hook_walk_done},
    {"sh.party.walk-end", 0x8628, hook_walk_end},
    {"sh.party.weight", 0x86e9, hook_weight},
    {"sh.party.fighters", 0xa1e3, hook_fighters},
    {"sh.party.battle-cooldown", 0xb233, hook_battle_cooldown},
    {"sh.party.remove", 0xfc07, hook_remove},
    {"sh.party.make-leader", 0xd9b9, hook_make_leader},
    {"sh.party.split", 0xdc92, hook_split},
    {"sh.party.call", 0xbc58, hook_call},
    {"sh.party.items-open", 0xd5fe, hook_items_open},
    {"sh.party.window-read", 0xf4c1, hook_window_read},
    {"sh.party.cursor-list", 0xba72, hook_cursor_list},
    {"sh.party.item-slot", 0xd634, hook_item_slot},
    {"sh.party.carried", 0xfe8e, hook_carried},
    {"sh.party.prompt-open", 0x9f88, hook_prompt_open},
    {"sh.party.prompt-pick", 0x9f90, hook_prompt_pick},
    {"sh.party.restore", 0xaaa1, hook_restore},
    {"sh.party.cure-list", 0xa72f, hook_cure_list},
    {"sh.party.cure-more", 0xa763, hook_cure_more},
    {"sh.party.light", 0xdd2b, hook_light},
};

static void party_attach(const uint8_t *prg) {
    static int registered;
    party_prg = prg;
    if (!registered) {
        for (size_t i = 0; i < sizeof(party_sites) / sizeof(party_sites[0]); i++)
            nes_mod_register_function_entry_plugin(party_sites[i].id, party_sites[i].addr, party_sites[i].cb);
        registered = 1;
    }
    for (size_t i = 0; i < sizeof(party_sites) / sizeof(party_sites[0]); i++)
        nes_mod_set_function_hook_enabled(party_sites[i].id, 1);
    if (!cyc_hooks_validate()) fprintf(stderr, "party: hook sites do not match core/game.toml\n");
}

/* The size of the group the character `id` is in (1-5); for tests. */
/* The Item command's windows, in order: the active character's group, as
 * the game opens them (leader, places 1-4; $06F3-$06F5 for the first three).
 * For the front end's inventory (frontend/inventory.c). Returns how many. */
int sh_item_windows(int out[5]) {
    return party_line(party_leader_of(PR(0x6179) % 5), out);
}

int sh_party_size(int id) {
    int m[5];
    return party_line(party_leader_of(id % 5), m);
}
