#include "platform/miyoo_menu_ux.h"

#include <stdio.h>
#include <string.h>

typedef int   (*fn_get_int)(void *);
typedef void  (*fn_set_int)(void *, int);
typedef int   (*fn_get_int_i)(void *, int);
typedef void *(*fn_get_ptr_i)(void *, int);
typedef void *(*fn_get_frame_i)(int);
typedef void *(*fn_get_inst)(void);
typedef void  (*fn_draw3)(void *, int, int, int);
typedef int   (*fn_keypress)(void *, int);
typedef void  (*fn_get_bbox)(int16_t *, void *, void *, int, int);
typedef void  (*fn_get_main_bbox)(int16_t *, void *, int, int);

static fn_get_int   g_menu_get_km = NULL;
static fn_set_int   g_menu_set_km = NULL;
static fn_get_ptr_i g_sys_get_km_ptr = NULL;
static fn_get_int   g_km_get_posy = NULL;
static fn_get_int   g_stat_get_cur = NULL;
static fn_get_int_i g_stat_get_up = NULL;
static fn_get_int   g_skill_get_cur = NULL;
static fn_get_int   g_skill_is_act = NULL;
static fn_get_int   g_item_get_slot = NULL;
static fn_get_int_i g_item_get_popup = NULL;
static fn_get_int   g_equip_get_slot = NULL;
static fn_get_ptr_i g_equip_get_km_ptr = NULL;
static fn_get_int   g_equip_is_km = NULL;
static fn_set_int   g_km_set_pos = NULL;
static fn_get_inst  g_gameui_inst = NULL;
static fn_get_frame_i g_get_mainui_frame = NULL;
static fn_get_bbox  g_get_bbox = NULL;
static fn_get_main_bbox g_get_main_bbox = NULL;

static fn_draw3     g_orig_sys_draw = NULL;
static fn_draw3     g_orig_stat_draw = NULL;
static fn_draw3     g_orig_skill_draw = NULL;
static fn_draw3     g_orig_equip_draw = NULL;
static fn_draw3     g_orig_item_draw = NULL;
static fn_keypress  g_orig_skill_kp = NULL;
static fn_keypress  g_orig_item_kp = NULL;
static fn_keypress  g_orig_equip_kp = NULL;

static int g_sys_active = 0, g_sys_sel = 0, g_sys_x = 0, g_sys_y = 0;
static int g_stat_active = 0, g_stat_cur = -1, g_stat_up[4] = {0}, g_stat_x = 0, g_stat_y = 0;
static int16_t g_stat_box[4][4];
static int g_stat_box_ok = 0;
static int16_t g_equip_box[10][4];
static int g_equip_order[10];
static int g_equip_box_ok = 0;
static int g_skill_active = 0, g_skill_km = 0, g_skill_is_active = 1, g_skill_x = 0, g_skill_y = 0;
static int g_item_ctx_mode = 0, g_item_ctx_active = 0, g_item_ctx_sel = 0, g_item_ctx_cnt = 0;

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void fill_rect(uint16_t *fb, int w, int h, int pitch, int x, int y, int rw, int rh, uint16_t c) {
    if (x < 0) { rw += x; x = 0; }
    if (y < 0) { rh += y; y = 0; }
    if (x + rw > w) rw = w - x;
    if (y + rh > h) rh = h - y;
    for (int py = y; py < y + rh; py++) {
        uint16_t *row = fb + py * pitch + x;
        for (int px = 0; px < rw; px++) row[px] = c;
    }
}

static void draw_box(uint16_t *fb, int w, int h, int pitch, int x, int y, int bw, int bh, uint16_t c) {
    fill_rect(fb, w, h, pitch, x, y, bw, 1, c);
    fill_rect(fb, w, h, pitch, x, y + bh - 1, bw, 1, c);
    fill_rect(fb, w, h, pitch, x, y, 1, bh, c);
    fill_rect(fb, w, h, pitch, x + bw - 1, y, 1, bh, c);
}

static void draw_skew_box(uint16_t *fb, int w, int h, int pitch,
                          int x, int y, int bw, int bh, int skew, uint16_t c) {
    for (int i = 0; i < bh; i++) {
        int py = y + i;
        if (py < 0 || py >= h) continue;
        int dx = (skew * i) / (bh > 1 ? bh - 1 : 1);
        int lx = x + dx;
        int rx = x + bw + dx;
        uint16_t *row = fb + py * pitch;
        if (i <= 1 || i >= bh - 2) {
            for (int px = lx; px <= rx; px++) {
                if (px >= 0 && px < w) row[px] = c;
            }
        } else {
            for (int t = 0; t < 2; t++) {
                if (lx + t >= 0 && lx + t < w) row[lx + t] = c;
                if (rx - t >= 0 && rx - t < w) row[rx - t] = c;
            }
        }
    }
}

typedef struct { char ch; uint8_t cols[5]; } G5x7;
static const G5x7 k_g[] = {
    {' ', {0x00,0x00,0x00,0x00,0x00}}, {'+', {0x08,0x08,0x3e,0x08,0x08}},
    {'>', {0x41,0x22,0x14,0x08,0x00}}, {'0', {0x3e,0x51,0x49,0x45,0x3e}},
    {'1', {0x00,0x42,0x7f,0x40,0x00}}, {'2', {0x42,0x61,0x51,0x49,0x46}},
    {'3', {0x21,0x41,0x45,0x4b,0x31}}, {'4', {0x18,0x14,0x12,0x7f,0x10}},
    {'5', {0x27,0x45,0x45,0x45,0x39}}, {'6', {0x3c,0x4a,0x49,0x49,0x30}},
    {'7', {0x01,0x71,0x09,0x05,0x03}}, {'8', {0x36,0x49,0x49,0x49,0x36}},
    {'9', {0x06,0x49,0x49,0x29,0x1e}}, {'A', {0x7e,0x11,0x11,0x11,0x7e}},
    {'B', {0x7f,0x49,0x49,0x49,0x36}}, {'C', {0x3e,0x41,0x41,0x41,0x22}},
    {'D', {0x7f,0x41,0x41,0x22,0x1c}}, {'E', {0x7f,0x49,0x49,0x49,0x41}},
    {'I', {0x00,0x41,0x7f,0x41,0x00}}, {'L', {0x7f,0x40,0x40,0x40,0x40}},
    {'N', {0x7f,0x04,0x08,0x10,0x7f}}, {'O', {0x3e,0x41,0x41,0x41,0x3e}},
    {'P', {0x7f,0x09,0x09,0x09,0x06}}, {'R', {0x7f,0x09,0x19,0x29,0x46}},
    {'S', {0x46,0x49,0x49,0x49,0x31}}, {'T', {0x01,0x01,0x7f,0x01,0x01}},
    {'U', {0x3f,0x40,0x40,0x40,0x3f}}, {'V', {0x1f,0x20,0x40,0x20,0x1f}},
    {'[', {0x00,0x7f,0x41,0x41,0x00}}, {']', {0x00,0x41,0x41,0x7f,0x00}},
    {':', {0x00,0x36,0x36,0x00,0x00}},
};

static void draw_str(uint16_t *fb, int w, int h, int pitch, int x, int y, const char *s, uint16_t c) {
    while (*s) {
        char ch = *s++;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        const uint8_t *cols = k_g[0].cols;
        for (size_t i = 0; i < sizeof(k_g) / sizeof(k_g[0]); i++) {
            if (k_g[i].ch == ch) { cols = k_g[i].cols; break; }
        }
        for (int col = 0; col < 5; col++) {
            uint8_t bits = cols[col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1 << row)) {
                    int px = x + col, py = y + row;
                    if (px >= 0 && px < w && py >= 0 && py < h) fb[py * pitch + px] = c;
                }
            }
        }
        x += 6;
    }
}

static void hook_sys_draw(void *sys, int frame, int x, int y) {
    g_sys_active = 1;
    g_sys_x = x;
    g_sys_y = y;
    if (g_sys_get_km_ptr && g_km_get_posy) {
        void *km = g_sys_get_km_ptr(sys, 0);
        if (km) g_sys_sel = g_km_get_posy(km);
    }
    if (g_orig_sys_draw) g_orig_sys_draw(sys, frame, x, y);
}

static void hook_stat_draw(void *stm, int frame_id, int x, int y) {
    g_stat_active = 1;
    g_stat_x = x;
    g_stat_y = y;
    g_stat_cur = g_stat_get_cur ? g_stat_get_cur(stm) : -1;
    for (int i = 0; i < 4; i++) {
        g_stat_up[i] = g_stat_get_up ? g_stat_get_up(stm, i) : 0;
    }
    if (!g_stat_box_ok && g_gameui_inst && g_get_mainui_frame && g_get_bbox) {
        void *ui = g_gameui_inst();
        void *fp = g_get_mainui_frame(frame_id);
        if (ui && fp) {
            for (int i = 0; i < 4; i++) {
                g_get_bbox(g_stat_box[i], ui, fp, 16 + i, 0);
            }
            g_stat_box_ok = 1;
        }
    }
    if (g_orig_stat_draw) g_orig_stat_draw(stm, frame_id, x, y);
}

static void hook_skill_draw(void *sm, int frame, int x, int y) {
    g_skill_active = 1;
    g_skill_x = x;
    g_skill_y = y;
    g_skill_km = g_menu_get_km ? g_menu_get_km(sm) : 0;
    g_skill_is_active = g_skill_is_act ? g_skill_is_act(sm) : 1;
    if (g_orig_skill_draw) g_orig_skill_draw(sm, frame, x, y);
}

static int hook_skill_keypress(void *sm, int gsvkey) {
    int km = g_menu_get_km ? g_menu_get_km(sm) : 0;
    if (km == 0) {
        /* ACTIVE and PASSIVE are stacked vertically on the left */
        if (gsvkey == 12 || gsvkey == 13) gsvkey = 14; /* UP/DOWN -> toggle Active/Passive */
        else if (gsvkey == 15) gsvkey = 16;            /* RIGHT -> enter skill tree */
        return g_orig_skill_kp ? g_orig_skill_kp(sm, gsvkey) : gsvkey;
    }
    if (km == 1) {
        if (gsvkey == 23 && g_menu_set_km) { /* B -> return to Active/Passive */
            g_menu_set_km(sm, 0);
            return gsvkey;
        }
        int is_act = g_skill_is_act ? g_skill_is_act(sm) : 1;
        int mapped = gsvkey;
        if (is_act) {
            if (gsvkey == 14) mapped = 12;      /* Screen LEFT  -> -1 */
            else if (gsvkey == 15) mapped = 13; /* Screen RIGHT -> +1 */
            else if (gsvkey == 12) mapped = 15; /* Screen UP    -> +3 */
            else if (gsvkey == 13) mapped = 14; /* Screen DOWN  -> -3 */
        } else {
            if (gsvkey == 14) mapped = 12;      /* Screen LEFT  -> -1 */
            else if (gsvkey == 15) mapped = 13; /* Screen RIGHT -> +1 */
            else if (gsvkey == 12) mapped = 15; /* Screen UP    -> -2 */
            else if (gsvkey == 13) mapped = 14; /* Screen DOWN  -> +2 */
        }
        int prev = g_skill_get_cur ? g_skill_get_cur(sm) : -1;
        int ret = g_orig_skill_kp ? g_orig_skill_kp(sm, mapped) : mapped;
        if (gsvkey == 14 && g_skill_get_cur && g_menu_set_km && g_skill_get_cur(sm) == prev) {
            g_menu_set_km(sm, 0);
        }
        return ret;
    }
    return g_orig_skill_kp ? g_orig_skill_kp(sm, gsvkey) : gsvkey;
}

static void hook_item_draw(void *im, int frame_id, int x, int y) {
    int km = g_menu_get_km ? g_menu_get_km(im) : 0;
    if (km != 1) g_item_ctx_mode = 0;
    if (g_item_ctx_mode && g_item_get_popup) {
        int cnt = 0;
        while (cnt < 6) {
            int act = g_item_get_popup(im, cnt);
            if (act < 0 || act > 8) break;
            cnt++;
        }
        g_item_ctx_cnt = cnt;
        g_item_ctx_active = (cnt > 0);
        if (g_item_ctx_sel >= cnt) g_item_ctx_sel = 0;
    } else {
        g_item_ctx_active = 0;
    }
    if (g_orig_item_draw) g_orig_item_draw(im, frame_id, x, y);
}

static int hook_item_keypress(void *im, int gsvkey) {
    int km = g_menu_get_km ? g_menu_get_km(im) : 0;
    if (km != 1) {
        g_item_ctx_mode = 0;
        return g_orig_item_kp ? g_orig_item_kp(im, gsvkey) : gsvkey;
    }
    if (g_item_ctx_mode && g_item_get_popup) {
        int cnt = 0;
        while (cnt < 6) {
            int act = g_item_get_popup(im, cnt);
            if (act < 0 || act > 8) break;
            cnt++;
        }
        if (cnt > 0) {
            if (gsvkey == 14) { /* LEFT */
                g_item_ctx_sel = (g_item_ctx_sel + cnt - 1) % cnt;
                return gsvkey;
            }
            if (gsvkey == 15) { /* RIGHT */
                g_item_ctx_sel = (g_item_ctx_sel + 1) % cnt;
                return gsvkey;
            }
            if (gsvkey == 16) { /* A -> execute selected action */
                int sel = g_item_ctx_sel;
                g_item_ctx_mode = 0;
                g_item_ctx_sel = 0;
                return g_orig_item_kp ? g_orig_item_kp(im, 1924 + sel) : gsvkey;
            }
            if (gsvkey == 23) { /* B -> exit bottom action bar back to grid */
                g_item_ctx_mode = 0;
                g_item_ctx_sel = 0;
                return gsvkey;
            }
        } else {
            g_item_ctx_mode = 0;
        }
    }
    if (!g_item_ctx_mode && gsvkey == 16 && g_item_get_popup) {
        int ret = g_orig_item_kp ? g_orig_item_kp(im, gsvkey) : gsvkey;
        int act0 = g_item_get_popup(im, 0);
        if (act0 >= 0 && act0 <= 8) {
            g_item_ctx_mode = 1;
            g_item_ctx_sel = 0;
        }
        return ret;
    }
    if (km == 1 && gsvkey == 12 && g_item_get_slot && g_menu_set_km) {
        int prev = g_item_get_slot(im);
        int ret = g_orig_item_kp ? g_orig_item_kp(im, gsvkey) : gsvkey;
        if (g_item_get_slot(im) == prev) {
            /* Already at top row of bag grid -> return to category tabs */
            g_menu_set_km(im, 0);
        }
        return ret;
    }
    return g_orig_item_kp ? g_orig_item_kp(im, gsvkey) : gsvkey;
}

static void hook_equip_draw(void *em, int frame_id, int x, int y) {
    if (!g_equip_box_ok && g_get_main_bbox) {
        int min_x = 9999, max_x = -9999;
        for (int i = 0; i < 10; i++) {
            g_get_main_bbox(g_equip_box[i], em, frame_id, i + 3);
            int cx = g_equip_box[i][0] + g_equip_box[i][2] / 2;
            if (cx < min_x) min_x = cx;
            if (cx > max_x) max_x = cx;
        }
        int mid_x = (min_x + max_x) / 2;
        /* Build linear order matching user's left-to-right / clockwise path */
        int used[10] = {0};
        for (int k = 0; k < 10; k++) {
            int best = -1, best_key = 0x7fffffff;
            for (int i = 0; i < 10; i++) {
                if (used[i]) continue;
                int cx = g_equip_box[i][0] + g_equip_box[i][2] / 2;
                int cy = g_equip_box[i][1] + g_equip_box[i][3] / 2;
                int key = 0;
                if (cx < min_x + 55) {
                    key = cx * 1000 + cy;                 /* Far-left 2 slots: L->R */
                } else if (cx < mid_x) {
                    key = 1000000 + cx * 10 + (1000 - cy); /* Left of portrait: bottom->top */
                } else if (cx <= max_x - 55) {
                    key = 2000000 + cx * 10 + cy;          /* Right of portrait: top->bottom */
                } else {
                    key = 3000000 + cx * 1000 + cy;        /* Far-right 2 slots: L->R */
                }
                if (key < best_key) { best_key = key; best = i; }
            }
            g_equip_order[k] = (best >= 0) ? best : k;
            if (best >= 0) used[best] = 1;
        }
        g_equip_box_ok = 1;
    }
    if (g_orig_equip_draw) g_orig_equip_draw(em, frame_id, x, y);
}

static int hook_equip_keypress(void *em, int gsvkey) {
    if (g_equip_box_ok && g_equip_is_km && g_equip_is_km(em) &&
        (gsvkey == 14 || gsvkey == 15) && g_equip_get_slot &&
        g_menu_set_km && g_equip_get_km_ptr && g_km_set_pos) {
        int cur = g_equip_get_slot(em);
        int idx = 0;
        for (int k = 0; k < 10; k++) {
            if (g_equip_order[k] == cur) { idx = k; break; }
        }
        idx = (gsvkey == 15) ? ((idx + 1) % 10) : ((idx + 9) % 10);
        int best = g_equip_order[idx];
        int tkm = 0, tpos = 0;
        if (best < 3) { tkm = 0; tpos = best; }
        else if (best < 5) { tkm = 1; tpos = best - 3; }
        else if (best < 9) { tkm = 2; tpos = best - 5; }
        else { tkm = 3; tpos = 0; }
        g_menu_set_km(em, tkm);
        void *kmp = g_equip_get_km_ptr(em, tkm);
        if (kmp) g_km_set_pos(kmp, tpos);
        return gsvkey;
    }
    return g_orig_equip_kp ? g_orig_equip_kp(em, gsvkey) : gsvkey;
}

static void hook_vtable_fn(SoModule *mod, const char *vtable_sym, void *orig_fn, void *hook_fn) {
    void **vt = (void **)so_find_symbol(mod, vtable_sym);
    if (!vt || !orig_fn) return;
    for (int i = 0; i < 40; i++) {
        if (vt[i] == orig_fn) {
            vt[i] = hook_fn;
            break;
        }
    }
}

void miyoo_menu_ux_init(SoModule *mod) {
    if (!mod) return;
    g_menu_get_km      = (fn_get_int)so_find_symbol(mod, "_ZNK11CMvMenuBase9GetKeyMapEv");
    g_menu_set_km      = (fn_set_int)so_find_symbol(mod, "_ZN11CMvMenuBase9SetKeyMapEi");
    g_sys_get_km_ptr   = (fn_get_ptr_i)so_find_symbol(mod, "_ZN13CMvSystemMenu12GetKeymapPtrEi");
    g_km_get_posy      = (fn_get_int)so_find_symbol(mod, "_ZNK9CGsKeymap7GetPosYEv");
    g_stat_get_cur     = (fn_get_int)so_find_symbol(mod, "_ZN12CMvStateMenu26GetSelectedStatPointCursorEv");
    g_stat_get_up      = (fn_get_int_i)so_find_symbol(mod, "_ZN12CMvStateMenu9GetUpStatEi");
    g_skill_get_cur    = (fn_get_int)so_find_symbol(mod, "_ZNK12CMvSkillMenu14GetSkillCursorEv");
    g_skill_is_act     = (fn_get_int)so_find_symbol(mod, "_ZN12CMvSkillMenu25IsSelectedActiveSkillTypeEv");
    g_item_get_slot    = (fn_get_int)so_find_symbol(mod, "_ZN11CMvItemMenu13GetSelectSlotEv");
    g_item_get_popup   = (fn_get_int_i)so_find_symbol(mod, "_ZNK11CMvItemMenu12GetPopupMenuEi");
    g_equip_get_slot   = (fn_get_int)so_find_symbol(mod, "_ZN12CMvEquipMenu13GetSelectSlotEv");
    g_equip_get_km_ptr = (fn_get_ptr_i)so_find_symbol(mod, "_ZN12CMvEquipMenu12GetKeymapPtrEi");
    g_equip_is_km      = (fn_get_int)so_find_symbol(mod, "_ZN12CMvEquipMenu13IsEquipKeymapEv");
    g_km_set_pos       = (fn_set_int)so_find_symbol(mod, "_ZN9CGsKeymap6SetPosEi");
    g_gameui_inst      = (fn_get_inst)so_find_symbol(mod, "_ZN12CGsSingletonI9CMvGameUIE10GetInstPtrEv");
    g_get_mainui_frame = (fn_get_frame_i)so_find_symbol(mod, "_Z17GetMainUIFramePtri");
    g_get_bbox         = (fn_get_bbox)so_find_symbol(mod, "_ZN9CMvGameUI14GetBoundingBoxEP11CGxPZxFramei20EnumUIBoudingBoxType");
    g_get_main_bbox    = (fn_get_main_bbox)so_find_symbol(mod, "_ZN11CMvMenuBase20GetMainUIBoundingBoxEii");

    g_orig_sys_draw   = (fn_draw3)so_find_symbol(mod, "_ZN13CMvSystemMenu14DrawSystemMenuEiii");
    g_orig_stat_draw  = (fn_draw3)so_find_symbol(mod, "_ZN12CMvStateMenu12DrawStatInfoEiii");
    g_orig_skill_draw = (fn_draw3)so_find_symbol(mod, "_ZN12CMvSkillMenu4DrawEiii");
    g_orig_equip_draw = (fn_draw3)so_find_symbol(mod, "_ZN12CMvEquipMenu4DrawEiii");
    g_orig_item_draw  = (fn_draw3)so_find_symbol(mod, "_ZN11CMvItemMenu4DrawEiii");
    g_orig_skill_kp   = (fn_keypress)so_find_symbol(mod, "_ZN12CMvSkillMenu8KeyPressE6GsVKey");
    g_orig_item_kp    = (fn_keypress)so_find_symbol(mod, "_ZN11CMvItemMenu8KeyPressE6GsVKey");
    g_orig_equip_kp   = (fn_keypress)so_find_symbol(mod, "_ZN12CMvEquipMenu8KeyPressE6GsVKey");

    so_hook_symbol(mod, "_ZN13CMvSystemMenu14DrawSystemMenuEiii", (void *)hook_sys_draw);
    so_hook_symbol(mod, "_ZN12CMvStateMenu12DrawStatInfoEiii",  (void *)hook_stat_draw);
    so_hook_symbol(mod, "_ZN12CMvSkillMenu4DrawEiii",          (void *)hook_skill_draw);
    so_hook_symbol(mod, "_ZN12CMvEquipMenu4DrawEiii",          (void *)hook_equip_draw);
    so_hook_symbol(mod, "_ZN12CMvSkillMenu8KeyPressE6GsVKey",  (void *)hook_skill_keypress);
    so_hook_symbol(mod, "_ZN11CMvItemMenu8KeyPressE6GsVKey",   (void *)hook_item_keypress);
    so_hook_symbol(mod, "_ZN12CMvEquipMenu8KeyPressE6GsVKey",  (void *)hook_equip_keypress);

    hook_vtable_fn(mod, "_ZTV12CMvSkillMenu", (void *)g_orig_skill_kp, (void *)hook_skill_keypress);
    hook_vtable_fn(mod, "_ZTV11CMvItemMenu",  (void *)g_orig_item_kp,  (void *)hook_item_keypress);
    hook_vtable_fn(mod, "_ZTV12CMvEquipMenu", (void *)g_orig_equip_kp, (void *)hook_equip_keypress);
    hook_vtable_fn(mod, "_ZTV12CMvEquipMenu", (void *)g_orig_equip_draw, (void *)hook_equip_draw);
    hook_vtable_fn(mod, "_ZTV11CMvItemMenu",  (void *)g_orig_item_draw,  (void *)hook_item_draw);
}

void miyoo_menu_ux_reset_frame(void) {
    g_sys_active = 0;
    g_stat_active = 0;
    g_skill_active = 0;
    g_item_ctx_active = 0;
}

void miyoo_menu_ux_draw_overlay(uint16_t *rgb565_fb, int w, int h, int pitch_px) {
    if (!rgb565_fb) return;

    /* 1. SYS tab cursor highlight centered on Save/Options/Help/Title/Exit */
    if (g_sys_active && g_sys_sel >= 0 && g_sys_sel < 5) {
        int bx = g_sys_x + 40;
        int by = g_sys_y + 74 + g_sys_sel * 42;
        draw_box(rgb565_fb, w, h, pitch_px, bx, by, 160, 28, rgb565(255, 225, 80));
        draw_box(rgb565_fb, w, h, pitch_px, bx + 1, by + 1, 158, 26, rgb565(255, 225, 80));
        draw_str(rgb565_fb, w, h, pitch_px, bx - 9, by + 10, ">", rgb565(255, 225, 80));
    }

    /* 2. STATUS tab: highlight exact [+] stat box & staged +N preview */
    if (g_stat_active && g_stat_cur >= 0 && g_stat_cur < 4 && g_stat_box_ok) {
        int bx = g_stat_x + g_stat_box[g_stat_cur][0] - 7;
        int by = g_stat_y + g_stat_box[g_stat_cur][1] - 88;
        int bw = g_stat_box[g_stat_cur][2];
        int bh = g_stat_box[g_stat_cur][3];
        if (bw > 0 && bh > 0) {
            draw_box(rgb565_fb, w, h, pitch_px, bx - 2, by - 2, bw + 4, bh + 4, rgb565(255, 225, 80));
            draw_box(rgb565_fb, w, h, pitch_px, bx - 1, by - 1, bw + 2, bh + 2, rgb565(255, 225, 80));
        }
        for (int i = 0; i < 4; i++) {
            if (g_stat_up[i] > 0) {
                char buf[16];
                snprintf(buf, sizeof(buf), "+%d", g_stat_up[i]);
                int sx = g_stat_x + g_stat_box[i][0] - 7;
                int sy = g_stat_y + g_stat_box[i][1] - 97;
                draw_str(rgb565_fb, w, h, pitch_px, sx, sy, buf, rgb565(90, 255, 110));
            }
        }
    }

    /* 4. INVEN bottom item action bar (clean gold underline bar) */
    if (g_item_ctx_active && g_item_ctx_cnt > 0) {
        int pitch_btn = 68;
        int total_w = g_item_ctx_cnt * pitch_btn;
        int start_x = 187 - total_w / 2;
        int bx = start_x + g_item_ctx_sel * pitch_btn + 21;
        int bw = 52;
        int by = h - 8;
        uint16_t gold = rgb565(255, 225, 80);
        for (int dy = 0; dy < 2; dy++) {
            int py = by + dy;
            if (py < 0 || py >= h) continue;
            uint16_t *row = rgb565_fb + py * pitch_px;
            for (int dx = 0; dx < bw; dx++) {
                int px = bx + dx;
                if (px >= 0 && px < w) row[px] = gold;
            }
        }
    }

    /* 3. SKILL tab: clear ACTIVE / PASSIVE indicator */
    if (g_skill_active) {
        int bx = g_skill_x + 8;
        int by = g_skill_y + 44;
        fill_rect(rgb565_fb, w, h, pitch_px, bx, by, 134, 12, rgb565(12, 24, 38));
        draw_box(rgb565_fb, w, h, pitch_px, bx, by, 134, 12,
                 (g_skill_km == 0) ? rgb565(255, 220, 70) : rgb565(70, 200, 255));
        const char *lbl = (g_skill_km == 0)
            ? (g_skill_is_active ? "[ACTIVE]  A/R:IN" : "[PASSIVE] A/R:IN")
            : (g_skill_is_active ? "> ACTIVE  B:OUT" : "> PASSIVE B:OUT");
        draw_str(rgb565_fb, w, h, pitch_px, bx + 4, by + 3, lbl,
                 (g_skill_km == 0) ? rgb565(255, 235, 110) : rgb565(130, 230, 255));
    }
}
