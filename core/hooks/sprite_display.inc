/* Complete only the sprite pixels that lost the eight-slot scanline
 * evaluation, and draw the sprites the game wrote but then overwrote when
 * its 64 slots ran out (sprites.inc), after all of the shown ones. The
 * native PPU continues to supply sprite hit, overflow, background opacity
 * and all machine timing. */
API const uint32_t *sh_field_pixels(void) {
    sh_pixels();
    if (RAM[0x51] != 2 || RAM[0xc8] || RAM[0x88]) return rgba;
    static uint8_t oam[(64 + SH_PASS_MAX) * 4];
    const uint8_t *palette = cyc_ppu_palette();
    memcpy(oam, cyc_ppu_oam(), 256);
    const int total = 64 + sh_lost_sprites(oam, oam + 256, SH_PASS_MAX);
    const uint8_t *opaque = cyc_frame_bg_opaque();
    const CycLine *lines = cyc_frame_lines();
    size_t len;
    const uint8_t *chr = cyc_chr_ram(&len);
    if (!chr || len < 8192) return rgba;

    for (int y = 0; y < 240; ++y) {
        const CycLine *line = lines + y;
        if (!(line->mask & 0x10)) continue;
        const int height = line->ctrl & 0x20 ? 16 : 8;
        uint8_t slots[64 + SH_PASS_MAX];
        int count = 0;
        for (int i = 0; i < total; ++i) {
            int row = y - oam[i * 4] - 1;
            if ((unsigned)row < (unsigned)height) slots[count++] = i;
        }
        /* The shown OAM comes first: the PPU drew the first eight of it. */
        if (count <= 8 && (!count || slots[count - 1] < 64)) continue;
        uint8_t covered[256] = {0};
        for (int i = 0; i < count; ++i) {
            const uint8_t *obj = oam + 4 * slots[i];
            unsigned attr = obj[2], tile = obj[1];
            int row = y - obj[0] - 1;
            if (attr & 0x80) row = height - 1 - row;
            unsigned pattern = height == 16 ? ((tile & 1) << 12) + (tile & 254) * 16 + (row >> 3) * 16 :
                ((line->ctrl & 8) ? 4096 : 0) + tile * 16;
            int lo = chr[pattern + (row & 7)], hi = chr[pattern + (row & 7) + 8];
            for (int col = 0; col < 8; ++col) {
                unsigned x = obj[3] + col;
                if (x >= 256 || (x < 8 && !(line->mask & 4)) || covered[x]) continue;
                unsigned bit = attr & 0x40 ? col : 7 - col;
                unsigned ink = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!ink) continue;
                covered[x] = 1;
                unsigned pixel = y * 256 + x;
                if ((i < 8 && slots[i] < 64) || ((attr & 0x20) && opaque[pixel])) continue;
                unsigned color = palette[16 + (attr & 3) * 4 + ink] & (line->mask & 1 ? 0x30 : 0x3f);
                rgba[pixel] = to_rgba(hw_palette_argb[color | ((line->mask >> 5) << 6)]);
            }
        }
    }
    return rgba;
}
