#include "platform/miyoo_title_ipa.h"
#include "apk/apk_reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

typedef struct {
    int w;
    int h;
    uint8_t *rgba; /* premultiplied or straight RGBA */
} RgbaImg;

static int g_loaded = 0;
static RgbaImg g_bg;
static RgbaImg g_logo;
static RgbaImg g_btn_nor[5];
static RgbaImg g_btn_sel[5];

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint8_t paeth(uint8_t a, uint8_t b, uint8_t c) {
    int p = (int)a + (int)b - (int)c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static int decode_png_rgba(const uint8_t *data, size_t sz, RgbaImg *out) {
    if (sz < 24 || memcmp(data, "\x89PNG\r\n\x1a\n", 8) != 0) return -1;
    int is_cgbi = (memcmp(data + 12, "CgBI", 4) == 0);

    size_t pos = 8;
    int w = 0, h = 0, bit_depth = 0, color_type = 0;
    uint8_t *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;

    while (pos + 12 <= sz) {
        uint32_t ln = read_be32(data + pos);
        const uint8_t *ctype = data + pos + 4;
        if (pos + 12 + ln > sz) break;
        const uint8_t *chunk = data + pos + 8;

        if (memcmp(ctype, "IHDR", 4) == 0 && ln >= 13) {
            w = (int)read_be32(chunk);
            h = (int)read_be32(chunk + 4);
            bit_depth = chunk[8];
            color_type = chunk[9];
        } else if (memcmp(ctype, "IDAT", 4) == 0 && ln > 0) {
            if (idat_len + ln > idat_cap) {
                idat_cap = (idat_cap ? idat_cap * 2 : 65536);
                while (idat_cap < idat_len + ln) idat_cap *= 2;
                idat = (uint8_t *)realloc(idat, idat_cap);
            }
            memcpy(idat + idat_len, chunk, ln);
            idat_len += ln;
        } else if (memcmp(ctype, "IEND", 4) == 0) {
            break;
        }
        pos += 12 + ln;
    }

    if (w <= 0 || h <= 0 || bit_depth != 8 || (color_type != 6 && color_type != 2) || !idat) {
        free(idat);
        return -1;
    }

    int bpp = (color_type == 6) ? 4 : 3;
    size_t stride = (size_t)w * (size_t)bpp + 1;
    size_t raw_sz = stride * (size_t)h;
    uint8_t *raw = (uint8_t *)malloc(raw_sz);
    if (!raw) { free(idat); return -1; }

    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    zs.next_in = idat;
    zs.avail_in = (uInt)idat_len;
    zs.next_out = raw;
    zs.avail_out = (uInt)raw_sz;
    if (inflateInit2(&zs, is_cgbi ? -MAX_WBITS : MAX_WBITS) != Z_OK) {
        free(raw); free(idat); return -1;
    }
    int zrc = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    free(idat);
    if (zrc != Z_STREAM_END && zrc != Z_OK) {
        free(raw); return -1;
    }

    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    uint8_t *prev = (uint8_t *)calloc((size_t)w * (size_t)bpp, 1);
    uint8_t *cur = (uint8_t *)malloc((size_t)w * (size_t)bpp);
    if (!rgba || !prev || !cur) {
        free(rgba); free(prev); free(cur); free(raw);
        return -1;
    }

    for (int y = 0; y < h; y++) {
        uint8_t ftype = raw[y * stride];
        const uint8_t *src = raw + y * stride + 1;
        size_t row_bytes = (size_t)w * (size_t)bpp;
        for (size_t i = 0; i < row_bytes; i++) {
            uint8_t a = (i >= (size_t)bpp) ? cur[i - bpp] : 0;
            uint8_t b = prev[i];
            uint8_t c = (i >= (size_t)bpp) ? prev[i - bpp] : 0;
            uint8_t v = src[i];
            if (ftype == 1) v = (uint8_t)(v + a);
            else if (ftype == 2) v = (uint8_t)(v + b);
            else if (ftype == 3) v = (uint8_t)(v + ((a + b) >> 1));
            else if (ftype == 4) v = (uint8_t)(v + paeth(a, b, c));
            cur[i] = v;
        }
        uint8_t *dst = rgba + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x++) {
            uint8_t r = cur[x * bpp + 0];
            uint8_t g = cur[x * bpp + 1];
            uint8_t b = cur[x * bpp + 2];
            uint8_t a = (bpp == 4) ? cur[x * bpp + 3] : 255;
            if (is_cgbi) { uint8_t t = r; r = b; b = t; }
            dst[x * 4 + 0] = r;
            dst[x * 4 + 1] = g;
            dst[x * 4 + 2] = b;
            dst[x * 4 + 3] = a;
        }
        memcpy(prev, cur, row_bytes);
    }

    free(prev);
    free(cur);
    free(raw);
    out->w = w;
    out->h = h;
    out->rgba = rgba;
    return 0;
}

static int load_ipa_png(ApkArchive *ipa, const char *name, RgbaImg *out) {
    char path[128];
    snprintf(path, sizeof(path), "Payload/zenonia3.app/%s", name);
    void *buf = NULL;
    size_t sz = 0;
    if (apk_read_file(ipa, path, &buf, &sz) != 0) return -1;
    int rc = decode_png_rgba((const uint8_t *)buf, sz, out);
    free(buf);
    return rc;
}

int miyoo_title_ipa_init(const char *ipa_path) {
    ApkArchive ipa;
    if (apk_open(&ipa, ipa_path) != 0) return -1;

    static const char *const k_nor[5] = {
        "ui_menu_continue.png", "ui_menu_newgame.png",
        "ui_menu_options.png", "ui_menu_help.png", "ui_menu_about.png"
    };
    static const char *const k_sel[5] = {
        "ui_menu_continue_click.png", "ui_menu_newgame_click.png",
        "ui_menu_options_click.png", "ui_menu_help_click.png", "ui_menu_about_click.png"
    };

    if (load_ipa_png(&ipa, "ui_title_bg.png", &g_bg) != 0 ||
        load_ipa_png(&ipa, "ui_title_logo5.png", &g_logo) != 0) {
        apk_close(&ipa);
        miyoo_title_ipa_shutdown();
        return -1;
    }
    for (int i = 0; i < 5; i++) {
        load_ipa_png(&ipa, k_nor[i], &g_btn_nor[i]);
        load_ipa_png(&ipa, k_sel[i], &g_btn_sel[i]);
    }
    apk_close(&ipa);
    g_loaded = 1;
    fprintf(stderr, "[miyoo_title_ipa] Loaded official title/menu PNGs from %s\n", ipa_path);
    return 0;
}

void miyoo_title_ipa_shutdown(void) {
    free(g_bg.rgba); g_bg.rgba = NULL;
    free(g_logo.rgba); g_logo.rgba = NULL;
    for (int i = 0; i < 5; i++) {
        free(g_btn_nor[i].rgba); g_btn_nor[i].rgba = NULL;
        free(g_btn_sel[i].rgba); g_btn_sel[i].rgba = NULL;
    }
    g_loaded = 0;
}

static void blit_bilinear_rgba(uint16_t *fb, int fw, int fh, int stride_px,
                               const RgbaImg *img, int dx, int dy, int dw, int dh) {
    if (!img || !img->rgba || dw <= 0 || dh <= 0) return;
    for (int y = 0; y < dh; y++) {
        int py = dy + y;
        if (py < 0 || py >= fh) continue;
        float fy = ((float)y + 0.5f) * (float)img->h / (float)dh - 0.5f;
        if (fy < 0.0f) fy = 0.0f;
        int y0 = (int)fy;
        int y1 = (y0 + 1 < img->h) ? y0 + 1 : y0;
        int wy = (int)((fy - (float)y0) * 256.0f);
        int iwy = 256 - wy;
        const uint8_t *r0 = img->rgba + y0 * img->w * 4;
        const uint8_t *r1 = img->rgba + y1 * img->w * 4;
        uint16_t *drow = fb + py * stride_px;

        for (int x = 0; x < dw; x++) {
            int px = dx + x;
            if (px < 0 || px >= fw) continue;
            float fx = ((float)x + 0.5f) * (float)img->w / (float)dw - 0.5f;
            if (fx < 0.0f) fx = 0.0f;
            int x0 = (int)fx;
            int x1 = (x0 + 1 < img->w) ? x0 + 1 : x0;
            int wx = (int)((fx - (float)x0) * 256.0f);
            int iwx = 256 - wx;

            const uint8_t *p00 = r0 + x0 * 4;
            const uint8_t *p01 = r0 + x1 * 4;
            const uint8_t *p10 = r1 + x0 * 4;
            const uint8_t *p11 = r1 + x1 * 4;

            int w00 = iwx * iwy;
            int w01 = wx * iwy;
            int w10 = iwx * wy;
            int w11 = wx * wy;

            uint8_t a = (uint8_t)((p00[3]*w00 + p01[3]*w01 + p10[3]*w10 + p11[3]*w11) >> 16);
            if (a < 8) continue;
            uint8_t r = (uint8_t)((p00[0]*w00 + p01[0]*w01 + p10[0]*w10 + p11[0]*w11) >> 16);
            uint8_t g = (uint8_t)((p00[1]*w00 + p01[1]*w01 + p10[1]*w10 + p11[1]*w11) >> 16);
            uint8_t b = (uint8_t)((p00[2]*w00 + p01[2]*w01 + p10[2]*w10 + p11[2]*w11) >> 16);

            if (a >= 248) {
                drow[px] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            } else {
                uint16_t dp = drow[px];
                uint8_t dr = (uint8_t)(((dp >> 11) & 0x1f) << 3);
                uint8_t dg = (uint8_t)(((dp >> 5) & 0x3f) << 2);
                uint8_t db = (uint8_t)((dp & 0x1f) << 3);
                r = (uint8_t)((r * a + dr * (255 - a)) / 255);
                g = (uint8_t)((g * a + dg * (255 - a)) / 255);
                b = (uint8_t)((b * a + db * (255 - a)) / 255);
                drow[px] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            }
        }
    }
}

static uint16_t g_hd_fb[640 * 480];

int miyoo_title_ipa_is_loaded(void) {
    return g_loaded;
}

const uint16_t *miyoo_title_ipa_render_hd(int *out_w, int *out_h, int *out_pitch_px,
                                          int menu_sel) {
    if (!g_loaded) return NULL;
    const int w = 640, h = 480;

    /* 480x320 -> 640x480 bilinear fill, native 418x172 logo, native 82x61 buttons */
    blit_bilinear_rgba(g_hd_fb, w, h, w, &g_bg, 0, 0, w, h);
    blit_bilinear_rgba(g_hd_fb, w, h, w, &g_logo, (w - g_logo.w) / 2, 16, g_logo.w, g_logo.h);

    int sel = ((menu_sel % 6) + 6) % 6;
    if (sel >= 5) sel = 4;
    int bw = 82, bh = 61, gap = 22;
    int total_w = 5 * bw + 4 * gap;
    int start_x = (w - total_w) / 2;
    int by = h - bh - 34;
    for (int i = 0; i < 5; i++) {
        const RgbaImg *btn = (i == sel) ? &g_btn_sel[i] : &g_btn_nor[i];
        blit_bilinear_rgba(g_hd_fb, w, h, w, btn, start_x + i * (bw + gap), by, bw, bh);
    }

    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    if (out_pitch_px) *out_pitch_px = w;
    return g_hd_fb;
}
