#ifndef MIYOO_FB_H
#define MIYOO_FB_H

#include <stdint.h>

typedef struct {
    int fd;
    uint8_t *ptr;
    uint32_t smem_len;
    int xres;
    int yres;
    int bpp;
    int stride_bytes;
    int num_pages;
    int page;
} MiyooFb;

int miyoo_fb_init(MiyooFb *fb);
void miyoo_fb_shutdown(MiyooFb *fb);

/* Presents a 16-bit RGB565 source buffer (src_w x src_h, pitch in pixels)
 * centered and aspect-ratio-preserved (zero stretching) with 180-deg rotation. */
void miyoo_fb_set_stretch(int stretch);
void miyoo_fb_present_rgb565(MiyooFb *fb, const uint16_t *src,
                              int src_w, int src_h, int src_pitch_px,
                              int show_cursor, int cx, int cy);
void miyoo_fb_present_async(MiyooFb *fb, const uint16_t *src,
                            int src_w, int src_h, int src_pitch_px,
                            int show_cursor, int cx, int cy);

void miyoo_pace_frame(uint64_t *next_frame_ns, uint64_t frame_period_ns);
uint64_t miyoo_now_ns(void);

#endif /* MIYOO_FB_H */
