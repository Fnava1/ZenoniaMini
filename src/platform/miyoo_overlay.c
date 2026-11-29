#include "platform/miyoo_overlay.h"

#include <string.h>

typedef struct {
    char ch;
    uint8_t rows[7]; /* 5-bit rows */
} Glyph5x7;

static const Glyph5x7 g_font[] = {
    {' ', {0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
    {'-', {0x00,0x00,0x00,0x1f,0x00,0x00,0x00}},
    {':', {0x00,0x04,0x04,0x00,0x04,0x04,0x00}},
    {'3', {0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e}},
    {'A', {0x0e,0x11,0x11,0x1f,0x11,0x11,0x11}},
    {'B', {0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e}},
    {'C', {0x0e,0x11,0x10,0x10,0x10,0x11,0x0e}},
    {'D', {0x1c,0x12,0x11,0x11,0x11,0x12,0x1c}},
    {'E', {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f}},
    {'G', {0x0e,0x11,0x10,0x17,0x11,0x11,0x0f}},
    {'H', {0x11,0x11,0x11,0x1f,0x11,0x11,0x11}},
    {'I', {0x0e,0x04,0x04,0x04,0x04,0x04,0x0e}},
    {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}},
    {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1f}},
    {'M', {0x11,0x1b,0x15,0x15,0x11,0x11,0x11}},
    {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
    {'O', {0x0e,0x11,0x11,0x11,0x11,0x11,0x0e}},
    {'P', {0x1e,0x11,0x11,0x1e,0x10,0x10,0x10}},
    {'R', {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11}},
    {'S', {0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e}},
    {'T', {0x1f,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0e}},
    {'W', {0x11,0x11,0x11,0x15,0x15,0x1b,0x11}},
    {'X', {0x11,0x11,0x0a,0x04,0x0a,0x11,0x11}},
    {'Y', {0x11,0x11,0x0a,0x04,0x04,0x04,0x04}},
    {'Z', {0x1f,0x01,0x02,0x04,0x08,0x10,0x1f}},
};

static const Glyph5x7 *find_glyph(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    for (size_t i = 0; i < sizeof(g_font) / sizeof(g_font[0]); i++) {
        if (g_font[i].ch == c) return &g_font[i];
    }
    return &g_font[0];
}

static void fill_rect(uint16_t *fb, int w, int h, int stride_px,
                      int rx, int ry, int rw, int rh, uint16_t col) {
    if (rx < 0) { rw += rx; rx = 0; }
    if (ry < 0) { rh += ry; ry = 0; }
    if (rx + rw > w) rw = w - rx;
    if (ry + rh > h) rh = h - ry;
    for (int y = ry; y < ry + rh; y++) {
        uint16_t *row = fb + y * stride_px + rx;
        for (int x = 0; x < rw; x++) row[x] = col;
    }
}

static void draw_text_centered(uint16_t *fb, int w, int h, int stride_px,
                               int cy, const char *txt, int scale,
                               uint16_t col, uint16_t shadow) {
    int len = (int)strlen(txt);
    if (len <= 0) return;
    int gw = 5 * scale;
    int adv = 6 * scale;
    int total_w = len * adv - scale;
    int sx = (w - total_w) / 2;
    int sy = cy - (7 * scale) / 2;

    for (int i = 0; i < len; i++) {
        const Glyph5x7 *g = find_glyph(txt[i]);
        int gx = sx + i * adv;
        for (int r = 0; r < 7; r++) {
            uint8_t bits = g->rows[r];
            for (int c = 0; c < 5; c++) {
                if (bits & (1 << (4 - c))) {
                    fill_rect(fb, w, h, stride_px,
                              gx + c * scale + 1, sy + r * scale + 1,
                              scale, scale, shadow);
                    fill_rect(fb, w, h, stride_px,
                              gx + c * scale, sy + r * scale,
                              scale, scale, col);
                }
            }
        }
    }
    (void)gw;
}

void miyoo_overlay_draw(uint16_t *rgb565, int w, int h, int pitch_px,
                        int ui_status, int menu_sel) {
    if (!rgb565 || (ui_status != 1 && ui_status != 2)) return;
    int stride_px = pitch_px;

    if (ui_status == 1) {
        fill_rect(rgb565, w, h, stride_px, 60, 48, 280, 44, 0x1082);
        draw_text_centered(rgb565, w, h, stride_px, 70, "ZENONIA 3", 4, 0xFFE0, 0x0000);
        fill_rect(rgb565, w, h, stride_px, 90, 174, 220, 22, 0x1082);
        draw_text_centered(rgb565, w, h, stride_px, 185, "PRESS A TO START", 2, 0xFFFF, 0x0000);
        return;
    }

    static const char *const k_items[6] = {
        "CONTINUE", "NEW GAME", "OPTIONS", "HELP", "RANKING", "EXIT"
    };
    int cur = ((menu_sel % 6) + 6) % 6;
    int prev = (cur + 5) % 6;
    int next = (cur + 1) % 6;

    /* Title banner over animated sky/mountains */
    fill_rect(rgb565, w, h, stride_px, 50, 28, 300, 48, 0x1082);
    draw_text_centered(rgb565, w, h, stride_px, 52, "ZENONIA 3", 4, 0xFFE0, 0x0000);

    /* Three clean menu slots matching CMvMenuState::DrawMenu */
    fill_rect(rgb565, w, h, stride_px, 110, 166, 180, 14, 0x18E3);
    draw_text_centered(rgb565, w, h, stride_px, 173, k_items[prev], 1, 0xBDF7, 0x0000);

    fill_rect(rgb565, w, h, stride_px, 100, 183, 200, 18, 0x0359);
    draw_text_centered(rgb565, w, h, stride_px, 192, k_items[cur], 2, 0xFFFF, 0x0000);

    fill_rect(rgb565, w, h, stride_px, 110, 204, 180, 14, 0x18E3);
    draw_text_centered(rgb565, w, h, stride_px, 211, k_items[next], 1, 0xBDF7, 0x0000);

    draw_text_centered(rgb565, w, h, stride_px, 231, "D-PAD: SELECT  A: OK  B: BACK", 1, 0xFFFF, 0x0000);
}
