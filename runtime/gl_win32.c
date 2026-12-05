/*
 * Native OpenGL ES 2.0 -> ANGLE GLESv2 bridge for Fast Five: The Movie HD.
 *
 * Includes software compressed-texture decoders for desktop ANGLE D3D11:
 *   - PowerVR PVRTC 4BPP / 2BPP RGB & RGBA (0x8C00..0x8C03)
 *   - ETC1 RGB8 (0x8D64)
 *   - S3TC DXT1/DXT3/DXT5 (0x83F0..0x83F3)
 *   - Qualcomm ATC RGB/RGBA (0x8C92, 0x8C93, 0x87EE)
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"
#include "mem.h"
#include "platform.h"
#include "resolution.h"
#include "video.h"

#ifndef APIENTRY
#ifdef _WIN32
#define APIENTRY __stdcall
#else
#define APIENTRY
#endif
#endif

typedef uint32_t GLenum;
typedef uint32_t GLbitfield;
typedef uint32_t GLuint;
typedef int32_t  GLint;
typedef int32_t  GLsizei;
typedef uint8_t  GLboolean;
typedef float    GLfloat;
typedef float    GLclampf;
typedef char     GLchar;

#define GL_TRUE                           1u
#define GL_FALSE                          0u
#define GL_RGB                            0x1907u
#define GL_RGBA                           0x1908u
#define GL_BGR_EXT                        0x80E0u
#define GL_BGRA_EXT                       0x80E1u
#define GL_UNSIGNED_BYTE                  0x1401u
#define GL_UNPACK_ALIGNMENT               0x0CF5u
#define GL_BUFFER_SIZE                    0x8764u
#define GL_ELEMENT_ARRAY_BUFFER_BINDING   0x8895u
#define GL_FRAMEBUFFER_ENUM               0x8D40u
#define GL_SCISSOR_TEST_ENUM              0x0C11u
#define GL_TEXTURE_2D_ENUM                0x0DE1u
#define GL_TEXTURE_MIN_FILTER_ENUM        0x2801u
#define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FEu
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FFu
#define MAX_GL_OBJECTS                    4096u

/* Compressed texture formats */
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT   0x83F0u
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT  0x83F1u
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT  0x83F2u
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT  0x83F3u
#define GL_ETC1_RGB8_OES                  0x8D64u
#define GL_ATC_RGB_AMD                    0x8C92u
#define GL_ATC_RGBA_EXPLICIT_ALPHA_AMD    0x8C93u
#define GL_ATC_RGBA_INTERPOLATED_ALPHA_AMD 0x87EEu
#define GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG  0x8C00u
#define GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG  0x8C01u
#define GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG 0x8C02u
#define GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG 0x8C03u

#define ADDR_GL_STR_BASE 0x00919000u

uint32_t guest_malloc(uint32_t n);
void     guest_free(uint32_t p);

static int     g_procs_init = 0;
static GLuint  g_bound_fbo = 0u;
static GLint   g_unpack_alignment = 4;
static GLfloat g_last_clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
static char   *g_shader_src[MAX_GL_OBJECTS];
static GLuint  g_prog_shaders[MAX_GL_OBJECTS][8];
static int     g_prog_shader_count[MAX_GL_OBJECTS];
static uint8_t g_program_exists[MAX_GL_OBJECTS];

uint32_t gl_bridge_bound_fbo(void) { return g_bound_fbo; }
static int     g_init_eng_w = 0;
static int     g_init_eng_h = 0;
static GLuint  g_cur_prog   = 0u;
static uint8_t g_prog_is_2d_ortho[MAX_GL_OBJECTS];
void gl_bridge_set_engine_size(int w, int h) {
    if (g_init_eng_w == 0 && w > 0 && h > 0) {
        g_init_eng_w = w;
        g_init_eng_h = h;
    }
}
void gl_bridge_get_engine_size(int *w_out, int *h_out) {
    if (w_out) *w_out = g_init_eng_w;
    if (h_out) *h_out = g_init_eng_h;
}
static GLint   g_last_scissor[4] = {0, 0, 1920, 1080};
static GLint   g_guest_vp[4]     = {0, 0, 1920, 1080};
static int     g_guest_vp_valid  = 0;
static GLint   g_guest_sc[4]     = {0, 0, 1920, 1080};
static int     g_guest_sc_valid  = 0;
static int     g_scissor_enabled = 0;
static GLfloat g_max_anisotropy = 1.0f;

static void (APIENTRY *p_glActiveTexture)(GLenum);
static void (APIENTRY *p_glAttachShader)(GLuint, GLuint);
static void (APIENTRY *p_glBindAttribLocation)(GLuint, GLuint, const GLchar *);
static void (APIENTRY *p_glBindBuffer)(GLenum, GLuint);
static void (APIENTRY *p_glBindFramebuffer)(GLenum, GLuint);
static void (APIENTRY *p_glBindRenderbuffer)(GLenum, GLuint);
static void (APIENTRY *p_glBindTexture)(GLenum, GLuint);
static void (APIENTRY *p_glBlendColor)(GLclampf, GLclampf, GLclampf, GLclampf);
static void (APIENTRY *p_glBlendEquation)(GLenum);
static void (APIENTRY *p_glBlendFunc)(GLenum, GLenum);
static void (APIENTRY *p_glBufferData)(GLenum, ptrdiff_t, const void *, GLenum);
static void (APIENTRY *p_glBufferSubData)(GLenum, ptrdiff_t, ptrdiff_t, const void *);
static GLenum (APIENTRY *p_glCheckFramebufferStatus)(GLenum);
static void (APIENTRY *p_glClear)(GLbitfield);
static void (APIENTRY *p_glClearColor)(GLclampf, GLclampf, GLclampf, GLclampf);
static void (APIENTRY *p_glClearDepthf)(GLclampf);
static void (APIENTRY *p_glClearStencil)(GLint);
static void (APIENTRY *p_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
static void (APIENTRY *p_glCompileShader)(GLuint);
static void (APIENTRY *p_glCompressedTexImage2D)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *);
static void (APIENTRY *p_glCompressedTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const void *);
static void (APIENTRY *p_glCopyTexSubImage2D)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei);
static GLuint (APIENTRY *p_glCreateProgram)(void);
static GLuint (APIENTRY *p_glCreateShader)(GLenum);
static void (APIENTRY *p_glCullFace)(GLenum);
static void (APIENTRY *p_glDeleteBuffers)(GLsizei, const GLuint *);
static void (APIENTRY *p_glDeleteFramebuffers)(GLsizei, const GLuint *);
static void (APIENTRY *p_glDeleteProgram)(GLuint);
static void (APIENTRY *p_glDeleteRenderbuffers)(GLsizei, const GLuint *);
static void (APIENTRY *p_glDeleteShader)(GLuint);
static void (APIENTRY *p_glDeleteTextures)(GLsizei, const GLuint *);
static void (APIENTRY *p_glDepthFunc)(GLenum);
static void (APIENTRY *p_glDepthMask)(GLboolean);
static void (APIENTRY *p_glDepthRangef)(GLclampf, GLclampf);
static void (APIENTRY *p_glDisable)(GLenum);
static void (APIENTRY *p_glDisableVertexAttribArray)(GLuint);
static void (APIENTRY *p_glDrawArrays)(GLenum, GLint, GLsizei);
static void (APIENTRY *p_glDrawElements)(GLenum, GLsizei, GLenum, const void *);
static void (APIENTRY *p_glEnable)(GLenum);
static void (APIENTRY *p_glEnableVertexAttribArray)(GLuint);
static void (APIENTRY *p_glFlush)(void);
static void (APIENTRY *p_glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
static void (APIENTRY *p_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
static void (APIENTRY *p_glFrontFace)(GLenum);
static void (APIENTRY *p_glGenBuffers)(GLsizei, GLuint *);
static void (APIENTRY *p_glGenFramebuffers)(GLsizei, GLuint *);
static void (APIENTRY *p_glGenRenderbuffers)(GLsizei, GLuint *);
static void (APIENTRY *p_glGenTextures)(GLsizei, GLuint *);
static void (APIENTRY *p_glGenerateMipmap)(GLenum);
static void (APIENTRY *p_glGetActiveAttrib)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *);
static void (APIENTRY *p_glGetActiveUniform)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *);
static GLint (APIENTRY *p_glGetAttribLocation)(GLuint, const GLchar *);
static void (APIENTRY *p_glGetBufferParameteriv)(GLenum, GLenum, GLint *);
static GLenum (APIENTRY *p_glGetError)(void);
static void (APIENTRY *p_glGetFloatv)(GLenum, GLfloat *);
static void (APIENTRY *p_glGetIntegerv)(GLenum, GLint *);
static void (APIENTRY *p_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (APIENTRY *p_glGetProgramiv)(GLuint, GLenum, GLint *);
static void (APIENTRY *p_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (APIENTRY *p_glGetShaderSource)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (APIENTRY *p_glGetShaderiv)(GLuint, GLenum, GLint *);
static const uint8_t *(APIENTRY *p_glGetString)(GLenum);
static GLint (APIENTRY *p_glGetUniformLocation)(GLuint, const GLchar *);
static void (APIENTRY *p_glLineWidth)(GLfloat);
static void (APIENTRY *p_glLinkProgram)(GLuint);
static void (APIENTRY *p_glPixelStorei)(GLenum, GLint);
static void (APIENTRY *p_glPolygonOffset)(GLfloat, GLfloat);
static void (APIENTRY *p_glReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static void (APIENTRY *p_glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
static void (APIENTRY *p_glSampleCoverage)(GLclampf, GLboolean);
static void (APIENTRY *p_glScissor)(GLint, GLint, GLsizei, GLsizei);
static void (APIENTRY *p_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
static void (APIENTRY *p_glStencilFunc)(GLenum, GLint, GLuint);
static void (APIENTRY *p_glStencilMask)(GLuint);
static void (APIENTRY *p_glStencilOp)(GLenum, GLenum, GLenum);
static void (APIENTRY *p_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
static void (APIENTRY *p_glTexParameterf)(GLenum, GLenum, GLfloat);
static void (APIENTRY *p_glTexParameteri)(GLenum, GLenum, GLint);
static void (APIENTRY *p_glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
static void (APIENTRY *p_glUniform1f)(GLint, GLfloat);
static void (APIENTRY *p_glUniform1fv)(GLint, GLsizei, const GLfloat *);
static void (APIENTRY *p_glUniform1i)(GLint, GLint);
static void (APIENTRY *p_glUniform1iv)(GLint, GLsizei, const GLint *);
static void (APIENTRY *p_glUniform2fv)(GLint, GLsizei, const GLfloat *);
static void (APIENTRY *p_glUniform2iv)(GLint, GLsizei, const GLint *);
static void (APIENTRY *p_glUniform3fv)(GLint, GLsizei, const GLfloat *);
static void (APIENTRY *p_glUniform3iv)(GLint, GLsizei, const GLint *);
static void (APIENTRY *p_glUniform4fv)(GLint, GLsizei, const GLfloat *);
static void (APIENTRY *p_glUniform4iv)(GLint, GLsizei, const GLint *);
static void (APIENTRY *p_glUniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat *);
static void (APIENTRY *p_glUseProgram)(GLuint);
static void (APIENTRY *p_glVertexAttrib4f)(GLuint, GLfloat, GLfloat, GLfloat, GLfloat);
static void (APIENTRY *p_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
static void (APIENTRY *p_glViewport)(GLint, GLint, GLsizei, GLsizei);

static void gl_init_procs(void) {
    if (g_procs_init) return;
    g_procs_init = 1;
#define LOAD(fn) do { void *fp = platform_gl_proc(#fn); memcpy(&p_##fn, &fp, sizeof(fp)); } while (0)
    LOAD(glActiveTexture);
    LOAD(glAttachShader);
    LOAD(glBindAttribLocation);
    LOAD(glBindBuffer);
    LOAD(glBindFramebuffer);
    LOAD(glBindRenderbuffer);
    LOAD(glBindTexture);
    LOAD(glBlendColor);
    LOAD(glBlendEquation);
    LOAD(glBlendFunc);
    LOAD(glBufferData);
    LOAD(glBufferSubData);
    LOAD(glCheckFramebufferStatus);
    LOAD(glClear);
    LOAD(glClearColor);
    LOAD(glClearDepthf);
    LOAD(glClearStencil);
    LOAD(glColorMask);
    LOAD(glCompileShader);
    LOAD(glCompressedTexImage2D);
    LOAD(glCompressedTexSubImage2D);
    LOAD(glCopyTexSubImage2D);
    LOAD(glCreateProgram);
    LOAD(glCreateShader);
    LOAD(glCullFace);
    LOAD(glDeleteBuffers);
    LOAD(glDeleteFramebuffers);
    LOAD(glDeleteProgram);
    LOAD(glDeleteRenderbuffers);
    LOAD(glDeleteShader);
    LOAD(glDeleteTextures);
    LOAD(glDepthFunc);
    LOAD(glDepthMask);
    LOAD(glDepthRangef);
    LOAD(glDisable);
    LOAD(glDisableVertexAttribArray);
    LOAD(glDrawArrays);
    LOAD(glDrawElements);
    LOAD(glEnable);
    LOAD(glEnableVertexAttribArray);
    LOAD(glFlush);
    LOAD(glFramebufferRenderbuffer);
    LOAD(glFramebufferTexture2D);
    LOAD(glFrontFace);
    LOAD(glGenBuffers);
    LOAD(glGenFramebuffers);
    LOAD(glGenRenderbuffers);
    LOAD(glGenTextures);
    LOAD(glGenerateMipmap);
    LOAD(glGetActiveAttrib);
    LOAD(glGetActiveUniform);
    LOAD(glGetAttribLocation);
    LOAD(glGetBufferParameteriv);
    LOAD(glGetError);
    LOAD(glGetFloatv);
    LOAD(glGetIntegerv);
    LOAD(glGetProgramInfoLog);
    LOAD(glGetProgramiv);
    LOAD(glGetShaderInfoLog);
    LOAD(glGetShaderSource);
    LOAD(glGetShaderiv);
    LOAD(glGetString);
    LOAD(glGetUniformLocation);
    LOAD(glLineWidth);
    LOAD(glLinkProgram);
    LOAD(glPixelStorei);
    LOAD(glPolygonOffset);
    LOAD(glReadPixels);
    LOAD(glRenderbufferStorage);
    LOAD(glSampleCoverage);
    LOAD(glScissor);
    LOAD(glShaderSource);
    LOAD(glStencilFunc);
    LOAD(glStencilMask);
    LOAD(glStencilOp);
    LOAD(glTexImage2D);
    LOAD(glTexParameterf);
    LOAD(glTexParameteri);
    LOAD(glTexSubImage2D);
    LOAD(glUniform1f);
    LOAD(glUniform1fv);
    LOAD(glUniform1i);
    LOAD(glUniform1iv);
    LOAD(glUniform2fv);
    LOAD(glUniform2iv);
    LOAD(glUniform3fv);
    LOAD(glUniform3iv);
    LOAD(glUniform4fv);
    LOAD(glUniform4iv);
    LOAD(glUniformMatrix4fv);
    LOAD(glUseProgram);
    LOAD(glVertexAttrib4f);
    LOAD(glVertexAttribPointer);
    LOAD(glViewport);
#undef LOAD

    if (p_glGetFloatv) {
        GLfloat maxa = 1.0f;
        p_glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxa);
        if (maxa >= 1.0f && maxa <= 32.0f) g_max_anisotropy = maxa;
    }
}

static inline float f32_bits(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline void *gptr(uint8_t *m, uint32_t a, uint32_t n) {
    if (!a) return NULL;
    if (!guest_ok(a, n)) { guest_fault(a, 0); return NULL; }
    return m + a;
}

/* =========================================================================
 * Software PVRTC 4bpp / 2bpp (0x8C00..0x8C03) Decoder
 * Reference: Imagination Technologies / PowerVR PVRTC1 specification
 * ========================================================================= */
static uint32_t pvrtc_twiddle_uv(uint32_t x_size, uint32_t y_size, uint32_t x, uint32_t y) {
    uint32_t min_dim = x_size < y_size ? x_size : y_size;
    uint32_t max_val = x_size < y_size ? y : x;
    uint32_t twiddled = 0;
    uint32_t src_bit = 1u;
    uint32_t dst_bit = 1u;
    int shift_cnt = 0;
    while (src_bit < min_dim) {
        if (y & src_bit) twiddled |= dst_bit;
        if (x & src_bit) twiddled |= (dst_bit << 1);
        src_bit <<= 1;
        dst_bit <<= 2;
        shift_cnt++;
    }
    max_val >>= shift_cnt;
    twiddled |= (max_val << (2 * shift_cnt));
    return twiddled;
}

typedef struct { int32_t r, g, b, a; } PvrtcColor;

static int32_t wrap_pow2(int32_t v, int32_t dim) {
    return v & (dim - 1);
}

static uint8_t clamp_u8(int32_t v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static uint8_t *decode_pvrtc_rgba(GLenum fmt, int w, int h, const uint8_t *src, int src_size, int *out_has_alpha) {
    int is_2bpp = (fmt == GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG || fmt == GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG);
    int has_alpha = (fmt == GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG || fmt == GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG);
    *out_has_alpha = has_alpha;

    int bw = is_2bpp ? 8 : 4;
    int bh = 4;
    int min_w = is_2bpp ? 16 : 8;
    int min_h = 8;
    int tex_w = w < min_w ? min_w : w;
    int tex_h = h < min_h ? min_h : h;
    int p2w = 1; while (p2w < tex_w) p2w <<= 1;
    int p2h = 1; while (p2h < tex_h) p2h <<= 1;
    tex_w = p2w;
    tex_h = p2h;

    int nbx = tex_w / bw;
    int nby = tex_h / bh;
    if (nbx < 2) nbx = 2;
    if (nby < 2) nby = 2;

    int needed = nbx * nby * 8;
    if (src_size < needed) return NULL;

    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!rgba) return NULL;

    #define PVR_BLK_WORD(bx_, by_, mod_out, col_out) do { \
        uint32_t tw = pvrtc_twiddle_uv((uint32_t)nbx, (uint32_t)nby, (uint32_t)wrap_pow2((bx_), nbx), (uint32_t)wrap_pow2((by_), nby)); \
        const uint8_t *bp = src + tw * 8u; \
        (mod_out) = (uint32_t)bp[0] | ((uint32_t)bp[1] << 8) | ((uint32_t)bp[2] << 16) | ((uint32_t)bp[3] << 24); \
        (col_out) = (uint32_t)bp[4] | ((uint32_t)bp[5] << 8) | ((uint32_t)bp[6] << 16) | ((uint32_t)bp[7] << 24); \
    } while (0)

    static const int32_t k_rep_weights[4] = { 0, 3, 5, 8 };
    static const int32_t k_punch_weights[4] = { 0, 4, 4, 8 };

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int bx0 = (x - bw / 2) >> (is_2bpp ? 3 : 2);
            int by0 = (y - bh / 2) >> 2;
            int bx1 = bx0 + 1;
            int by1 = by0 + 1;

            int fx = (x - bw / 2) & (bw - 1);
            int fy = (y - bh / 2) & (bh - 1);

            uint32_t m00, c00, m10, c10, m01, c01, m11, c11;
            PVR_BLK_WORD(bx0, by0, m00, c00);
            PVR_BLK_WORD(bx1, by0, m10, c10);
            PVR_BLK_WORD(bx0, by1, m01, c01);
            PVR_BLK_WORD(bx1, by1, m11, c11);
            (void)m00; (void)m10; (void)m01; (void)m11;

            PvrtcColor a00, a10, a01, a11, b00, b10, b01, b11;

            #define UNPACK_A(cw, out) do { \
                if ((cw) & 0x8000u) { \
                    uint32_t r = ((cw) >> 10) & 31u, g = ((cw) >> 5) & 31u, b = ((cw) >> 1) & 15u; \
                    (out).r = (int32_t)((r << 3) | (r >> 2)); \
                    (out).g = (int32_t)((g << 3) | (g >> 2)); \
                    (out).b = (int32_t)((b << 4) | b); \
                    (out).a = 255; \
                } else { \
                    uint32_t a = ((cw) >> 12) & 7u, r = ((cw) >> 8) & 15u, g = ((cw) >> 4) & 15u, b = ((cw) >> 1) & 7u; \
                    (out).a = (int32_t)((a << 5) | (a << 2) | (a >> 1)); \
                    (out).r = (int32_t)((r << 4) | r); \
                    (out).g = (int32_t)((g << 4) | g); \
                    (out).b = (int32_t)((b << 5) | (b << 2) | (b >> 1)); \
                } \
            } while (0)
            #define UNPACK_B(cw, out) do { \
                uint32_t hi = (cw) >> 16; \
                if (hi & 0x8000u) { \
                    uint32_t r = (hi >> 10) & 31u, g = (hi >> 5) & 31u, b = hi & 31u; \
                    (out).r = (int32_t)((r << 3) | (r >> 2)); \
                    (out).g = (int32_t)((g << 3) | (g >> 2)); \
                    (out).b = (int32_t)((b << 3) | (b >> 2)); \
                    (out).a = 255; \
                } else { \
                    uint32_t a = (hi >> 12) & 7u, r = (hi >> 8) & 15u, g = (hi >> 4) & 15u, b = hi & 15u; \
                    (out).a = (int32_t)((a << 5) | (a << 2) | (a >> 1)); \
                    (out).r = (int32_t)((r << 4) | r); \
                    (out).g = (int32_t)((g << 4) | g); \
                    (out).b = (int32_t)((b << 4) | b); \
                } \
            } while (0)

            UNPACK_A(c00, a00); UNPACK_A(c10, a10); UNPACK_A(c01, a01); UNPACK_A(c11, a11);
            UNPACK_B(c00, b00); UNPACK_B(c10, b10); UNPACK_B(c01, b01); UNPACK_B(c11, b11);
            #undef UNPACK_A
            #undef UNPACK_B

            int32_t u = fx, v = fy;
            int32_t nu = bw - u, nv = bh - v;
            int32_t area = bw * bh;

            PvrtcColor ca, cb;
            ca.r = (a00.r * nu * nv + a10.r * u * nv + a01.r * nu * v + a11.r * u * v) / area;
            ca.g = (a00.g * nu * nv + a10.g * u * nv + a01.g * nu * v + a11.g * u * v) / area;
            ca.b = (a00.b * nu * nv + a10.b * u * nv + a01.b * nu * v + a11.b * u * v) / area;
            ca.a = (a00.a * nu * nv + a10.a * u * nv + a01.a * nu * v + a11.a * u * v) / area;

            cb.r = (b00.r * nu * nv + b10.r * u * nv + b01.r * nu * v + b11.r * u * v) / area;
            cb.g = (b00.g * nu * nv + b10.g * u * nv + b01.g * nu * v + b11.g * u * v) / area;
            cb.b = (b00.b * nu * nv + b10.b * u * nv + b01.b * nu * v + b11.b * u * v) / area;
            cb.a = (b00.a * nu * nv + b10.a * u * nv + b01.a * nu * v + b11.a * u * v) / area;

            int cbx = x / bw;
            int cby = y / bh;
            uint32_t mc, cc;
            PVR_BLK_WORD(cbx, cby, mc, cc);
            int lx = x & (bw - 1);
            int ly = y & (bh - 1);
            int mod_mode = (int)(cc & 1u);
            int32_t mod_val = 0;
            int punchthrough = 0;

            if (!is_2bpp) {
                uint32_t idx = (mc >> (2 * (ly * 4 + lx))) & 3u;
                mod_val = mod_mode ? k_punch_weights[idx] : k_rep_weights[idx];
                if (mod_mode && idx == 2u) punchthrough = 1;
            } else {
                if (!mod_mode) {
                    uint32_t bit = (mc >> (ly * 8 + lx)) & 1u;
                    mod_val = bit ? 8 : 0;
                } else {
                    if (((lx ^ ly) & 1) == 0) {
                        uint32_t idx = (mc >> ((ly * 8 + lx) & ~1)) & 3u;
                        mod_val = k_rep_weights[idx];
                    } else {
                        int32_t sum = 0, cnt = 0;
                        const int dx[4] = {-1, 1, 0, 0}, dy[4] = {0, 0, -1, 1};
                        for (int k = 0; k < 4; k++) {
                            int nx = x + dx[k], ny = y + dy[k];
                            uint32_t nmc, ncc;
                            PVR_BLK_WORD(nx >> 3, ny >> 2, nmc, ncc);
                            (void)ncc;
                            int nlx = nx & 7, nly = ny & 3;
                            uint32_t idx = (nmc >> ((nly * 8 + nlx) & ~1)) & 3u;
                            sum += k_rep_weights[idx];
                            cnt++;
                        }
                        mod_val = sum / cnt;
                    }
                }
            }

            uint8_t *dst = rgba + (size_t)(y * w + x) * 4u;
            dst[0] = clamp_u8((ca.r * (8 - mod_val) + cb.r * mod_val) >> 3);
            dst[1] = clamp_u8((ca.g * (8 - mod_val) + cb.g * mod_val) >> 3);
            dst[2] = clamp_u8((ca.b * (8 - mod_val) + cb.b * mod_val) >> 3);
            if (!has_alpha) {
                dst[3] = 255;
            } else if (punchthrough) {
                dst[3] = 0;
            } else {
                dst[3] = clamp_u8((ca.a * (8 - mod_val) + cb.a * mod_val) >> 3);
            }
        }
    }
    #undef PVR_BLK_WORD
    return rgba;
}

/* =========================================================================
 * Software ETC1 / DXT1 / DXT3 / DXT5 / ATC Decoders
 * ========================================================================= */
static const int k_etc1_mod[8][4] = {
    {  2,   8,  -2,   -8 }, {  5,  17,  -5,  -17 }, {  9,  29,  -9,  -29 }, { 13,  42, -13,  -42 },
    { 18,  60, -18,  -60 }, { 24,  80, -24,  -80 }, { 33, 106, -33, -106 }, { 47, 183, -47, -183 }
};

static void decode_etc1_block(const uint8_t *src, uint8_t *rgba, int stride_px) {
    uint32_t hi = ((uint32_t)src[0] << 24) | ((uint32_t)src[1] << 16) | ((uint32_t)src[2] << 8) | src[3];
    uint32_t lo = ((uint32_t)src[4] << 24) | ((uint32_t)src[5] << 16) | ((uint32_t)src[6] << 8) | src[7];
    int diff = (hi >> 1) & 1;
    int flip = hi & 1;
    int tbl0 = (int)((hi >> 5) & 7);
    int tbl1 = (int)((hi >> 2) & 7);
    int base[2][3];
    if (diff) {
        int r0 = (int)((hi >> 27) & 31), g0 = (int)((hi >> 19) & 31), b0 = (int)((hi >> 11) & 31);
        int dr = (int)((hi >> 24) & 7),  dg = (int)((hi >> 16) & 7),  db = (int)((hi >> 8) & 7);
        if (dr >= 4) dr -= 8;
        if (dg >= 4) dg -= 8;
        if (db >= 4) db -= 8;
        int r1 = r0 + dr, g1 = g0 + dg, b1 = b0 + db;
        base[0][0] = (r0 << 3) | (r0 >> 2); base[0][1] = (g0 << 3) | (g0 >> 2); base[0][2] = (b0 << 3) | (b0 >> 2);
        base[1][0] = (r1 << 3) | (r1 >> 2); base[1][1] = (g1 << 3) | (g1 >> 2); base[1][2] = (b1 << 3) | (b1 >> 2);
    } else {
        int r0 = (int)((hi >> 28) & 15), r1 = (int)((hi >> 24) & 15);
        int g0 = (int)((hi >> 20) & 15), g1 = (int)((hi >> 16) & 15);
        int b0 = (int)((hi >> 12) & 15), b1 = (int)((hi >> 8) & 15);
        base[0][0] = (r0 << 4) | r0; base[0][1] = (g0 << 4) | g0; base[0][2] = (b0 << 4) | b0;
        base[1][0] = (r1 << 4) | r1; base[1][1] = (g1 << 4) | g1; base[1][2] = (b1 << 4) | b1;
    }
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            int sub = flip ? (y >= 2) : (x >= 2);
            int bit_idx = x * 4 + y;
            int idx = (((lo >> (bit_idx + 16)) & 1u) << 1) | ((lo >> bit_idx) & 1u);
            static const int map_idx[4] = { 0, 1, 2, 3 };
            int delta = k_etc1_mod[sub ? tbl1 : tbl0][map_idx[idx]];
            uint8_t *dst = rgba + (y * stride_px + x) * 4;
            dst[0] = clamp_u8(base[sub][0] + delta);
            dst[1] = clamp_u8(base[sub][1] + delta);
            dst[2] = clamp_u8(base[sub][2] + delta);
            dst[3] = 255;
        }
    }
}

static void decode_rgb565(uint16_t c, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint8_t r5 = (uint8_t)((c >> 11) & 31);
    uint8_t g6 = (uint8_t)((c >> 5) & 63);
    uint8_t b5 = (uint8_t)(c & 31);
    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g6 << 2) | (g6 >> 4));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static void decode_dxt1_block(const uint8_t *src, uint8_t *rgba, int stride_px, int alpha_1bit) {
    uint16_t c0 = (uint16_t)(src[0] | (src[1] << 8));
    uint16_t c1 = (uint16_t)(src[2] | (src[3] << 8));
    uint8_t pal[4][4];
    decode_rgb565(c0, &pal[0][0], &pal[0][1], &pal[0][2]); pal[0][3] = 255;
    decode_rgb565(c1, &pal[1][0], &pal[1][1], &pal[1][2]); pal[1][3] = 255;
    if (c0 > c1 || !alpha_1bit) {
        for (int k = 0; k < 3; k++) {
            pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
        }
        pal[2][3] = 255; pal[3][3] = 255;
    } else {
        for (int k = 0; k < 3; k++) {
            pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2);
            pal[3][k] = 0;
        }
        pal[2][3] = 255; pal[3][3] = 0;
    }
    uint32_t bits = (uint32_t)src[4] | ((uint32_t)src[5] << 8) | ((uint32_t)src[6] << 16) | ((uint32_t)src[7] << 24);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            int code = (int)((bits >> (2 * (y * 4 + x))) & 3u);
            uint8_t *dst = rgba + (y * stride_px + x) * 4;
            dst[0] = pal[code][0]; dst[1] = pal[code][1]; dst[2] = pal[code][2]; dst[3] = pal[code][3];
        }
    }
}

static void decode_atc_rgb_block(const uint8_t *src, uint8_t *rgba, int stride_px) {
    uint16_t c0 = (uint16_t)(src[0] | (src[1] << 8));
    uint16_t c1 = (uint16_t)(src[2] | (src[3] << 8));
    int method = (c0 & 0x8000u) != 0;
    uint8_t r0 = (uint8_t)(((c0 >> 10) & 31) << 3); r0 |= r0 >> 5;
    uint8_t g0 = (uint8_t)(((c0 >> 5) & 31) << 3);  g0 |= g0 >> 5;
    uint8_t b0 = (uint8_t)((c0 & 31) << 3);         b0 |= b0 >> 5;
    uint8_t r1, g1, b1;
    decode_rgb565(c1, &r1, &g1, &b1);
    uint8_t pal[4][3];
    if (method) {
        pal[0][0] = 0; pal[0][1] = 0; pal[0][2] = 0;
        pal[1][0] = (uint8_t)(r1 - (r0 >> 2) < 0 ? 0 : r1 - (r0 >> 2));
        pal[1][1] = (uint8_t)(g1 - (g0 >> 2) < 0 ? 0 : g1 - (g0 >> 2));
        pal[1][2] = (uint8_t)(b1 - (b0 >> 2) < 0 ? 0 : b1 - (b0 >> 2));
        pal[2][0] = r1; pal[2][1] = g1; pal[2][2] = b1;
        pal[3][0] = r0; pal[3][1] = g0; pal[3][2] = b0;
    } else {
        pal[0][0] = r0; pal[0][1] = g0; pal[0][2] = b0;
        pal[3][0] = r1; pal[3][1] = g1; pal[3][2] = b1;
        for (int k = 0; k < 3; k++) {
            pal[1][k] = (uint8_t)((2 * pal[0][k] + pal[3][k]) / 3);
            pal[2][k] = (uint8_t)((pal[0][k] + 2 * pal[3][k]) / 3);
        }
    }
    uint32_t bits = (uint32_t)src[4] | ((uint32_t)src[5] << 8) | ((uint32_t)src[6] << 16) | ((uint32_t)src[7] << 24);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            int code = (int)((bits >> (2 * (y * 4 + x))) & 3u);
            uint8_t *dst = rgba + (y * stride_px + x) * 4;
            dst[0] = pal[code][0]; dst[1] = pal[code][1]; dst[2] = pal[code][2]; dst[3] = 255;
        }
    }
}

static uint8_t *decode_compressed_rgba(GLenum fmt, int w, int h, const uint8_t *src, int src_size, int *out_has_alpha) {
    if (w <= 0 || h <= 0 || !src) return NULL;
    if (fmt == GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG || fmt == GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG ||
        fmt == GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG || fmt == GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG) {
        return decode_pvrtc_rgba(fmt, w, h, src, src_size, out_has_alpha);
    }

    int bw = (w + 3) / 4;
    int bh = (h + 3) / 4;
    int bsize = (fmt == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT || fmt == GL_COMPRESSED_RGBA_S3TC_DXT5_EXT ||
                 fmt == GL_ATC_RGBA_EXPLICIT_ALPHA_AMD || fmt == GL_ATC_RGBA_INTERPOLATED_ALPHA_AMD) ? 16 : 8;
    if (src_size < bw * bh * bsize) return NULL;

    int aligned_w = bw * 4;
    int aligned_h = bh * 4;
    uint8_t *rgba = (uint8_t *)calloc((size_t)aligned_w * (size_t)aligned_h, 4u);
    if (!rgba) return NULL;
    *out_has_alpha = (fmt != GL_ETC1_RGB8_OES && fmt != GL_COMPRESSED_RGB_S3TC_DXT1_EXT && fmt != GL_ATC_RGB_AMD);

    for (int by = 0; by < bh; by++) {
        for (int bx = 0; bx < bw; bx++) {
            const uint8_t *blk = src + (size_t)(by * bw + bx) * (size_t)bsize;
            uint8_t *dst = rgba + (size_t)(by * 4 * aligned_w + bx * 4) * 4u;
            if (fmt == GL_ETC1_RGB8_OES) {
                decode_etc1_block(blk, dst, aligned_w);
            } else if (fmt == GL_COMPRESSED_RGB_S3TC_DXT1_EXT || fmt == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT) {
                decode_dxt1_block(blk, dst, aligned_w, fmt == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT);
            } else if (fmt == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT) {
                decode_dxt1_block(blk + 8, dst, aligned_w, 0);
                for (int y = 0; y < 4; y++) {
                    uint16_t row = (uint16_t)(blk[y * 2] | (blk[y * 2 + 1] << 8));
                    for (int x = 0; x < 4; x++) {
                        uint8_t a4 = (uint8_t)((row >> (x * 4)) & 0xf);
                        dst[(y * aligned_w + x) * 4 + 3] = (uint8_t)((a4 << 4) | a4);
                    }
                }
            } else if (fmt == GL_COMPRESSED_RGBA_S3TC_DXT5_EXT) {
                decode_dxt1_block(blk + 8, dst, aligned_w, 0);
                uint8_t a[8];
                a[0] = blk[0]; a[1] = blk[1];
                if (a[0] > a[1]) {
                    for (int i = 1; i <= 6; i++) a[i + 1] = (uint8_t)(((7 - i) * a[0] + i * a[1]) / 7);
                } else {
                    for (int i = 1; i <= 4; i++) a[i + 1] = (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5);
                    a[6] = 0; a[7] = 255;
                }
                uint64_t abits = 0;
                for (int i = 0; i < 6; i++) abits |= ((uint64_t)blk[2 + i]) << (i * 8);
                for (int y = 0; y < 4; y++) {
                    for (int x = 0; x < 4; x++) {
                        dst[(y * aligned_w + x) * 4 + 3] = a[(abits >> (3 * (y * 4 + x))) & 7];
                    }
                }
            } else if (fmt == GL_ATC_RGB_AMD) {
                decode_atc_rgb_block(blk, dst, aligned_w);
            } else if (fmt == GL_ATC_RGBA_EXPLICIT_ALPHA_AMD) {
                decode_atc_rgb_block(blk + 8, dst, aligned_w);
                for (int y = 0; y < 4; y++) {
                    uint16_t row = (uint16_t)(blk[y * 2] | (blk[y * 2 + 1] << 8));
                    for (int x = 0; x < 4; x++) {
                        uint8_t a4 = (uint8_t)((row >> (x * 4)) & 0xf);
                        dst[(y * aligned_w + x) * 4 + 3] = (uint8_t)((a4 << 4) | a4);
                    }
                }
            } else if (fmt == GL_ATC_RGBA_INTERPOLATED_ALPHA_AMD) {
                decode_atc_rgb_block(blk + 8, dst, aligned_w);
                uint8_t a[8];
                a[0] = blk[0]; a[1] = blk[1];
                if (a[0] > a[1]) {
                    for (int i = 1; i <= 6; i++) a[i + 1] = (uint8_t)(((7 - i) * a[0] + i * a[1]) / 7);
                } else {
                    for (int i = 1; i <= 4; i++) a[i + 1] = (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5);
                    a[6] = 0; a[7] = 255;
                }
                uint64_t abits = 0;
                for (int i = 0; i < 6; i++) abits |= ((uint64_t)blk[2 + i]) << (i * 8);
                for (int y = 0; y < 4; y++) {
                    for (int x = 0; x < 4; x++) {
                        dst[(y * aligned_w + x) * 4 + 3] = a[(abits >> (3 * (y * 4 + x))) & 7];
                    }
                }
            } else {
                free(rgba);
                return NULL;
            }
        }
    }

    if (aligned_w == w && aligned_h == h) return rgba;
    uint8_t *tight = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!tight) { free(rgba); return NULL; }
    for (int y = 0; y < h; y++) {
        memcpy(tight + (size_t)y * (size_t)w * 4u, rgba + (size_t)y * (size_t)aligned_w * 4u, (size_t)w * 4u);
    }
    free(rgba);
    return tight;
}

/* --- GLES2 Handlers --- */
static void glw_glActiveTexture(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glActiveTexture) p_glActiveTexture(c->r0); }
static void glw_glAttachShader(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    GLuint prog = c->r0, sh = c->r1;
    if (prog < MAX_GL_OBJECTS && g_prog_shader_count[prog] < 8) {
        g_prog_shaders[prog][g_prog_shader_count[prog]++] = sh;
    }
    if (p_glAttachShader) p_glAttachShader(prog, sh);
}
static void glw_glBindAttribLocation(Cpu *c, uint8_t *m) {
    gl_init_procs();
    const char *name = c->r2 ? (const char *)gptr(m, c->r2, 1u) : NULL;
    if (p_glBindAttribLocation && name) p_glBindAttribLocation(c->r0, c->r1, name);
}
static void glw_glBindBuffer(Cpu *c, uint8_t *m)    { (void)m; gl_init_procs(); if (p_glBindBuffer) p_glBindBuffer(c->r0, c->r1); }
static long g_draw_calls_frame = 0;

static void map_screen_rect(GLint *x, GLint *y, GLsizei *w, GLsizei *h);
static void remap_screen_bounds(GLint *x, GLint *y, GLsizei *w, GLsizei *h);

static void apply_guest_viewport(void) {
    if (!g_guest_vp_valid || !p_glViewport) return;
    GLint x = g_guest_vp[0], y = g_guest_vp[1];
    GLsizei w = (GLsizei)g_guest_vp[2], h = (GLsizei)g_guest_vp[3];
    if (g_bound_fbo == 0u) {
        remap_screen_bounds(&x, &y, &w, &h);
        map_screen_rect(&x, &y, &w, &h);
    }
    p_glViewport(x, y, w, h);
}

static void apply_guest_scissor(void) {
    if (!g_guest_sc_valid) return;
    GLint x = g_guest_sc[0], y = g_guest_sc[1];
    GLsizei w = (GLsizei)g_guest_sc[2], h = (GLsizei)g_guest_sc[3];
    if (g_bound_fbo == 0u) {
        if (!g_resolution.engine_native &&
            (g_resolution.frame_w != g_resolution.design_w ||
             g_resolution.frame_h != g_resolution.design_h)) {
            fast5_resolution_fit_rect(&x, &y, &w, &h);
        } else {
            remap_screen_bounds(&x, &y, &w, &h);
            map_screen_rect(&x, &y, &w, &h);
        }
    }
    g_last_scissor[0] = x; g_last_scissor[1] = y;
    g_last_scissor[2] = w; g_last_scissor[3] = h;
    if (p_glScissor) p_glScissor(x, y, w, h);
}

static void glw_glBindFramebuffer(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 == GL_FRAMEBUFFER_ENUM) g_bound_fbo = c->r1;
    if (p_glBindFramebuffer) p_glBindFramebuffer(c->r0, c->r1);
    if (c->r0 == GL_FRAMEBUFFER_ENUM) {
        apply_guest_viewport();
        apply_guest_scissor();
    }
}
static void glw_glBindRenderbuffer(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glBindRenderbuffer) p_glBindRenderbuffer(c->r0, c->r1); }
static void glw_glBindTexture(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glBindTexture) p_glBindTexture(c->r0, c->r1); }
static void glw_glBlendColor(Cpu *c, uint8_t *m)    { (void)m; gl_init_procs(); if (p_glBlendColor) p_glBlendColor(f32_bits(c->r0), f32_bits(c->r1), f32_bits(c->r2), f32_bits(c->r3)); }
static void glw_glBlendEquation(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glBlendEquation) p_glBlendEquation(c->r0); }
static void glw_glBlendFunc(Cpu *c, uint8_t *m)     { (void)m; gl_init_procs(); if (p_glBlendFunc) p_glBlendFunc(c->r0, c->r1); }
static void glw_glBufferData(Cpu *c, uint8_t *m) {
    gl_init_procs();
    const void *data = c->r2 ? gptr(m, c->r2, c->r1) : NULL;
    if (p_glBufferData) p_glBufferData(c->r0, (ptrdiff_t)(int32_t)c->r1, data, c->r3);
}
static void glw_glBufferSubData(Cpu *c, uint8_t *m) {
    gl_init_procs();
    const void *data = c->r3 ? gptr(m, c->r3, c->r2) : NULL;
    if (p_glBufferSubData) p_glBufferSubData(c->r0, (ptrdiff_t)(int32_t)c->r1, (ptrdiff_t)(int32_t)c->r2, data);
}
static void glw_glCheckFramebufferStatus(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); c->r0 = p_glCheckFramebufferStatus ? p_glCheckFramebufferStatus(c->r0) : 0x8CD5u; }
static void glw_glClear(Cpu *c, uint8_t *m)         { (void)m; gl_init_procs(); if (p_glClear) p_glClear(c->r0); }
static void glw_glClearColor(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    g_last_clear_color[0] = f32_bits(c->r0);
    g_last_clear_color[1] = f32_bits(c->r1);
    g_last_clear_color[2] = f32_bits(c->r2);
    g_last_clear_color[3] = f32_bits(c->r3);
    if (p_glClearColor) p_glClearColor(g_last_clear_color[0], g_last_clear_color[1], g_last_clear_color[2], g_last_clear_color[3]);
}
static void glw_glClearDepthf(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glClearDepthf) p_glClearDepthf(f32_bits(c->r0)); }
static void glw_glClearStencil(Cpu *c, uint8_t *m)  { (void)m; gl_init_procs(); if (p_glClearStencil) p_glClearStencil((GLint)c->r0); }
static void glw_glColorMask(Cpu *c, uint8_t *m)     { (void)m; gl_init_procs(); if (p_glColorMask) p_glColorMask((GLboolean)c->r0, (GLboolean)c->r1, (GLboolean)c->r2, (GLboolean)c->r3); }
static void glw_glCompileShader(Cpu *c, uint8_t *m) {
    (void)m;
    gl_init_procs();
    if (!p_glCompileShader) return;
    p_glCompileShader(c->r0);
    if (p_glGetShaderiv && p_glGetShaderInfoLog) {
        GLint ok = 1;
        p_glGetShaderiv(c->r0, 0x8B81u, &ok);
        if (!ok) {
            char logbuf[2048], srcbuf[8192];
            GLsizei len = 0, slen = 0;
            memset(logbuf, 0, sizeof(logbuf));
            memset(srcbuf, 0, sizeof(srcbuf));
            p_glGetShaderInfoLog(c->r0, (GLsizei)(sizeof(logbuf) - 1u), &len, logbuf);
            if (p_glGetShaderSource) p_glGetShaderSource(c->r0, (GLsizei)(sizeof(srcbuf) - 1u), &slen, srcbuf);
            fprintf(stderr, "glCompileShader(%u) FAILED: %s\n--- SHADER %u SRC ---\n%s\n---\n",
                    c->r0, logbuf, c->r0, srcbuf);
        }
    }
}

static void glw_glCompressedTexImage2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    GLenum target = c->r0;
    GLint level = (GLint)c->r1;
    GLenum ifmt = c->r2;
    GLsizei w = (GLsizei)c->r3;
    GLsizei h = (GLsizei)ld4(m, c->sp + 0u);
    GLint border = (GLint)ld4(m, c->sp + 4u);
    GLsizei img_sz = (GLsizei)ld4(m, c->sp + 8u);
    uint32_t data_addr = ld4(m, c->sp + 12u);
    const uint8_t *src = data_addr ? (const uint8_t *)gptr(m, data_addr, (uint32_t)img_sz) : NULL;
    int has_alpha = 1;
    uint8_t *rgba = decode_compressed_rgba(ifmt, w, h, src, img_sz, &has_alpha);
    if (rgba) {
        if (p_glTexImage2D) p_glTexImage2D(target, level, GL_RGBA, w, h, border, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
        return;
    }
    fprintf(stderr, "glCompressedTexImage2D: unhandled ifmt=0x%04x %dx%d sz=%d\n", ifmt, w, h, img_sz);
    if (p_glCompressedTexImage2D) p_glCompressedTexImage2D(target, level, ifmt, w, h, border, img_sz, src);
}

static void glw_glCompressedTexSubImage2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    GLenum target = c->r0;
    GLint level = (GLint)c->r1;
    GLint xoff = (GLint)c->r2;
    GLint yoff = (GLint)c->r3;
    GLsizei w = (GLsizei)ld4(m, c->sp + 0u);
    GLsizei h = (GLsizei)ld4(m, c->sp + 4u);
    GLenum fmt = ld4(m, c->sp + 8u);
    GLsizei img_sz = (GLsizei)ld4(m, c->sp + 12u);
    uint32_t data_addr = ld4(m, c->sp + 16u);
    const uint8_t *src = data_addr ? (const uint8_t *)gptr(m, data_addr, (uint32_t)img_sz) : NULL;
    int has_alpha = 1;
    uint8_t *rgba = decode_compressed_rgba(fmt, w, h, src, img_sz, &has_alpha);
    if (rgba) {
        if (p_glTexSubImage2D) p_glTexSubImage2D(target, level, xoff, yoff, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
        return;
    }
    if (p_glCompressedTexSubImage2D) p_glCompressedTexSubImage2D(target, level, xoff, yoff, w, h, fmt, img_sz, src);
}

static void glw_glCopyTexSubImage2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glCopyTexSubImage2D) {
        p_glCopyTexSubImage2D(c->r0, (GLint)c->r1, (GLint)c->r2, (GLint)c->r3,
                              (GLint)ld4(m, c->sp + 0u), (GLint)ld4(m, c->sp + 4u),
                              (GLsizei)ld4(m, c->sp + 8u), (GLsizei)ld4(m, c->sp + 12u));
    }
}

static void glw_glCreateProgram(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    GLuint prog = p_glCreateProgram ? p_glCreateProgram() : 0u;
    if (prog < MAX_GL_OBJECTS) {
        g_program_exists[prog] = 1u;
        g_prog_shader_count[prog] = 0;
    }
    c->r0 = prog;
}
static void glw_glCreateShader(Cpu *c, uint8_t *m)  { (void)m; gl_init_procs(); c->r0 = p_glCreateShader ? p_glCreateShader(c->r0) : 0u; }
static void glw_glCullFace(Cpu *c, uint8_t *m)      { (void)m; gl_init_procs(); if (p_glCullFace) p_glCullFace(c->r0); }

static void glw_glDeleteBuffers(Cpu *c, uint8_t *m)       { gl_init_procs(); if (p_glDeleteBuffers && c->r0) p_glDeleteBuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glDeleteFramebuffers(Cpu *c, uint8_t *m)  { gl_init_procs(); if (p_glDeleteFramebuffers && c->r0) p_glDeleteFramebuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glDeleteProgram(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 < MAX_GL_OBJECTS) {
        g_program_exists[c->r0] = 0u;
        g_prog_shader_count[c->r0] = 0;
    }
    if (p_glDeleteProgram) p_glDeleteProgram(c->r0);
}
static void glw_glDeleteRenderbuffers(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glDeleteRenderbuffers && c->r0) p_glDeleteRenderbuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glDeleteShader(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 < MAX_GL_OBJECTS) {
        free(g_shader_src[c->r0]);
        g_shader_src[c->r0] = NULL;
    }
    if (p_glDeleteShader) p_glDeleteShader(c->r0);
}
static void glw_glDeleteTextures(Cpu *c, uint8_t *m)      { gl_init_procs(); if (p_glDeleteTextures && c->r0) p_glDeleteTextures((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }

static void glw_glDepthFunc(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glDepthFunc) p_glDepthFunc(c->r0); }
static void glw_glDepthMask(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glDepthMask) p_glDepthMask((GLboolean)c->r0); }
static void glw_glDepthRangef(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glDepthRangef) p_glDepthRangef(f32_bits(c->r0), f32_bits(c->r1)); }
static void glw_glDisable(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 == GL_SCISSOR_TEST_ENUM) g_scissor_enabled = 0;
    if (p_glDisable) p_glDisable(c->r0);
}
static void glw_glDisableVertexAttribArray(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glDisableVertexAttribArray) p_glDisableVertexAttribArray(c->r0); }
static void glw_glDrawArrays(Cpu *c, uint8_t *m)  {
    (void)m; gl_init_procs();
    if (p_glDrawArrays) p_glDrawArrays(c->r0, (GLint)c->r1, (GLsizei)c->r2);
    g_draw_calls_frame++;
}

static void glw_glDrawElements(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glDrawElements) return;
    GLint eb = 0;
    if (p_glGetIntegerv) p_glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &eb);
    const void *idx = eb ? (const void *)(uintptr_t)c->r3 : (c->r3 ? gptr(m, c->r3, 2u) : NULL);
    p_glDrawElements(c->r0, (GLsizei)c->r1, c->r2, idx);
    g_draw_calls_frame++;
}

static void glw_glEnable(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 == GL_SCISSOR_TEST_ENUM) g_scissor_enabled = 1;
    if (p_glEnable) p_glEnable(c->r0);
}
static void glw_glEnableVertexAttribArray(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glEnableVertexAttribArray) p_glEnableVertexAttribArray(c->r0); }
static void glw_glFlush(Cpu *c, uint8_t *m)       { (void)m; (void)c; gl_init_procs(); if (p_glFlush) p_glFlush(); }
static void glw_glFramebufferRenderbuffer(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glFramebufferRenderbuffer) p_glFramebufferRenderbuffer(c->r0, c->r1, c->r2, c->r3);
}
static void glw_glFramebufferTexture2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glFramebufferTexture2D) p_glFramebufferTexture2D(c->r0, c->r1, c->r2, c->r3, (GLint)ld4(m, c->sp + 0u));
}
static void glw_glFrontFace(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glFrontFace) p_glFrontFace(c->r0); }

static void glw_glGenBuffers(Cpu *c, uint8_t *m)       { gl_init_procs(); if (p_glGenBuffers && c->r0) p_glGenBuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glGenFramebuffers(Cpu *c, uint8_t *m)  { gl_init_procs(); if (p_glGenFramebuffers && c->r0) p_glGenFramebuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glGenRenderbuffers(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glGenRenderbuffers && c->r0) p_glGenRenderbuffers((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glGenTextures(Cpu *c, uint8_t *m)      { gl_init_procs(); if (p_glGenTextures && c->r0) p_glGenTextures((GLsizei)c->r0, gptr(m, c->r1, c->r0 * 4u)); }
static void glw_glGenerateMipmap(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glGenerateMipmap) p_glGenerateMipmap(c->r0); }

static void glw_glGetActiveAttrib(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glGetActiveAttrib) return;
    p_glGetActiveAttrib(c->r0, c->r1, (GLsizei)c->r2,
                        (GLsizei *)(c->r3 ? gptr(m, c->r3, 4u) : NULL),
                        (GLint *)(ld4(m, c->sp + 0u) ? gptr(m, ld4(m, c->sp + 0u), 4u) : NULL),
                        (GLenum *)(ld4(m, c->sp + 4u) ? gptr(m, ld4(m, c->sp + 4u), 4u) : NULL),
                        (GLchar *)(ld4(m, c->sp + 8u) ? gptr(m, ld4(m, c->sp + 8u), c->r2) : NULL));
}
static void glw_glGetActiveUniform(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glGetActiveUniform) return;
    p_glGetActiveUniform(c->r0, c->r1, (GLsizei)c->r2,
                         (GLsizei *)(c->r3 ? gptr(m, c->r3, 4u) : NULL),
                         (GLint *)(ld4(m, c->sp + 0u) ? gptr(m, ld4(m, c->sp + 0u), 4u) : NULL),
                         (GLenum *)(ld4(m, c->sp + 4u) ? gptr(m, ld4(m, c->sp + 4u), 4u) : NULL),
                         (GLchar *)(ld4(m, c->sp + 8u) ? gptr(m, ld4(m, c->sp + 8u), c->r2) : NULL));
}
static void glw_glGetAttribLocation(Cpu *c, uint8_t *m) {
    gl_init_procs();
    const char *name = (const char *)gptr(m, c->r1, 1u);
    c->r0 = (p_glGetAttribLocation && name) ? (uint32_t)p_glGetAttribLocation(c->r0, name) : 0xFFFFFFFFu;
}
static void glw_glGetError(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    c->r0 = p_glGetError ? p_glGetError() : 0u;
}
static void glw_glGetFloatv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glGetFloatv && c->r1) p_glGetFloatv(c->r0, (GLfloat *)gptr(m, c->r1, 4u));
}
static void glw_glGetIntegerv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glGetIntegerv && c->r1) p_glGetIntegerv(c->r0, (GLint *)gptr(m, c->r1, 4u));
}
static void glw_glGetProgramInfoLog(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glGetProgramInfoLog) return;
    if (c->r0 < MAX_GL_OBJECTS && !g_program_exists[c->r0]) {
        if (c->r2) { GLsizei *lp = (GLsizei *)gptr(m, c->r2, 4u); if (lp) *lp = 0; }
        if (c->r3 && c->r1) { GLchar *bp = (GLchar *)gptr(m, c->r3, 1u); if (bp) *bp = '\0'; }
        return;
    }
    p_glGetProgramInfoLog(c->r0, (GLsizei)c->r1,
                          (GLsizei *)(c->r2 ? gptr(m, c->r2, 4u) : NULL),
                          (GLchar *)(c->r3 ? gptr(m, c->r3, c->r1) : NULL));
}
static void glw_glGetProgramiv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glGetProgramiv && c->r2) p_glGetProgramiv(c->r0, c->r1, (GLint *)gptr(m, c->r2, 4u));
}
static void glw_glGetShaderInfoLog(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glGetShaderInfoLog) return;
    p_glGetShaderInfoLog(c->r0, (GLsizei)c->r1,
                         (GLsizei *)(c->r2 ? gptr(m, c->r2, 4u) : NULL),
                         (GLchar *)(c->r3 ? gptr(m, c->r3, c->r1) : NULL));
}
static void glw_glGetShaderiv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glGetShaderiv && c->r2) p_glGetShaderiv(c->r0, c->r1, (GLint *)gptr(m, c->r2, 4u));
}

static void write_guest_gl_str(uint8_t *m, uint32_t addr, const char *s, size_t max_bytes) {
    size_t n = strlen(s);
    if (n >= max_bytes) n = max_bytes - 1u;
    if (guest_ok(addr, (uint32_t)(n + 1u))) {
        memcpy(m + addr, s, n);
        m[addr + n] = '\0';
    }
}

static void glw_glGetString(Cpu *c, uint8_t *m) {
    gl_init_procs();
    uint32_t addr = 0;
    const char *s = NULL;
    size_t cap = 256u;
    switch (c->r0) {
    case 0x1F00:
        addr = ADDR_GL_STR_BASE + 0x100u;
        s = "Imagination Technologies";
        break;
    case 0x1F01:
        addr = ADDR_GL_STR_BASE + 0x200u;
        s = "PowerVR SGX 540";
        break;
    case 0x1F02:
        addr = ADDR_GL_STR_BASE + 0x000u;
        s = "OpenGL ES 2.0 (ANGLE)";
        break;
    case 0x1F03:
        addr = ADDR_GL_STR_BASE + 0x300u;
        cap = 512u;
        s = "GL_IMG_texture_compression_pvrtc GL_OES_texture_npot "
            "GL_OES_compressed_ETC1_RGB8_texture GL_AMD_compressed_ATC_texture "
            "GL_EXT_texture_compression_dxt1 GL_EXT_texture_format_BGRA8888 "
            "GL_IMG_texture_format_BGRA8888 GL_OES_depth24 GL_OES_rgb8_rgba8 "
            "GL_OES_element_index_uint";
        break;
    case 0x8B8C:
        addr = ADDR_GL_STR_BASE + 0x500u;
        s = "OpenGL ES GLSL ES 1.00";
        break;
    default:
        c->r0 = 0;
        return;
    }
    write_guest_gl_str(m, addr, s, cap);
    c->r0 = addr;
}

static void glw_glGetUniformLocation(Cpu *c, uint8_t *m) {
    gl_init_procs();
    GLuint prog = c->r0;
    const char *name = (const char *)gptr(m, c->r1, 1u);
    GLint loc = (p_glGetUniformLocation && name) ? p_glGetUniformLocation(prog, name) : -1;
    if (loc >= 0 && prog < MAX_GL_OBJECTS && name) {
        if (strcmp(name, "texture") == 0) g_prog_is_2d_ortho[prog] = 1u;
        else if (strcmp(name, "texture0") == 0) g_prog_is_2d_ortho[prog] = 0u;
    }
    c->r0 = (uint32_t)loc;
}
static void glw_glLineWidth(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glLineWidth) p_glLineWidth(f32_bits(c->r0)); }
static void bind_declared_attributes(GLuint program, const char *src,
                                     char seen[32][64], int *nseen, GLuint *slot) {
    if (!src || !p_glBindAttribLocation) return;
    const char *p = src;
    while ((p = strstr(p, "attribute")) != NULL) {
        if ((p > src && (isalnum((unsigned char)p[-1]) || p[-1] == '_')) ||
            (p[9] != ' ' && p[9] != '\t')) {
            p += 9;
            continue;
        }
        p += 9;
        const char *end = strchr(p, ';');
        if (!end) break;
        char name[64] = {0};
        const char *q = p;
        while (q < end) {
            while (q < end && !(isalnum((unsigned char)*q) || *q == '_')) q++;
            if (q >= end) break;
            const char *start = q;
            while (q < end && (isalnum((unsigned char)*q) || *q == '_')) q++;
            size_t n = (size_t)(q - start);
            if (n < sizeof name) {
                memcpy(name, start, n);
                name[n] = '\0';
            }
        }
        int duplicate = 0;
        for (int i = 0; i < *nseen; i++) {
            if (strcmp(seen[i], name) == 0) { duplicate = 1; break; }
        }
        if (name[0] && !duplicate) {
            p_glBindAttribLocation(program, *slot, name);
            if (*nseen < 32) {
                snprintf(seen[*nseen], sizeof seen[*nseen], "%s", name);
                (*nseen)++;
            }
            (*slot)++;
        }
        p = end;
    }
}

static void glw_glLinkProgram(Cpu *c, uint8_t *m) {
    (void)m;
    gl_init_procs();
    if (!p_glLinkProgram) return;
    GLuint prog = c->r0;
    if (prog < MAX_GL_OBJECTS) {
        char seen[32][64];
        int nseen = 0;
        GLuint slot = 0;
        for (int i = 0; i < g_prog_shader_count[prog]; i++) {
            GLuint sh = g_prog_shaders[prog][i];
            if (sh < MAX_GL_OBJECTS) {
                bind_declared_attributes(prog, g_shader_src[sh], seen, &nseen, &slot);
            }
        }
    }
    p_glLinkProgram(prog);
    if (p_glGetProgramiv && p_glGetProgramInfoLog) {
        GLint ok = 1;
        p_glGetProgramiv(prog, 0x8B82u, &ok);
        if (!ok) {
            char logbuf[2048];
            GLsizei len = 0;
            memset(logbuf, 0, sizeof(logbuf));
            p_glGetProgramInfoLog(prog, (GLsizei)(sizeof(logbuf) - 1u), &len, logbuf);
            fprintf(stderr, "glLinkProgram(%u) FAILED: %s\n", prog, logbuf);
        }
    }
}
static void glw_glPixelStorei(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (c->r0 == GL_UNPACK_ALIGNMENT &&
        (c->r1 == 1u || c->r1 == 2u || c->r1 == 4u || c->r1 == 8u)) {
        g_unpack_alignment = (GLint)c->r1;
    }
    if (p_glPixelStorei) p_glPixelStorei(c->r0, (GLint)c->r1);
}
static void glw_glPolygonOffset(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glPolygonOffset) p_glPolygonOffset(f32_bits(c->r0), f32_bits(c->r1)); }

static void glw_glReadPixels(Cpu *c, uint8_t *m) {
    gl_init_procs();
    uint32_t dst = ld4(m, c->sp + 8u);
    if (p_glReadPixels && dst) {
        p_glReadPixels((GLint)c->r0, (GLint)c->r1, (GLsizei)c->r2, (GLsizei)c->r3,
                       ld4(m, c->sp + 0u), ld4(m, c->sp + 4u), gptr(m, dst, 4u));
    }
}
static void glw_glRenderbufferStorage(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glRenderbufferStorage) p_glRenderbufferStorage(c->r0, c->r1, (GLsizei)c->r2, (GLsizei)c->r3);
}
static void glw_glSampleCoverage(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glSampleCoverage) p_glSampleCoverage(f32_bits(c->r0), (GLboolean)c->r1);
}
static void map_screen_rect(GLint *x, GLint *y, GLsizei *w, GLsizei *h) {
    if (g_bound_fbo != 0u || video_get_aspect_mode() == VID_ASPECT_AUTO) return;
    int win_w = res_width(), win_h = res_height();
    int vx = 0, vy = 0, vw = win_w, vh = win_h;
    video_get_viewport_rect(win_w, win_h, &vx, &vy, &vw, &vh);
    if (win_w > 0 && win_h > 0) {
        *x = vx + (*x * vw) / win_w;
        *y = vy + (*y * vh) / win_h;
        *w = (*w * vw) / win_w;
        *h = (*h * vh) / win_h;
    }
}

/* Remap stale startup/design screen bounds on FBO 0 after live resize or Maximize. */
static void remap_screen_bounds(GLint *x, GLint *y, GLsizei *w, GLsizei *h) {
    if (g_bound_fbo != 0u) return;
    int cw = res_width(), ch = res_height();
    if (!g_resolution.engine_native && g_resolution.frame_w != g_resolution.design_w &&
        *x == 0 && (*y == 0 || *y == ch - *h) &&
        *w == g_resolution.design_w && *h == g_resolution.design_h) {
        *x = 0; *y = 0; *w = cw; *h = ch;
    } else if (g_resolution.engine_native && g_init_eng_w > 0 &&
               (cw != g_init_eng_w || ch != g_init_eng_h) &&
               *x == 0 && (*y == 0 || *y == ch - *h || *y == ch - g_init_eng_h) &&
               ((*w == g_init_eng_w && *h == g_init_eng_h) ||
                (*w == g_init_eng_w && *h == ch) ||
                (*w == cw && *h == g_init_eng_h))) {
        *x = 0; *y = 0; *w = cw; *h = ch;
    }
}

static void glw_glScissor(Cpu *c, uint8_t *m) {
    (void)m;
    gl_init_procs();
    g_guest_sc[0] = (GLint)c->r0;
    g_guest_sc[1] = (GLint)c->r1;
    g_guest_sc[2] = (GLint)c->r2;
    g_guest_sc[3] = (GLint)c->r3;
    g_guest_sc_valid = 1;
    apply_guest_scissor();
}

/* Strip stray ']' on ANY preprocessor directive line (e.g. '#endif]', '#if ...]'). */
static char *combine_and_clean_shader(const char *const *src, int count, const int *lens,
                                      size_t *out_len) {
    size_t total = 0;
    for (int i = 0; i < count; i++) {
        int ll = lens ? lens[i] : -1;
        total += (ll >= 0) ? (size_t)ll : strlen(src[i]);
    }
    char *raw = (char *)malloc(total + 1u);
    char *out = (char *)malloc(total + 1u);
    if (!raw || !out) { free(raw); free(out); return NULL; }
    size_t n = 0;
    for (int i = 0; i < count; i++) {
        int ll = lens ? lens[i] : -1;
        size_t len = (ll >= 0) ? (size_t)ll : strlen(src[i]);
        memcpy(raw + n, src[i], len);
        n += len;
    }
    raw[n] = '\0';

    size_t o = 0;
    int line_start = 1, directive = 0;
    for (size_t i = 0; i < n; i++) {
        char ch = raw[i];
        if (line_start) {
            if (ch != ' ' && ch != '\t') {
                line_start = 0;
                directive = (ch == '#');
            }
        }
        if (directive && ch == ']') continue;
        out[o++] = ch;
        if (ch == '\n') {
            line_start = 1;
            directive = 0;
        }
    }
    out[o] = '\0';
    free(raw);
    if (out_len) *out_len = o;
    return out;
}

static void glw_glShaderSource(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glShaderSource) return;
    GLsizei count = (GLsizei)c->r1;
    if (count <= 0 || count > 64) return;
    const GLchar *ptrs[64];
    int lens[64];
    int has_lens = (c->r3 != 0);
    for (GLsizei i = 0; i < count; i++) {
        uint32_t saddr = ld4(m, c->r2 + (uint32_t)i * 4u);
        const char *raw = saddr ? (const char *)gptr(m, saddr, 1u) : "";
        if (!raw) raw = "";
        int raw_len = has_lens ? (int)ld4(m, c->r3 + (uint32_t)i * 4u) : -1;
        ptrs[i] = raw;
        lens[i] = raw_len;
    }
    size_t clean_len = 0;
    char *clean = combine_and_clean_shader(ptrs, count, has_lens ? lens : NULL, &clean_len);
    if (!clean) return;
    const GLchar *one = clean;
    p_glShaderSource(c->r0, 1, &one, NULL);
    if (c->r0 < MAX_GL_OBJECTS) {
        free(g_shader_src[c->r0]);
        g_shader_src[c->r0] = (char *)malloc(clean_len + 1u);
        if (g_shader_src[c->r0]) memcpy(g_shader_src[c->r0], clean, clean_len + 1u);
    }
    free(clean);
}

static void glw_glStencilFunc(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glStencilFunc) p_glStencilFunc(c->r0, (GLint)c->r1, c->r2); }
static void glw_glStencilMask(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); if (p_glStencilMask) p_glStencilMask(c->r0); }
static void glw_glStencilOp(Cpu *c, uint8_t *m)   { (void)m; gl_init_procs(); if (p_glStencilOp) p_glStencilOp(c->r0, c->r1, c->r2); }

static uint8_t *convert_bgra_pixels(uint8_t *m, uint32_t pix_addr, GLsizei w, GLsizei h,
                                    GLint *internalformat, GLenum *format, GLenum type) {
    if ((*format != GL_BGRA_EXT && *format != GL_BGR_EXT) || type != GL_UNSIGNED_BYTE ||
        w <= 0 || h <= 0 || w > 4096 || h > 4096 || !pix_addr) {
        if (*internalformat == (GLint)GL_BGRA_EXT) *internalformat = (GLint)GL_RGBA;
        else if (*internalformat == (GLint)GL_BGR_EXT) *internalformat = (GLint)GL_RGB;
        return NULL;
    }
    size_t bpp = (*format == GL_BGRA_EXT) ? 4u : 3u;
    size_t align = (g_unpack_alignment > 1) ? (size_t)g_unpack_alignment : 1u;
    size_t row_bytes = (size_t)w * bpp;
    size_t stride = (row_bytes + align - 1u) & ~(align - 1u);
    size_t total = (size_t)h * stride;
    const uint8_t *src = (const uint8_t *)gptr(m, pix_addr, (uint32_t)total);
    if (!src) return NULL;
    uint8_t *dst = (uint8_t *)malloc(total);
    if (!dst) return NULL;
    for (GLsizei y = 0; y < h; y++) {
        const uint8_t *sr = src + (size_t)y * stride;
        uint8_t *dr = dst + (size_t)y * stride;
        for (GLsizei x = 0; x < w; x++) {
            size_t o = (size_t)x * bpp;
            dr[o + 0] = sr[o + 2];
            dr[o + 1] = sr[o + 1];
            dr[o + 2] = sr[o + 0];
            if (bpp == 4u) dr[o + 3] = sr[o + 3];
        }
    }
    GLenum out_fmt = (*format == GL_BGRA_EXT) ? GL_RGBA : GL_RGB;
    *format = out_fmt;
    if (internalformat) *internalformat = (GLint)out_fmt;
    return dst;
}

static void glw_glTexImage2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glTexImage2D) return;
    GLenum target = c->r0;
    GLint level = (GLint)c->r1;
    GLint internal = (GLint)c->r2;
    GLsizei w = (GLsizei)c->r3;
    GLsizei h = (GLsizei)ld4(m, c->sp + 0u);
    GLint border = (GLint)ld4(m, c->sp + 4u);
    GLenum format = ld4(m, c->sp + 8u);
    GLenum type = ld4(m, c->sp + 12u);
    uint32_t pix_addr = ld4(m, c->sp + 16u);
    uint8_t *converted = convert_bgra_pixels(m, pix_addr, w, h, &internal, &format, type);
    const void *pix = converted ? (const void *)converted : (pix_addr ? gptr(m, pix_addr, 4u) : NULL);
    p_glTexImage2D(target, level, internal, w, h, border, format, type, pix);
    free(converted);
}
static void maybe_apply_anisotropy(GLenum target, GLenum pname) {
    if (g_max_anisotropy <= 1.0f || !p_glTexParameterf) return;
    if (target == GL_TEXTURE_2D_ENUM && pname == GL_TEXTURE_MIN_FILTER_ENUM) {
        float req = video_get_anisotropy_float();
        if (req > g_max_anisotropy) req = g_max_anisotropy;
        if (req >= 1.0f) {
            p_glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, req);
        }
    }
}
static void glw_glTexParameterf(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glTexParameterf) {
        p_glTexParameterf(c->r0, c->r1, f32_bits(c->r2));
        maybe_apply_anisotropy(c->r0, c->r1);
    }
}
static void glw_glTexParameteri(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glTexParameteri) {
        p_glTexParameteri(c->r0, c->r1, (GLint)c->r2);
        maybe_apply_anisotropy(c->r0, c->r1);
    }
}

static void glw_glTexSubImage2D(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glTexSubImage2D) return;
    GLenum target = c->r0;
    GLint level = (GLint)c->r1;
    GLint xoff = (GLint)c->r2;
    GLint yoff = (GLint)c->r3;
    GLsizei w = (GLsizei)ld4(m, c->sp + 0u);
    GLsizei h = (GLsizei)ld4(m, c->sp + 4u);
    GLenum format = ld4(m, c->sp + 8u);
    GLenum type = ld4(m, c->sp + 12u);
    uint32_t pix_addr = ld4(m, c->sp + 16u);
    GLuint tex_arg_dummy = 0; (void)tex_arg_dummy;
    GLint dummy_ifmt = (GLint)format;
    uint8_t *converted = convert_bgra_pixels(m, pix_addr, w, h, &dummy_ifmt, &format, type);
    const void *pix = converted ? (const void *)converted : (pix_addr ? gptr(m, pix_addr, 4u) : NULL);
    p_glTexSubImage2D(target, level, xoff, yoff, w, h, format, type, pix);
    free(converted);
}

static void glw_glUniform1f(Cpu *c, uint8_t *m)  { (void)m; gl_init_procs(); if (p_glUniform1f) p_glUniform1f((GLint)c->r0, f32_bits(c->r1)); }
static void glw_glUniform1fv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform1fv && c->r1) p_glUniform1fv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 4u)); }
static void glw_glUniform1i(Cpu *c, uint8_t *m)  { (void)m; gl_init_procs(); if (p_glUniform1i) p_glUniform1i((GLint)c->r0, (GLint)c->r1); }
static void glw_glUniform1iv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform1iv && c->r1) p_glUniform1iv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 4u)); }
static void glw_glUniform2fv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform2fv && c->r1) p_glUniform2fv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 8u)); }
static void glw_glUniform2iv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform2iv && c->r1) p_glUniform2iv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 8u)); }
static void glw_glUniform3fv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glUniform3fv && c->r1) {
        const GLfloat *fp = (const GLfloat *)gptr(m, c->r2, c->r1 * 12u);
        p_glUniform3fv((GLint)c->r0, (GLsizei)c->r1, fp);
    }
}
static void glw_glUniform3iv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform3iv && c->r1) p_glUniform3iv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 12u)); }
static void glw_glUniform4fv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform4fv && c->r1) p_glUniform4fv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 16u)); }
static void glw_glUniform4iv(Cpu *c, uint8_t *m) { gl_init_procs(); if (p_glUniform4iv && c->r1) p_glUniform4iv((GLint)c->r0, (GLsizei)c->r1, gptr(m, c->r2, c->r1 * 16u)); }
static void glw_glUniformMatrix4fv(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (p_glUniformMatrix4fv && c->r1) {
        const float *mat = (const float *)gptr(m, c->r3, c->r1 * 64u);
        if (g_bound_fbo == 0u && g_resolution.engine_native && g_init_eng_w > 0 &&
            mat && c->r1 >= 1 &&
            mat[0] > 0.0005f && mat[0] < 0.005f &&
            mat[1] == 0.0f && mat[4] == 0.0f &&
            mat[5] < -0.0005f && mat[5] > -0.005f &&
            mat[12] < -0.98f && mat[12] > -1.02f &&
            mat[13] > 0.98f && mat[13] < 1.02f) {
            int cw = res_width(), ch = res_height();
            float iw = 2.0f / mat[0];
            float ih = -2.0f / mat[5];
            if (g_cur_prog < MAX_GL_OBJECTS && g_prog_is_2d_ortho[g_cur_prog] &&
                (cw != g_init_eng_w || ch != g_init_eng_h) &&
                iw > (float)g_init_eng_w - 2.0f && iw < (float)g_init_eng_w + 2.0f &&
                ih > (float)g_init_eng_h - 2.0f && ih < (float)g_init_eng_h + 2.0f) {
                float patched[16];
                memcpy(patched, mat, sizeof(patched));
                patched[0] = 2.0f / (float)cw;
                patched[5] = -2.0f / (float)ch;
                p_glUniformMatrix4fv((GLint)c->r0, (GLsizei)c->r1, (GLboolean)c->r2, patched);
                return;
            }
        }
        p_glUniformMatrix4fv((GLint)c->r0, (GLsizei)c->r1, (GLboolean)c->r2, mat);
    }
}
static void glw_glUseProgram(Cpu *c, uint8_t *m) { (void)m; gl_init_procs(); g_cur_prog = c->r0; if (p_glUseProgram) p_glUseProgram(c->r0); }
static void glw_glVertexAttrib4f(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    if (p_glVertexAttrib4f) {
        p_glVertexAttrib4f(c->r0, f32_bits(c->r1), f32_bits(c->r2), f32_bits(c->r3), f32_bits(ld4(m, c->sp + 0u)));
    }
}
static void glw_glVertexAttribPointer(Cpu *c, uint8_t *m) {
    gl_init_procs();
    if (!p_glVertexAttribPointer) return;
    GLint ab = 0;
    if (p_glGetIntegerv) p_glGetIntegerv(0x8894u /* GL_ARRAY_BUFFER_BINDING */, &ab);
    uint32_t ptr_arg = ld4(m, c->sp + 4u);
    const void *ptr = ab ? (const void *)(uintptr_t)ptr_arg : (ptr_arg ? gptr(m, ptr_arg, 4u) : NULL);
    p_glVertexAttribPointer(c->r0, (GLint)c->r1, c->r2, (GLboolean)c->r3, (GLsizei)ld4(m, c->sp + 0u), ptr);
}
static void glw_glViewport(Cpu *c, uint8_t *m) {
    (void)m; gl_init_procs();
    GLint x = (GLint)c->r0, y = (GLint)c->r1;
    GLsizei w = (GLsizei)c->r2, h = (GLsizei)c->r3;
    if (g_init_eng_w == 0 && g_bound_fbo == 0u &&
        x == 0 && y == 0 && w == res_width() && h == res_height()) {
        g_init_eng_w = w;
        g_init_eng_h = h;
    }
    g_guest_vp[0] = x;
    g_guest_vp[1] = y;
    g_guest_vp[2] = (GLint)w;
    g_guest_vp[3] = (GLint)h;
    g_guest_vp_valid = 1;
    apply_guest_viewport();
}

typedef void (*GlHandlerFn)(Cpu *c, uint8_t *mem);

GlHandlerFn gl_bridge_lookup(const char *name) {
    if (!name) return NULL;
    static const struct { const char *name; GlHandlerFn fn; } k_gl[] = {
        { "glActiveTexture",           glw_glActiveTexture },
        { "glAttachShader",            glw_glAttachShader },
        { "glBindAttribLocation",      glw_glBindAttribLocation },
        { "glBindBuffer",              glw_glBindBuffer },
        { "glBindFramebuffer",         glw_glBindFramebuffer },
        { "glBindRenderbuffer",        glw_glBindRenderbuffer },
        { "glBindTexture",             glw_glBindTexture },
        { "glBlendColor",              glw_glBlendColor },
        { "glBlendEquation",           glw_glBlendEquation },
        { "glBlendFunc",               glw_glBlendFunc },
        { "glBufferData",              glw_glBufferData },
        { "glBufferSubData",           glw_glBufferSubData },
        { "glCheckFramebufferStatus",  glw_glCheckFramebufferStatus },
        { "glClear",                   glw_glClear },
        { "glClearColor",              glw_glClearColor },
        { "glClearDepthf",             glw_glClearDepthf },
        { "glClearStencil",            glw_glClearStencil },
        { "glColorMask",               glw_glColorMask },
        { "glCompileShader",           glw_glCompileShader },
        { "glCompressedTexImage2D",    glw_glCompressedTexImage2D },
        { "glCompressedTexSubImage2D", glw_glCompressedTexSubImage2D },
        { "glCopyTexSubImage2D",       glw_glCopyTexSubImage2D },
        { "glCreateProgram",           glw_glCreateProgram },
        { "glCreateShader",            glw_glCreateShader },
        { "glCullFace",                glw_glCullFace },
        { "glDeleteBuffers",           glw_glDeleteBuffers },
        { "glDeleteFramebuffers",      glw_glDeleteFramebuffers },
        { "glDeleteProgram",           glw_glDeleteProgram },
        { "glDeleteRenderbuffers",     glw_glDeleteRenderbuffers },
        { "glDeleteShader",            glw_glDeleteShader },
        { "glDeleteTextures",          glw_glDeleteTextures },
        { "glDepthFunc",               glw_glDepthFunc },
        { "glDepthMask",               glw_glDepthMask },
        { "glDepthRangef",             glw_glDepthRangef },
        { "glDisable",                 glw_glDisable },
        { "glDisableVertexAttribArray",glw_glDisableVertexAttribArray },
        { "glDrawArrays",              glw_glDrawArrays },
        { "glDrawElements",            glw_glDrawElements },
        { "glEnable",                  glw_glEnable },
        { "glEnableVertexAttribArray", glw_glEnableVertexAttribArray },
        { "glFlush",                   glw_glFlush },
        { "glFramebufferRenderbuffer", glw_glFramebufferRenderbuffer },
        { "glFramebufferTexture2D",    glw_glFramebufferTexture2D },
        { "glFrontFace",               glw_glFrontFace },
        { "glGenBuffers",              glw_glGenBuffers },
        { "glGenFramebuffers",         glw_glGenFramebuffers },
        { "glGenRenderbuffers",        glw_glGenRenderbuffers },
        { "glGenTextures",             glw_glGenTextures },
        { "glGenerateMipmap",          glw_glGenerateMipmap },
        { "glGetActiveAttrib",         glw_glGetActiveAttrib },
        { "glGetActiveUniform",        glw_glGetActiveUniform },
        { "glGetAttribLocation",       glw_glGetAttribLocation },
        { "glGetError",                glw_glGetError },
        { "glGetFloatv",               glw_glGetFloatv },
        { "glGetIntegerv",             glw_glGetIntegerv },
        { "glGetProgramInfoLog",       glw_glGetProgramInfoLog },
        { "glGetProgramiv",            glw_glGetProgramiv },
        { "glGetShaderInfoLog",        glw_glGetShaderInfoLog },
        { "glGetShaderiv",             glw_glGetShaderiv },
        { "glGetString",               glw_glGetString },
        { "glGetUniformLocation",      glw_glGetUniformLocation },
        { "glLineWidth",               glw_glLineWidth },
        { "glLinkProgram",             glw_glLinkProgram },
        { "glPixelStorei",             glw_glPixelStorei },
        { "glPolygonOffset",           glw_glPolygonOffset },
        { "glReadPixels",              glw_glReadPixels },
        { "glRenderbufferStorage",     glw_glRenderbufferStorage },
        { "glSampleCoverage",          glw_glSampleCoverage },
        { "glScissor",                 glw_glScissor },
        { "glShaderSource",            glw_glShaderSource },
        { "glStencilFunc",             glw_glStencilFunc },
        { "glStencilMask",             glw_glStencilMask },
        { "glStencilOp",               glw_glStencilOp },
        { "glTexImage2D",              glw_glTexImage2D },
        { "glTexParameterf",           glw_glTexParameterf },
        { "glTexParameteri",           glw_glTexParameteri },
        { "glTexSubImage2D",           glw_glTexSubImage2D },
        { "glUniform1f",               glw_glUniform1f },
        { "glUniform1fv",              glw_glUniform1fv },
        { "glUniform1i",               glw_glUniform1i },
        { "glUniform1iv",              glw_glUniform1iv },
        { "glUniform2fv",              glw_glUniform2fv },
        { "glUniform2iv",              glw_glUniform2iv },
        { "glUniform3fv",              glw_glUniform3fv },
        { "glUniform3iv",              glw_glUniform3iv },
        { "glUniform4fv",              glw_glUniform4fv },
        { "glUniform4iv",              glw_glUniform4iv },
        { "glUniformMatrix4fv",        glw_glUniformMatrix4fv },
        { "glUseProgram",              glw_glUseProgram },
        { "glVertexAttrib4f",          glw_glVertexAttrib4f },
        { "glVertexAttribPointer",     glw_glVertexAttribPointer },
        { "glViewport",                glw_glViewport },
    };
    for (size_t i = 0; i < sizeof(k_gl) / sizeof(k_gl[0]); i++) {
        if (strcmp(k_gl[i].name, name) == 0) return k_gl[i].fn;
    }
    return NULL;
}

int gl_bridge_call(Cpu *c, uint8_t *mem, const char *name) {
    GlHandlerFn fn = gl_bridge_lookup(name);
    if (!fn) return 0;
    fn(c, mem);
    return 1;
}

long gl_bridge_frame_draw_calls(void) {
    long n = g_draw_calls_frame;
    g_draw_calls_frame = 0;
    return n;
}

void gl_bridge_reset_letterbox(void) {
    if (video_get_aspect_mode() == VID_ASPECT_AUTO && video_get_ui_fit() == VID_FIT_FILL) return;
    gl_init_procs();
    if (!p_glClearColor || !p_glClear) return;
    if (g_scissor_enabled && p_glDisable) p_glDisable(GL_SCISSOR_TEST_ENUM);
    if (g_bound_fbo != 0u && p_glBindFramebuffer) p_glBindFramebuffer(GL_FRAMEBUFFER_ENUM, 0u);
    if (p_glColorMask) p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p_glClear(0x4000u);
    p_glClearColor(g_last_clear_color[0], g_last_clear_color[1], g_last_clear_color[2], g_last_clear_color[3]);
    if (g_bound_fbo != 0u && p_glBindFramebuffer) p_glBindFramebuffer(GL_FRAMEBUFFER_ENUM, g_bound_fbo);
    if (g_scissor_enabled && p_glEnable) p_glEnable(GL_SCISSOR_TEST_ENUM);
}

int gl_bridge_save_ppm(const char *path) {
    gl_init_procs();
    if (!p_glReadPixels) return 0;
    int w = res_width(), h = res_height();
    if (w <= 0 || h <= 0) return 0;
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!rgba) return 0;
    if (g_bound_fbo != 0u && p_glBindFramebuffer) p_glBindFramebuffer(GL_FRAMEBUFFER_ENUM, 0u);
    p_glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (g_bound_fbo != 0u && p_glBindFramebuffer) p_glBindFramebuffer(GL_FRAMEBUFFER_ENUM, g_bound_fbo);
    FILE *f = fopen(path, "wb");
    if (!f) { free(rgba); return 0; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    uint8_t *row = (uint8_t *)malloc((size_t)w * 3u);
    if (row) {
        for (int y = h - 1; y >= 0; y--) {
            const uint8_t *src = rgba + (size_t)y * (size_t)w * 4u;
            for (int x = 0; x < w; x++) {
                row[x * 3 + 0] = src[x * 4 + 0];
                row[x * 3 + 1] = src[x * 4 + 1];
                row[x * 3 + 2] = src[x * 4 + 2];
            }
            fwrite(row, 1, (size_t)w * 3u, f);
        }
        free(row);
    }
    fclose(f);
    free(rgba);
    return 1;
}
