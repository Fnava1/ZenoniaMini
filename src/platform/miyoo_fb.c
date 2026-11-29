#define _GNU_SOURCE
#include "platform/miyoo_fb.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#ifndef FBIO_WAITFORVSYNC
#define FBIO_WAITFORVSYNC _IOW('F', 0x20, uint32_t)
#endif

/* Precomputed RGB565 -> XRGB8888 LUT (65536 * 4 = 256 KB) */
static uint32_t g_rgb565_to_xrgb8888[65536];
static int g_lut_ready = 0;

/* Sharp Bilinear / LUT columns & rows cache */
typedef struct {
    uint16_t s0;
    uint16_t s1;
    uint8_t w0;
    uint8_t w1;
} ScaleEntry;

static ScaleEntry g_col_lut[800];
static ScaleEntry g_col_lut_rev[800];
static ScaleEntry g_row_lut[600];
static int g_cached_sw = 0, g_cached_sh = 0, g_cached_dw = 0, g_cached_dh = 0;
static int g_stretch_mode = 0;

/* Core 1 double-buffered async presenter */
#define STAGE_MAX_PIXELS (640 * 480)
typedef struct {
    uint16_t pixels[STAGE_MAX_PIXELS];
    int w, h;
    int show_cursor, cx, cy;
} StageFrame;

static StageFrame       g_stage[2];
static int              g_write_idx = 0;
static int              g_pending_idx = -1;
static int              g_pres_running = 0;
static MiyooFb         *g_pres_fb = NULL;
static pthread_t        g_pres_thread;
static pthread_mutex_t  g_pres_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t   g_pres_cond  = PTHREAD_COND_INITIALIZER;

static void pin_to_core(int core_id) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(core_id, &set);
    sched_setaffinity(0, sizeof(set), &set);
}

static void *presenter_thread_fn(void *arg) {
    (void)arg;
    pin_to_core(1);
    pthread_mutex_lock(&g_pres_mutex);
    while (g_pres_running) {
        while (g_pres_running && g_pending_idx < 0) {
            pthread_cond_wait(&g_pres_cond, &g_pres_mutex);
        }
        if (!g_pres_running) break;
        int idx = g_pending_idx;
        g_pending_idx = -1;
        pthread_mutex_unlock(&g_pres_mutex);

        const StageFrame *sf = &g_stage[idx];
        miyoo_fb_present_rgb565(g_pres_fb, sf->pixels, sf->w, sf->h, sf->w,
                                sf->show_cursor, sf->cx, sf->cy);

        pthread_mutex_lock(&g_pres_mutex);
    }
    pthread_mutex_unlock(&g_pres_mutex);
    return NULL;
}

void miyoo_fb_set_stretch(int stretch) {
    g_stretch_mode = stretch ? 1 : 0;
}

static void init_rgb565_lut(void) {
    if (g_lut_ready) return;
    for (uint32_t c = 0; c < 65536; c++) {
        uint32_t r = ((c >> 11) & 0x1FU);
        uint32_t g = ((c >> 5) & 0x3FU);
        uint32_t b = (c & 0x1FU);
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        g_rgb565_to_xrgb8888[c] = 0xFF000000U | (r << 16) | (g << 8) | b;
    }
    g_lut_ready = 1;
}

static void build_sharp_lut(ScaleEntry *lut, int src_dim, int dst_dim) {
    float scale = (float)dst_dim / (float)src_dim;
    for (int d = 0; d < dst_dim; d++) {
        float texel = ((float)d + 0.5f) * ((float)src_dim / (float)dst_dim) - 0.5f;
        int s0 = (int)texel;
        if (s0 < 0) s0 = 0;
        if (s0 >= src_dim - 1) s0 = src_dim - 1;
        int s1 = (s0 + 1 < src_dim) ? (s0 + 1) : s0;

        float frac = texel - (float)s0;
        float sharp = (frac - 0.5f) * scale + 0.5f;
        if (sharp < 0.0f) sharp = 0.0f;
        if (sharp > 1.0f) sharp = 1.0f;

        int w1 = (int)(sharp * 255.0f + 0.5f);
        int w0 = 255 - w1;
        lut[d].s0 = (uint16_t)s0;
        lut[d].s1 = (uint16_t)s1;
        lut[d].w0 = (uint8_t)w0;
        lut[d].w1 = (uint8_t)w1;
    }
}

static inline uint16_t lerp_rgb565(uint16_t c0, uint16_t c1, uint8_t w0, uint8_t w1) {
    if (w1 == 0) return c0;
    if (w0 == 0) return c1;
    uint32_t r = (((c0 >> 11) & 0x1FU) * w0 + ((c1 >> 11) & 0x1FU) * w1 + 128U) >> 8;
    uint32_t g = (((c0 >> 5) & 0x3FU) * w0 + ((c1 >> 5) & 0x3FU) * w1 + 128U) >> 8;
    uint32_t b = ((c0 & 0x1FU) * w0 + (c1 & 0x1FU) * w1 + 128U) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

int miyoo_fb_init(MiyooFb *fb) {
    memset(fb, 0, sizeof(*fb));
    fb->fd = -1;

    init_rgb565_lut();

    int fd = open("/dev/fb0", O_RDWR);
    if (fd < 0) {
        perror("[miyoo_fb] open /dev/fb0");
        return -1;
    }

    struct fb_fix_screeninfo finfo;
    struct fb_var_screeninfo vinfo;
    if (ioctl(fd, FBIOGET_FSCREENINFO, &finfo) != 0 ||
        ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) != 0) {
        perror("[miyoo_fb] ioctl FBIOGET");
        close(fd);
        return -1;
    }

    uint8_t *ptr = (uint8_t *)mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE,
                                   MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED) {
        perror("[miyoo_fb] mmap /dev/fb0");
        close(fd);
        return -1;
    }

    if (vinfo.xoffset != 0 || vinfo.yoffset != 0) {
        vinfo.xoffset = 0;
        vinfo.yoffset = 0;
        ioctl(fd, FBIOPAN_DISPLAY, &vinfo);
    }

    memset(ptr, 0, finfo.smem_len);

    fb->fd = fd;
    fb->ptr = ptr;
    fb->smem_len = finfo.smem_len;
    fb->xres = (int)vinfo.xres;
    fb->yres = (int)vinfo.yres;
    fb->bpp = (int)vinfo.bits_per_pixel;
    fb->stride_bytes = (int)finfo.line_length;
    fb->num_pages = (fb->yres > 0 && (int)vinfo.yres_virtual >= fb->yres * 2)
                  ? ((int)vinfo.yres_virtual / fb->yres) : 1;
    if (fb->num_pages > 3) fb->num_pages = 3;
    fb->page = (fb->num_pages > 1) ? 1 : 0;

    fprintf(stderr, "[miyoo_fb] /dev/fb0 %dx%d (virt %ux%u, pages=%d) %dbpp stride=%d smem=%u\n",
            fb->xres, fb->yres, vinfo.xres_virtual, vinfo.yres_virtual, fb->num_pages,
            fb->bpp, fb->stride_bytes, fb->smem_len);

    pin_to_core(0);
    g_pres_fb = fb;
    g_pending_idx = -1;
    g_write_idx = 0;
    g_pres_running = 1;
    if (pthread_create(&g_pres_thread, NULL, presenter_thread_fn, NULL) != 0) {
        g_pres_running = 0;
    }
    return 0;
}

void miyoo_fb_shutdown(MiyooFb *fb) {
    if (g_pres_running) {
        pthread_mutex_lock(&g_pres_mutex);
        g_pres_running = 0;
        pthread_cond_signal(&g_pres_cond);
        pthread_mutex_unlock(&g_pres_mutex);
        pthread_join(g_pres_thread, NULL);
        g_pres_fb = NULL;
    }
    if (fb->fd >= 0) {
        struct fb_var_screeninfo vinfo;
        if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
            if (vinfo.xoffset != 0 || vinfo.yoffset != 0) {
                vinfo.xoffset = 0;
                vinfo.yoffset = 0;
                ioctl(fb->fd, FBIOPAN_DISPLAY, &vinfo);
            }
        }
        if (fb->ptr && fb->ptr != MAP_FAILED) {
            munmap(fb->ptr, fb->smem_len);
        }
        close(fb->fd);
    }
    memset(fb, 0, sizeof(*fb));
    fb->fd = -1;
}

void miyoo_fb_present_rgb565(MiyooFb *fb, const uint16_t *src,
                              int src_w, int src_h, int src_pitch_px,
                              int show_cursor, int cx, int cy) {
    if (!fb || !fb->ptr || !src || src_w <= 0 || src_h <= 0) return;

    int dst_w, dst_h;
    if (g_stretch_mode) {
        dst_w = fb->xres;
        dst_h = fb->yres;
    } else {
        /* Preserve exact aspect ratio (no stretching) within panel dimensions */
        float sx = (float)fb->xres / (float)src_w;
        float sy = (float)fb->yres / (float)src_h;
        float scale = (sx < sy) ? sx : sy;

        dst_w = (int)((float)src_w * scale + 0.5f);
        dst_h = (int)((float)src_h * scale + 0.5f);
        if (dst_w > fb->xres) dst_w = fb->xres;
        if (dst_h > fb->yres) dst_h = fb->yres;
    }

    int off_x = (fb->xres - dst_w) / 2;
    int off_y = (fb->yres - dst_h) / 2;

    if (g_cached_sw != src_w || g_cached_sh != src_h ||
        g_cached_dw != dst_w || g_cached_dh != dst_h) {
        build_sharp_lut(g_col_lut, src_w, dst_w);
        for (int i = 0; i < dst_w; i++) {
            g_col_lut_rev[i] = g_col_lut[dst_w - 1 - i];
        }
        build_sharp_lut(g_row_lut, src_h, dst_h);
        if (dst_h < fb->yres || dst_w < fb->xres) {
            memset(fb->ptr, 0, (size_t)fb->num_pages * (size_t)fb->yres * (size_t)fb->stride_bytes);
        }
        g_cached_sw = src_w;
        g_cached_sh = src_h;
        g_cached_dw = dst_w;
        g_cached_dh = dst_h;
    }

    uint8_t *page_ptr = fb->ptr + (size_t)fb->page * (size_t)fb->yres * (size_t)fb->stride_bytes;

    if (fb->bpp == 32) {
        int stride_px = fb->stride_bytes / 4;
        uint32_t *dst_base = (uint32_t *)page_ptr;
        uint32_t line_buf[800];

        for (int dy = 0; dy < dst_h; dy++) {
            const ScaleEntry ry = g_row_lut[dy];
            const uint16_t *row0 = src + ry.s0 * src_pitch_px;
            const uint16_t *row1 = src + ry.s1 * src_pitch_px;

            /* Physical 180-degree panel rotation with sequential forward writes */
            int fb_y = (fb->yres - 1 - off_y) - dy;
            uint32_t *dst_row = dst_base + fb_y * stride_px + off_x;

            if (ry.w1 == 0) {
                for (int dx = 0; dx < dst_w; dx++) {
                    const ScaleEntry cx = g_col_lut_rev[dx];
                    uint16_t c = (cx.w1 == 0)
                        ? row0[cx.s0]
                        : lerp_rgb565(row0[cx.s0], row0[cx.s1], cx.w0, cx.w1);
                    line_buf[dx] = g_rgb565_to_xrgb8888[c];
                }
            } else {
                for (int dx = 0; dx < dst_w; dx++) {
                    const ScaleEntry cx = g_col_lut_rev[dx];
                    uint16_t top = (cx.w1 == 0)
                        ? row0[cx.s0]
                        : lerp_rgb565(row0[cx.s0], row0[cx.s1], cx.w0, cx.w1);
                    uint16_t bot = (cx.w1 == 0)
                        ? row1[cx.s0]
                        : lerp_rgb565(row1[cx.s0], row1[cx.s1], cx.w0, cx.w1);
                    uint16_t c = lerp_rgb565(top, bot, ry.w0, ry.w1);
                    line_buf[dx] = g_rgb565_to_xrgb8888[c];
                }
            }

            int dx = 0;
#ifdef __ARM_NEON
            for (; dx + 4 <= dst_w; dx += 4) {
                uint32x4_t v = vld1q_u32(line_buf + dx);
                vst1q_u32(dst_row + dx, v);
            }
#endif
            for (; dx < dst_w; dx++) {
                dst_row[dx] = line_buf[dx];
            }
        }
    } else if (fb->bpp == 16) {
        int stride_px = fb->stride_bytes / 2;
        uint16_t *dst_base = (uint16_t *)page_ptr;

        for (int dy = 0; dy < dst_h; dy++) {
            const ScaleEntry ry = g_row_lut[dy];
            const uint16_t *row0 = src + ry.s0 * src_pitch_px;
            const uint16_t *row1 = src + ry.s1 * src_pitch_px;

            int fb_y = (fb->yres - 1 - off_y) - dy;
            uint16_t *dst_row = dst_base + fb_y * stride_px + off_x;
            int fb_x_end = dst_w - 1;

            for (int dx = 0; dx < dst_w; dx++) {
                const ScaleEntry cx = g_col_lut[dx];
                uint16_t top = lerp_rgb565(row0[cx.s0], row0[cx.s1], cx.w0, cx.w1);
                uint16_t bot = lerp_rgb565(row1[cx.s0], row1[cx.s1], cx.w0, cx.w1);
                dst_row[fb_x_end - dx] = lerp_rgb565(top, bot, ry.w0, ry.w1);
            }
        }
    }

    /* Optional virtual touch cursor crosshair overlay (toggled with L2) */
    if (show_cursor && fb->bpp == 32) {
        int px = off_x + (cx * dst_w) / src_w;
        int py = off_y + (cy * dst_h) / src_h;
        int stride_px = fb->stride_bytes / 4;
        uint32_t *dst_base = (uint32_t *)page_ptr;
        for (int dy = -4; dy <= 4; dy++) {
            for (int dx = -4; dx <= 4; dx++) {
                if (dx != 0 && dy != 0) continue;
                int fx = (fb->xres - 1) - (px + dx);
                int fy = (fb->yres - 1) - (py + dy);
                if (fx >= 0 && fx < fb->xres && fy >= 0 && fy < fb->yres) {
                    uint32_t col = (dx == 0 && dy == 0) ? 0xFFFF0000U :
                                   ((dx == -4 || dx == 4 || dy == -4 || dy == 4) ? 0xFF000000U : 0xFFFFFFFFU);
                    dst_base[fy * stride_px + fx] = col;
                }
            }
        }
    }

    if (fb->num_pages > 1) {
        struct fb_var_screeninfo vinfo;
        if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
            vinfo.xoffset = 0;
            vinfo.yoffset = (uint32_t)(fb->page * fb->yres);
            ioctl(fb->fd, FBIOPAN_DISPLAY, &vinfo);
        }
        fb->page = (fb->page + 1) % fb->num_pages;
    }
}

void miyoo_fb_present_async(MiyooFb *fb, const uint16_t *src,
                            int src_w, int src_h, int src_pitch_px,
                            int show_cursor, int cx, int cy) {
    if (!g_pres_running || !src || src_w <= 0 || src_h <= 0 || src_w * src_h > STAGE_MAX_PIXELS) {
        miyoo_fb_present_rgb565(fb, src, src_w, src_h, src_pitch_px, show_cursor, cx, cy);
        return;
    }

    int idx = g_write_idx;
    StageFrame *sf = &g_stage[idx];
    if (src_pitch_px == src_w) {
        memcpy(sf->pixels, src, (size_t)src_w * (size_t)src_h * sizeof(uint16_t));
    } else {
        for (int y = 0; y < src_h; y++) {
            memcpy(sf->pixels + y * src_w, src + y * src_pitch_px, (size_t)src_w * sizeof(uint16_t));
        }
    }
    sf->w = src_w;
    sf->h = src_h;
    sf->show_cursor = show_cursor;
    sf->cx = cx;
    sf->cy = cy;

    pthread_mutex_lock(&g_pres_mutex);
    g_pending_idx = idx;
    g_write_idx = 1 - idx;
    pthread_cond_signal(&g_pres_cond);
    pthread_mutex_unlock(&g_pres_mutex);
}

uint64_t miyoo_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

void miyoo_pace_frame(uint64_t *next_frame_ns, uint64_t frame_period_ns) {
    *next_frame_ns += frame_period_ns;
    uint64_t now = miyoo_now_ns();
    if (now > *next_frame_ns + frame_period_ns * 2ULL) {
        *next_frame_ns = now;
        return;
    }
    /* Hybrid pacing: usleep only if > 12 ms remain (avoids CONFIG_HZ=100 10 ms oversleep) */
    if (*next_frame_ns > now + 12000000ULL) {
        uint64_t sleep_us = (*next_frame_ns - now - 10000000ULL) / 1000ULL;
        usleep((useconds_t)sleep_us);
    }
    while (miyoo_now_ns() < *next_frame_ns) {
        sched_yield();
    }
}
