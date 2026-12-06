/* Every sprite the game's sprite pass writes, for the steady-sprite view.
 *
 * The pass ($C7DC: the characters $C7FC, the room's objects $C87E, the bank
 * $0E effects) writes 8x8 sprites into the OAM shadow from a rotating start
 * ($3B), wrapping at 64. With a party of five and a busy room it writes more
 * than 64, so the last ones overwrite the first, and which ones are lost
 * alternates from frame to frame: flicker the original shows too. These
 * hooks run after each sprite is complete and copy it, so the front end can
 * draw the overwritten ones as well (sprite_display.inc). They change
 * nothing: every hook returns 0 and the game runs unchanged.
 *
 * Sites (symbols/hook-sites.txt, symbols/routines.md "Sprites of the room's
 * objects"): $C7DC the pass starts; after the last store of a sprite, X is
 * still its OAM offset: $C8FF and $C915 (characters, $C8F3), $C98D (objects
 * with $0436 bit 6), $CA2A ($C99E), $CAA6 ($CA68), 0E:$9F7D (the effects'
 * common step). */

typedef struct { uint8_t b[4], slot; } ShSprite;
#define SH_PASS_MAX 192
static ShSprite spr_pass[2][SH_PASS_MAX];
static int spr_count[2], spr_cur;

static int hook_sprite_pass(uint16_t addr) {
    (void)addr;
    spr_cur ^= 1;
    spr_count[spr_cur] = 0;
    return 0;
}

static int hook_sprite_done(uint16_t addr) {
    (void)addr;
    if (spr_count[spr_cur] >= SH_PASS_MAX) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    ShSprite *s = &spr_pass[spr_cur][spr_count[spr_cur]++];
    for (int k = 0; k < 4; k++) s->b[k] = cyc_mod_peek((uint16_t)(0x200 + (r.x & 0xfc) + k));
    s->slot = (uint8_t)(r.x >> 2);
    return 0;
}

/* The sprites of the pass that `oam` (the OAM the PPU showed) came from that
 * it does not hold: written and then overwritten, or in slot 0, which the
 * pass always hides ($CAB2). Returns how many were written to `out`, or 0
 * when neither recent pass matches `oam` (the shown frame came from
 * elsewhere: then only `oam` is drawn). */
static int sh_lost_sprites(const uint8_t *oam, uint8_t *out, int max) {
    for (int t = 0; t < 2; t++) {
        int p = spr_cur ^ t, n = spr_count[p];
        const ShSprite *list = spr_pass[p];
        if (n <= 0) continue;
        int last[64], ok = 1;
        for (int i = 0; i < 64; i++) last[i] = -1;
        for (int i = 0; i < n; i++) last[list[i].slot] = i;
        for (int s = 1; s < 64 && ok; s++)
            if (last[s] >= 0 && memcmp(oam + s * 4, list[last[s]].b, 4)) ok = 0;
        if (!ok) continue;
        int count = 0;
        for (int i = 0; i < n && count < max; i++) {
            const ShSprite *e = &list[i];
            if (e->slot && last[e->slot] == i) continue;          /* shown */
            if (!memcmp(oam + e->slot * 4, e->b, 4)) continue;   /* the same sprite again */
            memcpy(out + 4 * count++, e->b, 4);
        }
        return count;
    }
    return 0;
}

typedef struct { const char *id; uint16_t addr; NESModFunctionEntryCallback cb; } SpriteSite;
static const SpriteSite sprite_sites[] = {
    {"sh.sprites.pass", 0xc7dc, hook_sprite_pass},
    {"sh.sprites.character", 0xc8ff, hook_sprite_done},
    {"sh.sprites.character-blink", 0xc915, hook_sprite_done},
    {"sh.sprites.object-fixed", 0xc98d, hook_sprite_done},
    {"sh.sprites.object", 0xca2a, hook_sprite_done},
    {"sh.sprites.object-near", 0xcaa6, hook_sprite_done},
    {"sh.sprites.effect", 0x9f7d, hook_sprite_done},
};

static void sprites_attach(void) {
    static int registered;
    if (!registered) {
        for (size_t i = 0; i < sizeof(sprite_sites) / sizeof(sprite_sites[0]); i++)
            nes_mod_register_function_entry_plugin(sprite_sites[i].id, sprite_sites[i].addr, sprite_sites[i].cb);
        registered = 1;
    }
    for (size_t i = 0; i < sizeof(sprite_sites) / sizeof(sprite_sites[0]); i++)
        nes_mod_set_function_hook_enabled(sprite_sites[i].id, 1);
    spr_count[0] = spr_count[1] = 0;
}
