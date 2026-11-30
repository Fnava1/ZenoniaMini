#ifndef MIYOO_TITLE_IPA_H
#define MIYOO_TITLE_IPA_H

#include <stdint.h>

/* Loads official title/menu PNGs from an optional BYOD .ipa (ZIP) next to the
 * APK. Returns 0 if loaded, -1 if no .ipa is present or assets are missing.
 */
int miyoo_title_ipa_init(const char *ipa_path);
void miyoo_title_ipa_shutdown(void);

/* Returns 1 if official .ipa assets are loaded, 0 otherwise. */
int miyoo_title_ipa_is_loaded(void);

/* Renders the official Zenonia 3 title screen at full 640x480 HD with bilinear
 * filtering into an internal RGB565 buffer and returns it via out_w/out_h/out_pitch.
 */
const uint16_t *miyoo_title_ipa_render_hd(int *out_w, int *out_h, int *out_pitch_px,
                                          int menu_sel);

#endif /* MIYOO_TITLE_IPA_H */
