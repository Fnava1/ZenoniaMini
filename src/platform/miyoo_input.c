#include "platform/miyoo_input.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <unistd.h>

#ifndef EV_SW
#define EV_SW 0x05
#endif
#ifndef SW_LID
#define SW_LID 0x00
#endif

static int g_input_fd = -1;
static int g_cursor_mode = 0; /* Starts OFF (physical buttons first); toggle with L2 */
static int g_cursor_x = 200;  /* 0..399 in 400x240 space */
static int g_cursor_y = 120;  /* 0..239 in 400x240 space */
static int g_dpad_dx = 0;
static int g_dpad_dy = 0;
static int g_touch_down = 0;

/* Last-Input Priority stack for 4-way D-Pad (hal_key -1..-4).
 * Prevents CGsInputKey from losing held movement when rolling/overlapping D-Pad keys.
 */
static int g_dpad_stack[4];
static int g_dpad_len = 0;
static int g_dpad_active = 0;

static void dpad_release_all(miyoo_key_cb_fn key_cb) {
    if (g_dpad_active != 0 && key_cb) {
        key_cb(0, g_dpad_active);
    }
    g_dpad_active = 0;
    g_dpad_len = 0;
}

static void dpad_process_event(int is_down, int hal_dir, miyoo_key_cb_fn key_cb) {
    /* Remove any existing occurrence of hal_dir */
    int w = 0;
    for (int i = 0; i < g_dpad_len; i++) {
        if (g_dpad_stack[i] != hal_dir) {
            g_dpad_stack[w++] = g_dpad_stack[i];
        }
    }
    g_dpad_len = w;

    if (is_down && g_dpad_len < 4) {
        g_dpad_stack[g_dpad_len++] = hal_dir;
    }

    int next_active = (g_dpad_len > 0) ? g_dpad_stack[g_dpad_len - 1] : 0;
    if (next_active != g_dpad_active) {
        if (g_dpad_active != 0 && key_cb) {
            key_cb(0, g_dpad_active);
        }
        g_dpad_active = next_active;
        if (g_dpad_active != 0 && key_cb) {
            key_cb(1, g_dpad_active);
        }
    }
}

int miyoo_input_init(void) {
    g_input_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (g_input_fd < 0) {
        perror("[miyoo_input] open /dev/input/event0");
        return -1;
    }
    return 0;
}

void miyoo_input_shutdown(void) {
    if (g_input_fd >= 0) {
        close(g_input_fd);
        g_input_fd = -1;
    }
}

static int map_linux_key_to_hal(int code) {
    switch (code) {
        case KEY_UP:        return -1;   /* DPAD_UP */
        case KEY_DOWN:      return -2;   /* DPAD_DOWN */
        case KEY_LEFT:      return -3;   /* DPAD_LEFT */
        case KEY_RIGHT:     return -4;   /* DPAD_RIGHT */
        case KEY_SPACE:     return -5;   /* A -> Attack / Interact / Confirm */
        case KEY_LEFTCTRL:  return '1';  /* B -> Slot 1 in gameplay (Back -16 in menus) */
        case KEY_LEFTALT:   return '3';  /* Y -> Slot 2 (GsVKey 3 -> UseQuickSlot(1)) */
        case KEY_LEFTSHIFT: return '7';  /* X -> Slot 3 (GsVKey 7 -> UseQuickSlot(2)) */
        case KEY_E:         return '9';  /* L1 -> Slot 4 (GsVKey 9 -> UseQuickSlot(3)) */
        case KEY_T:         return '0';  /* R1 -> Slot 5 (GsVKey 0 -> UseQuickSlot(0)) */
        case KEY_BACKSPACE: return '*';  /* R2 -> Slot 6 (GsVKey 10 -> UseQuickSlot(5)) */
        case KEY_ENTER:     return -16;  /* START -> Open/Close In-Game Menu */
        case KEY_RIGHTCTRL: return '#';  /* SELECT -> Rotate Quick-Slot Bar */
        default:            return 0;
    }
}

void miyoo_input_poll(miyoo_key_cb_fn key_cb, miyoo_touch_cb_fn touch_cb, miyoo_quit_cb_fn quit_cb) {
    if (g_input_fd < 0) return;

    struct input_event ev;
    while (read(g_input_fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
        if (ev.type == EV_KEY) {
            if (ev.value == 2) continue; /* ignore key repeat */
            int is_down = (ev.value != 0);

            /* Physical MENU button (ESC / HOME / RALT) triggers clean exit */
            if (is_down && (ev.code == KEY_ESC || ev.code == KEY_HOME || ev.code == KEY_RIGHTALT)) {
                if (quit_cb) quit_cb();
                continue;
            }

            /* L2 (KEY_TAB) toggles Cursor Mode vs Direct Button Mode */
            if (is_down && ev.code == KEY_TAB) {
                g_cursor_mode = !g_cursor_mode;
                g_dpad_dx = 0;
                g_dpad_dy = 0;
                dpad_release_all(key_cb);
                fprintf(stderr, "[miyoo_input] Cursor mode: %s\n", g_cursor_mode ? "ON" : "OFF");
                continue;
            }

            if (g_cursor_mode) {
                if (ev.code == KEY_LEFT)  { g_dpad_dx = is_down ? -1 : 0; continue; }
                if (ev.code == KEY_RIGHT) { g_dpad_dx = is_down ?  1 : 0; continue; }
                if (ev.code == KEY_UP)    { g_dpad_dy = is_down ? -1 : 0; continue; }
                if (ev.code == KEY_DOWN)  { g_dpad_dy = is_down ?  1 : 0; continue; }
                if (ev.code == KEY_SPACE) { /* A = Touch Down / Up */
                    g_touch_down = is_down;
                    if (touch_cb) {
                        touch_cb(is_down ? 23 : 25, g_cursor_x, g_cursor_y);
                    }
                    continue;
                }
            }

            int hal_key = map_linux_key_to_hal((int)ev.code);
            if (hal_key >= -4 && hal_key <= -1) {
                dpad_process_event(is_down, hal_key, key_cb);
            } else if (hal_key != 0 && key_cb) {
                key_cb(is_down, hal_key);
                if (!is_down && g_dpad_active != 0) {
                    key_cb(1, g_dpad_active);
                }
            }
        } else if (ev.type == EV_SW && ev.code == SW_LID) {
            (void)ev.value;
        }
    }
}

void miyoo_input_update_cursor(miyoo_touch_cb_fn touch_cb) {
    if (!g_cursor_mode) return;
    if (g_dpad_dx != 0 || g_dpad_dy != 0) {
        g_cursor_x += g_dpad_dx * 4;
        g_cursor_y += g_dpad_dy * 4;
        if (g_cursor_x < 0) g_cursor_x = 0;
        if (g_cursor_x > 399) g_cursor_x = 399;
        if (g_cursor_y < 0) g_cursor_y = 0;
        if (g_cursor_y > 239) g_cursor_y = 239;
        if (g_touch_down && touch_cb) {
            touch_cb(24, g_cursor_x, g_cursor_y);
        }
    }
}

int miyoo_input_get_cursor(int *out_x400, int *out_y240) {
    if (!g_cursor_mode) return 0;
    if (out_x400) *out_x400 = g_cursor_x;
    if (out_y240) *out_y240 = g_cursor_y;
    return 1;
}

int miyoo_input_is_dpad_held(void) {
    return g_dpad_active != 0;
}
