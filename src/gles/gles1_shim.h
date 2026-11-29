#ifndef GLES1_SHIM_H
#define GLES1_SHIM_H

#include <stdint.h>

void *gles1_resolve_symbol(const char *name);
void gles1_reset_frame_stats(void);
void gles1_print_frame_stats(int frame_idx);

/* Returns pointer to the latest RGB565 frame uploaded via glTexSubImage2D/glTexImage2D */
const uint16_t *gles1_get_frame_rgb565(int *out_w, int *out_h, int *out_pitch_px);

#endif /* GLES1_SHIM_H */
