#include "platform/miyoo_options_ui.h"
#include "platform/miyoo_options_assets.h"
#include "platform/miyoo_rumble.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OPT_W 640
#define OPT_H 480
#define NUM_ROWS 8

static uint16_t g_fb[OPT_W * OPT_H];
static MiyooOptionApi g_api;
static void *g_opt = NULL;
static int g_sel_row = 0;
static MiyooDisplaySize g_size_mode = MIYOO_SIZE_NATIVE;
static char g_cfg_path[512] = "userdata/miyoo_display.cfg";
static void (*g_on_size_changed)(MiyooDisplaySize) = NULL;

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void load_display_cfg(void) {
    FILE *fp = fopen(g_cfg_path, "r");
    if (!fp) return;
    int val = 0;
    if (fscanf(fp, "size=%d", &val) == 1) {
        if (val >= 0 && val <= 2) g_size_mode = (MiyooDisplaySize)val;
    }
    fclose(fp);
}

static void save_display_cfg(void) {
    FILE *fp = fopen(g_cfg_path, "w");
    if (!fp) return;
    fprintf(fp, "size=%d\n", (int)g_size_mode);
    fclose(fp);
}

void miyoo_options_ui_init(const MiyooOptionApi *api, const char *cfg_path) {
    if (api) g_api = *api;
    if (cfg_path && cfg_path[0]) {
        snprintf(g_cfg_path, sizeof(g_cfg_path), "%s", cfg_path);
    }
    load_display_cfg();
}

MiyooDisplaySize miyoo_options_get_size(void) {
    return g_size_mode;
}

void miyoo_options_set_size_cb(void (*on_size_changed)(MiyooDisplaySize new_size)) {
    g_on_size_changed = on_size_changed;
}

void miyoo_options_ui_enter(void *opt_save_data) {
    g_opt = opt_save_data;
}

static void blit_patch(int dx, int dy, int w, int h, const uint16_t *patch) {
    for (int y = 0; y < h; y++) {
        int py = dy + y;
        if (py < 0 || py >= OPT_H) continue;
        memcpy(g_fb + py * OPT_W + dx, patch + y * w, (size_t)w * sizeof(uint16_t));
    }
}

static void fill_rect(int x, int y, int w, int h, uint16_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > OPT_W) w = OPT_W - x;
    if (y + h > OPT_H) h = OPT_H - y;
    for (int py = y; py < y + h; py++) {
        uint16_t *row = g_fb + py * OPT_W + x;
        for (int px = 0; px < w; px++) row[px] = c;
    }
}

static void draw_rect_outline(int x, int y, int w, int h, int t, uint16_t c) {
    fill_rect(x, y, w, t, c);
    fill_rect(x, y + h - t, w, t, c);
    fill_rect(x, y, t, h, c);
    fill_rect(x + w - t, y, t, h, c);
}

static void fill_circle(int cx, int cy, int rad, uint16_t c) {
    for (int dy = -rad; dy <= rad; dy++) {
        int py = cy + dy;
        if (py < 0 || py >= OPT_H) continue;
        for (int dx = -rad; dx <= rad; dx++) {
            if (dx * dx + dy * dy <= rad * rad) {
                int px = cx + dx;
                if (px >= 0 && px < OPT_W) g_fb[py * OPT_W + px] = c;
            }
        }
    }
}

int miyoo_options_ui_handle_key(int is_down, int hal_key) {
    if (!is_down) return 1;

    if (hal_key == -1) {
        g_sel_row = (g_sel_row + NUM_ROWS - 1) % NUM_ROWS;
        return 1;
    }
    if (hal_key == -2) {
        g_sel_row = (g_sel_row + 1) % NUM_ROWS;
        return 1;
    }
    if (hal_key == -16 || hal_key == '1') {
        if (g_opt) {
            if (g_api.apply) g_api.apply(g_opt);
            if (g_api.save) g_api.save(g_opt, 0);
        }
        save_display_cfg();
        return 0;
    }

    int dir = 0;
    if (hal_key == -3) dir = -1;
    else if (hal_key == -4) dir = 1;
    else if (hal_key == -5) dir = 1;
    if (dir == 0) return 1;

    switch (g_sel_row) {
        case 0: /* GAME SPEED (0..10) */
            if (g_opt && g_api.get_speed && g_api.set_speed) {
                int s = g_api.get_speed(g_opt) + dir;
                if (s < 0) s = 0;
                if (s > 10) s = 10;
                g_api.set_speed(g_opt, (signed char)s);
            }
            break;
        case 1: /* BGM */
            if (g_opt && g_api.get_bgm && g_api.set_bgm) {
                int on = (g_api.get_bgm(g_opt) > 0);
                int next = (hal_key == -5) ? !on : (dir < 0 ? 1 : 0);
                g_api.set_bgm(g_opt, next ? 4 : 0);
                if (g_api.apply) g_api.apply(g_opt);
            }
            break;
        case 2: /* SFX */
            if (g_opt && g_api.get_sfx && g_api.set_sfx) {
                int on = (g_api.get_sfx(g_opt) > 0);
                int next = (hal_key == -5) ? !on : (dir < 0 ? 1 : 0);
                g_api.set_sfx(g_opt, next ? 4 : 0);
                if (g_api.apply) g_api.apply(g_opt);
            }
            break;
        case 3: /* VIBRATION */
            if (g_opt && g_api.get_vib && g_api.set_vib) {
                int on = (g_api.get_vib(g_opt) > 0);
                int next = (hal_key == -5) ? !on : (dir < 0 ? 1 : 0);
                g_api.set_vib(g_opt, next ? 1 : 0);
                if (g_api.apply) g_api.apply(g_opt);
                if (next) miyoo_rumble_trigger(90);
            }
            break;
        case 4: /* LANGUAGE */
            if (g_opt && g_api.get_lang && g_api.set_lang) {
                int lang = g_api.get_lang(g_opt) ? 1 : 0;
                int next = (hal_key == -5) ? !lang : (dir < 0 ? 0 : 1);
                g_api.set_lang(g_opt, (signed char)next);
                if (g_api.apply) g_api.apply(g_opt);
            }
            break;
        case 5: /* AUTO SAVE */
            if (g_opt && g_api.get_autosave && g_api.set_autosave) {
                int on = g_api.get_autosave(g_opt) ? 1 : 0;
                int next = (hal_key == -5) ? !on : (dir < 0 ? 1 : 0);
                g_api.set_autosave(g_opt, next);
            }
            break;
        case 6: /* ITEM ROUTING */
            if (g_opt && g_api.get_autorouting && g_api.set_autorouting) {
                int on = g_api.get_autorouting(g_opt) ? 1 : 0;
                int next = (hal_key == -5) ? !on : (dir < 0 ? 1 : 0);
                g_api.set_autorouting(g_opt, next);
            }
            break;
        case 7: /* SIZE */
            {
                int next = ((int)g_size_mode + dir + 3) % 3;
                g_size_mode = (MiyooDisplaySize)next;
                save_display_cfg();
                if (g_on_size_changed) g_on_size_changed(g_size_mode);
            }
            break;
    }
    return 1;
}

const uint16_t *miyoo_options_ui_render(int *out_w, int *out_h, int *out_pitch_px) {
    /* Copy exact 640x480 HD Options background */
    memcpy(g_fb, g_opt_bg_640x480, sizeof(g_fb));

    int spd = (g_opt && g_api.get_speed) ? g_api.get_speed(g_opt) : 7;
    if (spd < 0) spd = 0;
    if (spd > 10) spd = 10;
    int bgm = (g_opt && g_api.get_bgm) ? (g_api.get_bgm(g_opt) > 0) : 1;
    int sfx = (g_opt && g_api.get_sfx) ? (g_api.get_sfx(g_opt) > 0) : 1;
    int vib = (g_opt && g_api.get_vib) ? (g_api.get_vib(g_opt) > 0) : 1;
    int lng = (g_opt && g_api.get_lang) ? (g_api.get_lang(g_opt) != 0) : 0;
    int asv = (g_opt && g_api.get_autosave) ? (g_api.get_autosave(g_opt) != 0) : 1;
    int art = (g_opt && g_api.get_autorouting) ? (g_api.get_autorouting(g_opt) != 0) : 0;

    /* Row 0: GAME SPEED slider fill + white knob */
    {
        int sx = 278, sy = 97, sw = 256, sh = 10;
        int fw = sw * spd / 10;
        if (fw > 0) {
            for (int y = 0; y < sh; y++) {
                uint8_t g = (uint8_t)(190 - y * 10);
                uint16_t c = rgb565(0, g, 255);
                uint16_t *row = g_fb + (sy + y) * OPT_W + sx;
                for (int x = 0; x < fw; x++) row[x] = c;
            }
        }
        int kx = sx + 8 + (sw - 16) * spd / 10;
        fill_circle(kx, 102, 13, rgb565(255, 255, 255));
    }

    /* Rows 1..3: BGM, SFX, VIBRATION */
    static const int k_row_y[8] = { 85, 138, 189, 240, 292, 344, 395, 437 };
    int onoff[3] = { bgm, sfx, vib };
    for (int i = 0; i < 3; i++) {
        int py = k_row_y[i + 1] + 3;
        blit_patch(262, py, 132, 28, onoff[i] ? g_pill_bgm_on_blue : g_pill_bgm_on_gray);
        blit_patch(413, py, 132, 28, onoff[i] ? g_pill_bgm_off_gray : g_pill_bgm_off_blue);
    }

    /* Row 4: LANGUAGE */
    blit_patch(262, 295, 132, 28, !lng ? g_pill_lang_eng_blue : g_pill_lang_eng_gray);
    blit_patch(413, 295, 132, 28, !lng ? g_pill_lang_kor_gray : g_pill_lang_kor_blue);

    /* Row 5: AUTO SAVE */
    blit_patch(262, 347, 132, 28, asv ? g_pill_auto_blue : g_pill_auto_gray);
    blit_patch(413, 347, 132, 28, asv ? g_pill_man_gray : g_pill_man_blue);

    /* Row 6: ITEM ROUTING */
    blit_patch(262, 398, 132, 28, art ? g_pill_auto_blue : g_pill_auto_gray);
    blit_patch(413, 398, 132, 28, art ? g_pill_man_gray : g_pill_man_blue);

    /* Row 7: SIZE (ORIGINAL / STRETCHED / NATIVE) */
    blit_patch(254, 440, 98, 28, (g_size_mode == MIYOO_SIZE_ORIGINAL)  ? g_pill_sz_orig_blue    : g_pill_sz_orig_gray);
    blit_patch(352, 440, 98, 28, (g_size_mode == MIYOO_SIZE_STRETCHED) ? g_pill_sz_stretch_blue : g_pill_sz_stretch_gray);
    blit_patch(450, 440, 98, 28, (g_size_mode == MIYOO_SIZE_NATIVE)    ? g_pill_sz_native_blue  : g_pill_sz_native_gray);

    /* Highlight focused row with crisp cyan/gold frame */
    {
        int ry = k_row_y[g_sel_row];
        int rh = (g_sel_row == 7) ? 34 : 36;
        draw_rect_outline(92, ry, 464, rh, 2, rgb565(90, 215, 255));
    }

    if (out_w) *out_w = OPT_W;
    if (out_h) *out_h = OPT_H;
    if (out_pitch_px) *out_pitch_px = OPT_W;
    return g_fb;
}
