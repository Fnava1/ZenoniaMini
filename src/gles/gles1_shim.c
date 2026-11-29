#include "gles/gles1_shim.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t GLenum;
typedef uint8_t  GLboolean;
typedef uint32_t GLbitfield;
typedef int32_t  GLint;
typedef int32_t  GLsizei;
typedef uint32_t GLuint;
typedef float    GLfloat;
typedef int32_t  GLfixed;
typedef void     GLvoid;

#define SOFTFP_ABI __attribute__((pcs("aapcs")))

#define MAX_TEX_SLOTS 16
#define GL_UNSIGNED_SHORT_5_6_5 0x8363

typedef struct {
    int allocated;
    int tex_w;
    int tex_h;
    int active_w;
    int active_h;
    uint16_t *pixels;
} GlTexSlot;

static struct {
    int draw_arrays_calls;
    int tex_image_calls;
    int tex_sub_calls;
    int clear_calls;
    GLuint next_tex_id;
    GLuint bound_tex;
    GlTexSlot textures[MAX_TEX_SLOTS];
} g_gl = { 0 };

void gles1_reset_frame_stats(void) {
    g_gl.draw_arrays_calls = 0;
    g_gl.tex_image_calls = 0;
    g_gl.tex_sub_calls = 0;
    g_gl.clear_calls = 0;
}

void gles1_print_frame_stats(int frame_idx) {
    fprintf(stderr,
            "[gles1_shim] Frame %d: clears=%d, texImage=%d, texSubImage=%d, drawArrays=%d\n",
            frame_idx, g_gl.clear_calls, g_gl.tex_image_calls,
            g_gl.tex_sub_calls, g_gl.draw_arrays_calls);
}

const uint16_t *gles1_get_frame_rgb565(int *out_w, int *out_h, int *out_pitch_px) {
    GLuint idx = g_gl.bound_tex;
    if (idx < MAX_TEX_SLOTS && g_gl.textures[idx].allocated && g_gl.textures[idx].pixels) {
        const GlTexSlot *t = &g_gl.textures[idx];
        *out_w = t->active_w > 0 ? t->active_w : t->tex_w;
        *out_h = t->active_h > 0 ? t->active_h : t->tex_h;
        *out_pitch_px = t->tex_w;
        return t->pixels;
    }
    *out_w = 0;
    *out_h = 0;
    *out_pitch_px = 0;
    return NULL;
}

static void shim_glActiveTexture(GLenum texture) { (void)texture; }
static void shim_glBindTexture(GLenum target, GLuint texture) {
    (void)target;
    if (texture < MAX_TEX_SLOTS) {
        g_gl.bound_tex = texture;
    }
}
static void shim_glClear(GLbitfield mask) { (void)mask; g_gl.clear_calls++; }
static void shim_glClearColorx(GLfixed r, GLfixed g, GLfixed b, GLfixed a) {
    (void)r; (void)g; (void)b; (void)a;
}
static void shim_glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type; (void)stride; (void)ptr;
}
static void shim_glDisable(GLenum cap) { (void)cap; }
static void shim_glDisableClientState(GLenum array) { (void)array; }
static void shim_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    (void)mode; (void)first; (void)count;
    g_gl.draw_arrays_calls++;
}
static void shim_glEnable(GLenum cap) { (void)cap; }
static void shim_glEnableClientState(GLenum array) { (void)array; }
static void shim_glGenTextures(GLsizei n, GLuint *textures) {
    if (g_gl.next_tex_id == 0) g_gl.next_tex_id = 1;
    for (GLsizei i = 0; i < n; i++) {
        textures[i] = g_gl.next_tex_id < MAX_TEX_SLOTS ? g_gl.next_tex_id++ : 1;
    }
}
static void shim_glHint(GLenum target, GLenum mode) { (void)target; (void)mode; }
static void shim_glLoadIdentity(void) {}
static void shim_glMatrixMode(GLenum mode) { (void)mode; }
static void shim_glNormalPointer(GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)type; (void)stride; (void)ptr;
}
SOFTFP_ABI static void shim_glOrthof(GLfloat left, GLfloat right, GLfloat bottom,
                                     GLfloat top, GLfloat zNear, GLfloat zFar) {
    (void)left; (void)right; (void)bottom; (void)top; (void)zNear; (void)zFar;
}
static void shim_glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type; (void)stride; (void)ptr;
}
SOFTFP_ABI static void shim_glTexEnvf(GLenum target, GLenum pname, GLfloat param) {
    (void)target; (void)pname; (void)param;
}
static void shim_glTexImage2D(GLenum target, GLint level, GLint internalformat,
                              GLsizei width, GLsizei height, GLint border,
                              GLenum format, GLenum type, const GLvoid *pixels) {
    (void)target; (void)level; (void)internalformat; (void)border;
    g_gl.tex_image_calls++;
    fprintf(stderr, "[gles1_shim] glTexImage2D(tex=%u, %dx%d, fmt=0x%x, type=0x%x)\n",
            g_gl.bound_tex, width, height, format, type);
    if (g_gl.bound_tex >= MAX_TEX_SLOTS || width <= 0 || height <= 0) return;
    if (width == 512 && height == 256) height = 512; /* allow 400x300 NATIVE mode */
    GlTexSlot *t = &g_gl.textures[g_gl.bound_tex];
    free(t->pixels);
    t->pixels = (uint16_t *)calloc((size_t)width * (size_t)height, sizeof(uint16_t));
    t->allocated = (t->pixels != NULL);
    t->tex_w = width;
    t->tex_h = height;
    t->active_w = width;
    t->active_h = height;
    if (pixels && t->pixels && type == GL_UNSIGNED_SHORT_5_6_5) {
        memcpy(t->pixels, pixels, (size_t)width * (size_t)height * sizeof(uint16_t));
    }
}
static void shim_glTexParameterx(GLenum target, GLenum pname, GLfixed param) {
    (void)target; (void)pname; (void)param;
}
static void shim_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                 GLsizei width, GLsizei height, GLenum format,
                                 GLenum type, const GLvoid *pixels) {
    (void)target; (void)level; (void)format;
    g_gl.tex_sub_calls++;
    static int last_w = 0, last_h = 0;
    if (width != last_w || height != last_h) {
        last_w = width; last_h = height;
        fprintf(stderr, "[gles1_shim] glTexSubImage2D(tex=%u, off=(%d,%d), %dx%d, type=0x%x)\n",
                g_gl.bound_tex, xoffset, yoffset, width, height, type);
    }
    if (g_gl.bound_tex >= MAX_TEX_SLOTS || !pixels || type != GL_UNSIGNED_SHORT_5_6_5) return;
    GlTexSlot *t = &g_gl.textures[g_gl.bound_tex];
    if (!t->allocated || !t->pixels) return;
    if (xoffset < 0 || yoffset < 0 ||
        xoffset + width > t->tex_w || yoffset + height > t->tex_h) {
        return;
    }

    t->active_w = xoffset + width;
    t->active_h = yoffset + height;

    const uint16_t *src = (const uint16_t *)pixels;
    for (int y = 0; y < height; y++) {
        memcpy(t->pixels + (yoffset + y) * t->tex_w + xoffset,
               src + y * width,
               (size_t)width * sizeof(uint16_t));
    }
}
static void shim_glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type; (void)stride; (void)ptr;
}
static void shim_glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    (void)x; (void)y; (void)width; (void)height;
}

typedef struct {
    const char *name;
    void *addr;
} GlSym;

static const GlSym g_gl_syms[] = {
    { "glActiveTexture", (void *)shim_glActiveTexture },
    { "glBindTexture", (void *)shim_glBindTexture },
    { "glClear", (void *)shim_glClear },
    { "glClearColorx", (void *)shim_glClearColorx },
    { "glColorPointer", (void *)shim_glColorPointer },
    { "glDisable", (void *)shim_glDisable },
    { "glDisableClientState", (void *)shim_glDisableClientState },
    { "glDrawArrays", (void *)shim_glDrawArrays },
    { "glEnable", (void *)shim_glEnable },
    { "glEnableClientState", (void *)shim_glEnableClientState },
    { "glGenTextures", (void *)shim_glGenTextures },
    { "glHint", (void *)shim_glHint },
    { "glLoadIdentity", (void *)shim_glLoadIdentity },
    { "glMatrixMode", (void *)shim_glMatrixMode },
    { "glNormalPointer", (void *)shim_glNormalPointer },
    { "glOrthof", (void *)shim_glOrthof },
    { "glTexCoordPointer", (void *)shim_glTexCoordPointer },
    { "glTexEnvf", (void *)shim_glTexEnvf },
    { "glTexImage2D", (void *)shim_glTexImage2D },
    { "glTexParameterx", (void *)shim_glTexParameterx },
    { "glTexSubImage2D", (void *)shim_glTexSubImage2D },
    { "glVertexPointer", (void *)shim_glVertexPointer },
    { "glViewport", (void *)shim_glViewport },
};

void *gles1_resolve_symbol(const char *name) {
    for (size_t i = 0; i < sizeof(g_gl_syms) / sizeof(g_gl_syms[0]); i++) {
        if (strcmp(g_gl_syms[i].name, name) == 0) {
            return g_gl_syms[i].addr;
        }
    }
    return NULL;
}
