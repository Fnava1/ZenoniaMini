#ifndef MIYOO_MENU_UX_H
#define MIYOO_MENU_UX_H

#include "loader/so_loader.h"
#include <stdint.h>

void miyoo_menu_ux_init(SoModule *mod);
void miyoo_menu_ux_reset_frame(void);
void miyoo_menu_ux_draw_overlay(uint16_t *rgb565, int w, int h, int pitch_px);

#endif
