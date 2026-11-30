#ifndef MIYOO_HUD_BADGES_Z1_H
#define MIYOO_HUD_BADGES_Z1_H

#include <stdint.h>

/* Crisp 9x9 pixel-art badges for B, Y, X and 11x9 for R1 (RGB565).
 * Drawn at the bottom-left of each 320x240 Quick-Slot box (2x integer scaled to 640x480).
 */

static inline uint16_t rgb888_to_565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void draw_pixel_badge_9x9(uint16_t *fb, int w, int h, int pitch,
                                 int x0, int y0,
                                 uint16_t fill, uint16_t border, uint16_t fg,
                                 const uint8_t glyph[5]) {
    for (int y = 0; y < 9; y++) {
        int py = y0 + y;
        if (py < 0 || py >= h) continue;
        uint16_t *row = fb + py * pitch;
        for (int x = 0; x < 9; x++) {
            int px = x0 + x;
            if (px < 0 || px >= w) continue;
            /* Cut 1px corners for rounded badge */
            if ((x == 0 || x == 8) && (y == 0 || y == 8)) continue;
            int is_border = (x == 0 || x == 8 || y == 0 || y == 8 ||
                             ((x == 1 || x == 7) && (y == 1 || y == 7)));
            uint16_t c = is_border ? border : fill;
            if (!is_border && y >= 2 && y <= 6 && x >= 3 && x <= 5) {
                if ((glyph[y - 2] >> (5 - x)) & 1) {
                    c = fg;
                }
            }
            row[px] = c;
        }
    }
}

static void draw_pixel_badge_r1(uint16_t *fb, int w, int h, int pitch,
                                int x0, int y0,
                                uint16_t fill, uint16_t border, uint16_t fg) {
    /* 'R' (3x5) + 1px gap + '1' (3x5) = 7x5 centered in 11x9 */
    static const uint8_t k_r1[5] = {
        0x62, /* 110 0 010 */
        0x56, /* 101 0 110 */
        0x62, /* 110 0 010 */
        0x52, /* 101 0 010 */
        0x57, /* 101 0 111 */
    };
    for (int y = 0; y < 9; y++) {
        int py = y0 + y;
        if (py < 0 || py >= h) continue;
        uint16_t *row = fb + py * pitch;
        for (int x = 0; x < 11; x++) {
            int px = x0 + x;
            if (px < 0 || px >= w) continue;
            if ((x == 0 || x == 10) && (y == 0 || y == 8)) continue;
            int is_border = (x == 0 || x == 10 || y == 0 || y == 8);
            uint16_t c = is_border ? border : fill;
            if (!is_border && y >= 2 && y <= 6 && x >= 2 && x <= 8) {
                if ((k_r1[y - 2] >> (8 - x)) & 1) {
                    c = fg;
                }
            }
            row[px] = c;
        }
    }
}

static void z1_draw_hud_button_badges(uint16_t *rgb565, int w, int h, int pitch_px) {
    static const int k_x0[4] = { 115, 149, 183, 217 };
    static const uint8_t k_glyphs[3][5] = {
        { 0x6, 0x5, 0x6, 0x5, 0x6 }, /* B */
        { 0x5, 0x5, 0x2, 0x2, 0x2 }, /* Y */
        { 0x5, 0x5, 0x2, 0x5, 0x5 }, /* X */
    };
    const int y0 = 228;
    const uint16_t black = rgb888_to_565(16, 16, 16);
    const uint16_t white = rgb888_to_565(255, 255, 255);

    /* B: Yellow fill, dark text */
    draw_pixel_badge_9x9(rgb565, w, h, pitch_px, k_x0[0], y0,
                         rgb888_to_565(248, 200, 32), black, black, k_glyphs[0]);
    /* Y: Green fill, white text */
    draw_pixel_badge_9x9(rgb565, w, h, pitch_px, k_x0[1], y0,
                         rgb888_to_565(32, 168, 56), black, white, k_glyphs[1]);
    /* X: Blue fill, white text */
    draw_pixel_badge_9x9(rgb565, w, h, pitch_px, k_x0[2], y0,
                         rgb888_to_565(36, 104, 224), black, white, k_glyphs[2]);
    /* R1: Light gray fill, dark text */
    draw_pixel_badge_r1(rgb565, w, h, pitch_px, k_x0[3], y0,
                        rgb888_to_565(228, 228, 228), black, black);
}

#endif /* MIYOO_HUD_BADGES_Z1_H */
