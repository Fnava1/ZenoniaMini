#ifndef MIYOO_INPUT_H
#define MIYOO_INPUT_H

typedef void (*miyoo_key_cb_fn)(int is_down, int hal_key);
typedef void (*miyoo_touch_cb_fn)(int type, int x_640, int y_480);
typedef void (*miyoo_quit_cb_fn)(void);

int miyoo_input_init(void);
void miyoo_input_shutdown(void);
void miyoo_input_poll(miyoo_key_cb_fn key_cb, miyoo_touch_cb_fn touch_cb, miyoo_quit_cb_fn quit_cb);
void miyoo_input_update_cursor(miyoo_touch_cb_fn touch_cb);
int miyoo_input_get_cursor(int *out_x400, int *out_y240);
int miyoo_input_is_dpad_held(void);

#endif /* MIYOO_INPUT_H */
