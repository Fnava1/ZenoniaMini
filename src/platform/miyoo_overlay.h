#ifndef MIYOO_OVERLAY_H
#define MIYOO_OVERLAY_H

#include <stdint.h>

/* Renders a clean English Title / Main Menu overlay into the 400x240 RGB565
 * frame buffer when UIStatus is 1 (Press A) or 2 (Main Menu).
 */
void miyoo_overlay_draw(uint16_t *rgb565, int w, int h, int pitch_px,
                        int ui_status, int menu_sel);

#endif /* MIYOO_OVERLAY_H */
