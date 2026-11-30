#ifndef MIYOO_OPTIONS_UI_H
#define MIYOO_OPTIONS_UI_H

#include <stdint.h>

typedef enum {
    MIYOO_SIZE_ORIGINAL  = 0, /* 400x240 aspect-preserved (640x384 letterboxed) */
    MIYOO_SIZE_STRETCHED = 1, /* 400x240 stretched to 640x480 */
    MIYOO_SIZE_NATIVE    = 2  /* 400x300 native 4:3 FOV -> 640x480 */
} MiyooDisplaySize;

typedef struct {
    int (*get_speed)(void *opt);
    void (*set_speed)(void *opt, signed char v);
    int (*get_bgm)(void *opt);
    void (*set_bgm)(void *opt, signed char v);
    int (*get_sfx)(void *opt);
    void (*set_sfx)(void *opt, signed char v);
    int (*get_vib)(void *opt);
    void (*set_vib)(void *opt, signed char v);
    int (*get_lang)(void *opt);
    void (*set_lang)(void *opt, signed char v);
    int (*get_autosave)(void *opt);
    void (*set_autosave)(void *opt, int v);
    int (*get_autorouting)(void *opt);
    void (*set_autorouting)(void *opt, int v);
    void (*apply)(void *opt);
    void (*save)(void *opt, int slot);
} MiyooOptionApi;

void miyoo_options_ui_init(const MiyooOptionApi *api, const char *cfg_path);
MiyooDisplaySize miyoo_options_get_size(void);
void miyoo_options_set_size_cb(void (*on_size_changed)(MiyooDisplaySize new_size));

void miyoo_options_ui_enter(void *opt_save_data);
/* Returns 1 if consumed, 0 if Options should close (B pressed) */
int  miyoo_options_ui_handle_key(int is_down, int hal_key);
const uint16_t *miyoo_options_ui_render(int *out_w, int *out_h, int *out_pitch_px);

#endif
