/*
 * Self-contained ANGLE OpenGL ES 2.0 UI overlay for Fast Five PC Controls,
 * Scheme Selection, and Interactive Keyboard / Controller Rebinding.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "pc_ui.h"
#include "platform.h"
#include "resolution.h"
#include "video.h"

/* ---------------- GLES2 constants & dynamic pointers --------------------- */
typedef uint32_t GLenum;
typedef uint32_t GLuint;
typedef int32_t  GLint;
typedef int32_t  GLsizei;
typedef uint8_t  GLboolean;
typedef float    GLfloat;
typedef char     GLchar;

#define GL_FALSE                     0u
#define GL_TRUE                      1u
#define GL_TRIANGLES                 0x0004u
#define GL_SRC_ALPHA                 0x0302u
#define GL_ONE_MINUS_SRC_ALPHA       0x0303u
#define GL_CULL_FACE                 0x0B44u
#define GL_DEPTH_TEST                0x0B71u
#define GL_STENCIL_TEST              0x0B90u
#define GL_VIEWPORT                  0x0BA2u
#define GL_BLEND                     0x0BE2u
#define GL_SCISSOR_TEST              0x0C11u
#define GL_TEXTURE_2D                0x0DE1u
#define GL_UNSIGNED_BYTE             0x1401u
#define GL_FLOAT                     0x1406u
#define GL_RGBA                      0x1908u
#define GL_NEAREST                   0x2600u
#define GL_TEXTURE_MAG_FILTER        0x2800u
#define GL_TEXTURE_MIN_FILTER        0x2801u
#define GL_TEXTURE_WRAP_S            0x2802u
#define GL_TEXTURE_WRAP_T            0x2803u
#define GL_TEXTURE_BINDING_2D        0x8069u
#define GL_CLAMP_TO_EDGE             0x812Fu
#define GL_TEXTURE0                  0x84C0u
#define GL_ACTIVE_TEXTURE            0x84E0u
#define GL_ARRAY_BUFFER              0x8892u
#define GL_ARRAY_BUFFER_BINDING      0x8894u
#define GL_ELEMENT_ARRAY_BUFFER      0x8893u
#define GL_ELEMENT_ARRAY_BUFFER_BINDING 0x8895u
#define GL_FRAGMENT_SHADER           0x8B30u
#define GL_VERTEX_SHADER             0x8B31u
#define GL_COMPILE_STATUS            0x8B81u
#define GL_LINK_STATUS               0x8B82u
#define GL_CURRENT_PROGRAM           0x8B8Du
#define GL_FRAMEBUFFER               0x8D40u
#define GL_FRAMEBUFFER_BINDING       0x8CA6u
#define GL_BLEND_DST_RGB             0x80C8u
#define GL_BLEND_SRC_RGB             0x80C9u
#define GL_BLEND_DST_ALPHA           0x80CAu
#define GL_BLEND_SRC_ALPHA           0x80CBu
#define GL_COLOR_WRITEMASK           0x0C23u
#define GL_VERTEX_ATTRIB_ARRAY_ENABLED        0x8622u
#define GL_VERTEX_ATTRIB_ARRAY_SIZE           0x8623u
#define GL_VERTEX_ATTRIB_ARRAY_STRIDE         0x8624u
#define GL_VERTEX_ATTRIB_ARRAY_TYPE           0x8625u
#define GL_VERTEX_ATTRIB_ARRAY_NORMALIZED     0x886Au
#define GL_VERTEX_ATTRIB_ARRAY_POINTER        0x8645u
#define GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING 0x889Fu
#define GL_UNPACK_ALIGNMENT          0x0CF5u

#ifndef APIENTRY
#define APIENTRY __stdcall
#endif

static void (APIENTRY *q_glActiveTexture)(GLenum);
static void (APIENTRY *q_glAttachShader)(GLuint, GLuint);
static void (APIENTRY *q_glBindAttribLocation)(GLuint, GLuint, const GLchar *);
static void (APIENTRY *q_glBindBuffer)(GLenum, GLuint);
static void (APIENTRY *q_glBindFramebuffer)(GLenum, GLuint);
static void (APIENTRY *q_glBindTexture)(GLenum, GLuint);
static void (APIENTRY *q_glBlendFunc)(GLenum, GLenum);
static void (APIENTRY *q_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
static void (APIENTRY *q_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
static void (APIENTRY *q_glCompileShader)(GLuint);
static GLuint (APIENTRY *q_glCreateProgram)(void);
static GLuint (APIENTRY *q_glCreateShader)(GLenum);
static void (APIENTRY *q_glDeleteShader)(GLuint);
static void (APIENTRY *q_glDisable)(GLenum);
static void (APIENTRY *q_glDisableVertexAttribArray)(GLuint);
static void (APIENTRY *q_glDrawArrays)(GLenum, GLint, GLsizei);
static void (APIENTRY *q_glEnable)(GLenum);
static void (APIENTRY *q_glEnableVertexAttribArray)(GLuint);
static void (APIENTRY *q_glGenTextures)(GLsizei, GLuint *);
static void (APIENTRY *q_glGetIntegerv)(GLenum, GLint *);
static void (APIENTRY *q_glGetProgramiv)(GLuint, GLenum, GLint *);
static void (APIENTRY *q_glGetShaderiv)(GLuint, GLenum, GLint *);
static GLint (APIENTRY *q_glGetUniformLocation)(GLuint, const GLchar *);
static void (APIENTRY *q_glGetVertexAttribiv)(GLuint, GLenum, GLint *);
static void (APIENTRY *q_glGetVertexAttribPointerv)(GLuint, GLenum, void **);
static GLboolean (APIENTRY *q_glIsEnabled)(GLenum);
static void (APIENTRY *q_glLinkProgram)(GLuint);
static void (APIENTRY *q_glPixelStorei)(GLenum, GLint);
static void (APIENTRY *q_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
static void (APIENTRY *q_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
static void (APIENTRY *q_glTexParameteri)(GLenum, GLenum, GLint);
static void (APIENTRY *q_glUniform1i)(GLint, GLint);
static void (APIENTRY *q_glUseProgram)(GLuint);
static void (APIENTRY *q_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
static void (APIENTRY *q_glViewport)(GLint, GLint, GLsizei, GLsizei);

static int    g_gl_ready = 0;
static GLuint g_prog = 0u;
static GLint  g_u_tex = -1;
static GLuint g_atlas_tex = 0u;

/* Vertex batching (x, y, u, v, r, g, b, a) */
#define MAX_UI_VERTS (16384 * 6)
typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
} UiVert;

static UiVert g_verts[MAX_UI_VERTS];
static int    g_vcount = 0;

/* ---------------- Compact 5x7 Font (ASCII 32..95) ------------------------ */
/* Each glyph is 5 columns (left-to-right), 7 rows (bits 0..6, bit 0 = top). */
static const uint8_t k_font5x7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* 32 ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* 33 '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* 34 '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* 35 '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* 36 '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* 37 '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* 38 '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* 39 ''' */
    {0x00,0x1C,0x22,0x41,0x00}, /* 40 '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* 41 ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* 42 '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* 43 '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* 44 ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* 45 '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* 46 '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* 47 '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 48 '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* 49 '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* 50 '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* 51 '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* 52 '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* 53 '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 54 '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* 55 '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* 56 '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* 57 '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* 58 ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* 59 ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* 60 '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* 61 '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* 62 '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* 63 '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* 64 '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 65 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 66 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 67 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 68 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 69 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 70 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 71 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 72 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 73 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 74 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 75 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 76 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 77 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 78 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 79 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 80 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 81 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 82 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 83 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 84 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 85 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 86 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 87 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 88 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 89 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 90 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* 91 '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* 92 '\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* 93 ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* 94 '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* 95 '_' */
};

#define ATLAS_W 512
#define ATLAS_H 16

static int load_gl(void) {
    if (g_gl_ready == 1) return 1;
    if (g_gl_ready < 0) return 0;

#define QGL(fn) q_##fn = (void *)platform_gl_proc(#fn); if (!q_##fn) { g_gl_ready = -1; return 0; }
    QGL(glActiveTexture)
    QGL(glAttachShader)
    QGL(glBindAttribLocation)
    QGL(glBindBuffer)
    QGL(glBindFramebuffer)
    QGL(glBindTexture)
    QGL(glBlendFunc)
    QGL(glBlendFuncSeparate)
    QGL(glColorMask)
    QGL(glCompileShader)
    QGL(glCreateProgram)
    QGL(glCreateShader)
    QGL(glDeleteShader)
    QGL(glDisable)
    QGL(glDisableVertexAttribArray)
    QGL(glDrawArrays)
    QGL(glEnable)
    QGL(glEnableVertexAttribArray)
    QGL(glGenTextures)
    QGL(glGetIntegerv)
    QGL(glGetProgramiv)
    QGL(glGetShaderiv)
    QGL(glGetUniformLocation)
    QGL(glGetVertexAttribiv)
    QGL(glGetVertexAttribPointerv)
    QGL(glIsEnabled)
    QGL(glLinkProgram)
    QGL(glPixelStorei)
    QGL(glShaderSource)
    QGL(glTexImage2D)
    QGL(glTexParameteri)
    QGL(glUniform1i)
    QGL(glUseProgram)
    QGL(glVertexAttribPointer)
    QGL(glViewport)
#undef QGL

    static const char *k_vs =
        "attribute vec2 a_pos;\n"
        "attribute vec2 a_uv;\n"
        "attribute vec4 a_col;\n"
        "varying vec2 v_uv;\n"
        "varying vec4 v_col;\n"
        "void main() {\n"
        "  v_uv = a_uv;\n"
        "  v_col = a_col;\n"
        "  gl_Position = vec4(a_pos, 0.0, 1.0);\n"
        "}\n";
    static const char *k_fs =
        "precision mediump float;\n"
        "uniform sampler2D u_tex;\n"
        "varying vec2 v_uv;\n"
        "varying vec4 v_col;\n"
        "void main() {\n"
        "  vec4 t = texture2D(u_tex, v_uv);\n"
        "  gl_FragColor = v_col * t;\n"
        "}\n";

    GLuint vs = q_glCreateShader(GL_VERTEX_SHADER);
    GLuint fs = q_glCreateShader(GL_FRAGMENT_SHADER);
    q_glShaderSource(vs, 1, &k_vs, NULL);
    q_glShaderSource(fs, 1, &k_fs, NULL);
    q_glCompileShader(vs);
    q_glCompileShader(fs);
    GLint okv = 0, okf = 0;
    q_glGetShaderiv(vs, GL_COMPILE_STATUS, &okv);
    q_glGetShaderiv(fs, GL_COMPILE_STATUS, &okf);
    if (!okv || !okf) {
        q_glDeleteShader(vs);
        q_glDeleteShader(fs);
        g_gl_ready = -1;
        return 0;
    }

    g_prog = q_glCreateProgram();
    q_glAttachShader(g_prog, vs);
    q_glAttachShader(g_prog, fs);
    q_glBindAttribLocation(g_prog, 0u, "a_pos");
    q_glBindAttribLocation(g_prog, 1u, "a_uv");
    q_glBindAttribLocation(g_prog, 2u, "a_col");
    q_glLinkProgram(g_prog);
    q_glDeleteShader(vs);
    q_glDeleteShader(fs);
    GLint okl = 0;
    q_glGetProgramiv(g_prog, GL_LINK_STATUS, &okl);
    if (!okl) {
        g_gl_ready = -1;
        return 0;
    }
    g_u_tex = q_glGetUniformLocation(g_prog, "u_tex");

    /* Build 512x16 RGBA atlas: cell 0 (x=0..4, y=0..4) is solid white (for rects);
     * glyphs 32..95 placed at x = (g - 32 + 1) * 6, y = 1..8 (5x7 px). */
    static uint8_t atlas[ATLAS_H][ATLAS_W][4];
    memset(atlas, 0, sizeof(atlas));
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 5; x++) {
            atlas[y][x][0] = 255;
            atlas[y][x][1] = 255;
            atlas[y][x][2] = 255;
            atlas[y][x][3] = 255;
        }
    }
    for (int gi = 0; gi < 64; gi++) {
        int gx = (gi + 1) * 6;
        for (int col = 0; col < 5; col++) {
            uint8_t bits = k_font5x7[gi][col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1u << row)) {
                    atlas[1 + row][gx + col][0] = 255;
                    atlas[1 + row][gx + col][1] = 255;
                    atlas[1 + row][gx + col][2] = 255;
                    atlas[1 + row][gx + col][3] = 255;
                }
            }
        }
    }

    GLint prev_tex = 0, prev_align = 4;
    q_glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    q_glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
    q_glGenTextures(1, &g_atlas_tex);
    q_glBindTexture(GL_TEXTURE_2D, g_atlas_tex);
    q_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    q_glTexImage2D(GL_TEXTURE_2D, 0, (GLint)GL_RGBA, ATLAS_W, ATLAS_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas);
    q_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)GL_NEAREST);
    q_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)GL_NEAREST);
    q_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)GL_CLAMP_TO_EDGE);
    q_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)GL_CLAMP_TO_EDGE);
    q_glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
    q_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);

    g_gl_ready = 1;
    return 1;
}

/* Convert 800x480 virtual UI coordinate to NDC [-1, 1] via current resolution mapping */
static void to_ndc(float dx, float dy, float *nx, float *ny) {
    double fx = 0.0, fy = 0.0;
    fast5_resolution_to_frame((double)dx, (double)dy, &fx, &fy);
    int fw = res_width();
    int fh = res_height();
    if (fw <= 0) fw = 1920;
    if (fh <= 0) fh = 1080;
    *nx = (float)(2.0 * fx / (double)fw - 1.0);
    *ny = (float)(1.0 - 2.0 * fy / (double)fh);
}

static void push_quad(float x0, float y0, float x1, float y1,
                      float u0, float v0, float u1, float v1,
                      uint32_t rgba) {
    if (g_vcount + 6 > MAX_UI_VERTS) return;
    float r = (float)((rgba >> 24) & 0xFFu) / 255.0f;
    float g = (float)((rgba >> 16) & 0xFFu) / 255.0f;
    float b = (float)((rgba >> 8)  & 0xFFu) / 255.0f;
    float a = (float)(rgba & 0xFFu) / 255.0f;
    float nx0, ny0, nx1, ny1;
    to_ndc(x0, y0, &nx0, &ny0);
    to_ndc(x1, y1, &nx1, &ny1);

    UiVert *v = &g_verts[g_vcount];
    v[0] = (UiVert){ nx0, ny0, u0, v0, r, g, b, a };
    v[1] = (UiVert){ nx1, ny0, u1, v0, r, g, b, a };
    v[2] = (UiVert){ nx1, ny1, u1, v1, r, g, b, a };
    v[3] = (UiVert){ nx0, ny0, u0, v0, r, g, b, a };
    v[4] = (UiVert){ nx1, ny1, u1, v1, r, g, b, a };
    v[5] = (UiVert){ nx0, ny1, u0, v1, r, g, b, a };
    g_vcount += 6;
}

static void draw_rect(float x, float y, float w, float h, uint32_t rgba) {
    float u = 2.5f / (float)ATLAS_W;
    float v = 2.5f / (float)ATLAS_H;
    push_quad(x, y, x + w, y + h, u, v, u, v, rgba);
}

static void draw_border(float x, float y, float w, float h, float t, uint32_t rgba) {
    draw_rect(x, y, w, t, rgba);
    draw_rect(x, y + h - t, w, t, rgba);
    draw_rect(x, y + t, t, h - 2.0f * t, rgba);
    draw_rect(x + w - t, y + t, t, h - 2.0f * t, rgba);
}

static float measure_text(const char *s, float scale) {
    if (!s || !*s) return 0.0f;
    int len = (int)strlen(s);
    return (float)(len * 6 - 1) * scale;
}

static void draw_text(const char *s, float x, float y, float scale, uint32_t rgba, int align) {
    if (!s || !*s) return;
    float tw = measure_text(s, scale);
    float cx = x;
    if (align == 1) cx -= tw * 0.5f;
    else if (align == 2) cx -= tw;

    /* Subtle dark drop shadow for legibility */
    uint32_t shadow = 0x000000B0u | ((rgba & 0xFFu) >> 1);
    for (int pass = 0; pass < 2; pass++) {
        float px = cx + (pass == 0 ? scale * 0.45f : 0.0f);
        float py = y  + (pass == 0 ? scale * 0.45f : 0.0f);
        uint32_t col = (pass == 0) ? shadow : rgba;
        for (const char *p = s; *p; p++) {
            unsigned char ch = (unsigned char)toupper((unsigned char)*p);
            if (ch < 32u || ch > 95u) ch = '?';
            if (ch != ' ') {
                int gi = (int)(ch - 32u);
                int gx = (gi + 1) * 6;
                float u0 = ((float)gx + 0.05f) / (float)ATLAS_W;
                float u1 = ((float)(gx + 5) - 0.05f) / (float)ATLAS_W;
                float v0 = 1.05f / (float)ATLAS_H;
                float v1 = 7.95f / (float)ATLAS_H;
                push_quad(px, py, px + 5.0f * scale, py + 7.0f * scale, u0, v0, u1, v1, col);
            }
            px += 6.0f * scale;
        }
    }
}

/* ---------------- Interactive Menu State & Layout ------------------------ */
static int   g_open = 0;
static int   g_tab = 0; /* 0 = Controls, 1 = Video & Display */
static int   g_in_race = 0;
static int   g_menu_open = 0;
static int   g_controls_menu_open = 0;
static float g_hover_dx = -1.0f, g_hover_dy = -1.0f;

/* Focus index for keyboard/gamepad navigation:
 * Tab 0 (Controls): 0..3 = Config cards, 4..11 = Actions, 12 = Reset, 13 = Close
 * Tab 1 (Video):    0..9 = 10 Video rows, 12 = Reset, 13 = Close */
static int   g_focus_row = 0;
static int   g_focus_col = 0; /* 0 or 1 for rows 0..1, 4..11 */

typedef struct { float x, y, w, h; } UiRect;

static const UiRect k_pill_rect = { 526.0f,  8.0f, 264.0f, 26.0f };
static const UiRect k_tab_ctrl  = {  54.0f, 29.0f, 146.0f, 24.0f };
static const UiRect k_tab_vid   = { 206.0f, 29.0f, 178.0f, 24.0f };
static const UiRect k_cfg_rects[4] = {
    {  58.0f,  70.0f, 336.0f, 24.0f }, /* 0: Scheme */
    { 406.0f,  70.0f, 336.0f, 24.0f }, /* 1: Auto-Accel */
    {  58.0f, 100.0f, 336.0f, 24.0f }, /* 2: Sensitivity */
    { 406.0f, 100.0f, 336.0f, 24.0f }, /* 3: Deadzone */
};
static UiRect row_kb_rect(int act) {
    return (UiRect){ 286.0f, 152.0f + (float)act * 28.0f, 214.0f, 24.0f };
}
static UiRect row_pad_rect(int act) {
    return (UiRect){ 512.0f, 152.0f + (float)act * 28.0f, 230.0f, 24.0f };
}
#define VID_ROW_COUNT 10
typedef struct {
    const char *name;
    int step_row;
    int label_idx;
} VideoRowDef;
static const VideoRowDef k_vid_rows[VID_ROW_COUNT] = {
    { "DISPLAY MODE",           0, 0 },
    { "SCREEN RESOLUTION",      1, 1 },
    { "ASPECT RATIO",           2, 2 },
    { "2D HUD & MENU FIT",      3, 9 },
    { "GRAPHICS QUALITY",       4, 5 },
    { "DRAW DISTANCE",          5, 6 },
    { "ANISOTROPIC FILTER",     6, 7 },
    { "CAMERA FOV",             7, 8 },
    { "FRAME RATE LIMIT",       8, 3 },
    { "VERTICAL SYNC (VSYNC)",  9, 4 },
};
static UiRect vid_val_rect(int row) {
    return (UiRect){ 300.0f, 76.0f + (float)row * 29.0f, 442.0f, 24.0f };
}
static const UiRect k_btn_reset = { 360.0f, 412.0f, 182.0f, 30.0f };
static const UiRect k_btn_close = { 554.0f, 412.0f, 188.0f, 30.0f };
static const UiRect k_btn_top_x = { 662.0f,  30.0f,  80.0f, 22.0f };

static int hit_rect(UiRect r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static int shortcut_visible(void) {
    return !g_open && (!g_in_race || g_menu_open || g_controls_menu_open);
}

void pc_ui_open(void) {
    controls_clear_pressed_states();
    controls_cancel_capture();
    g_open = 1;
}

void pc_ui_close(void) {
    controls_cancel_capture();
    controls_clear_pressed_states();
    g_open = 0;
}

void pc_ui_toggle(void) {
    if (g_open) pc_ui_close();
    else pc_ui_open();
}

void pc_ui_toggle_tab(int tab) {
    int t = (tab == 1) ? 1 : 0;
    if (!g_open) {
        g_tab = t;
        g_focus_row = 0;
        pc_ui_open();
    } else if (g_tab != t) {
        controls_cancel_capture();
        g_tab = t;
        g_focus_row = 0;
    } else {
        pc_ui_close();
    }
}

int pc_ui_is_open(void) { return g_open; }

void pc_ui_set_context(int in_race, int menu_open, int controls_menu_open) {
    g_in_race = in_race;
    g_menu_open = menu_open;
    g_controls_menu_open = controls_menu_open;
}

static void adjust_row(int row, int dir) {
    if (row == 0) {
        controls_cycle_scheme();
    } else if (row == 1) {
        controls_set_auto_accel(!controls_get_auto_accel());
    } else if (row == 2) {
        int s = controls_get_sensitivity() + dir * 10;
        if (s < 10) s = 10;
        if (s > 100) s = 100;
        controls_set_sensitivity(s);
    } else if (row == 3) {
        if (dir == 0) controls_cycle_deadzone();
        else {
            int d = controls_get_deadzone() + dir * 5;
            if (d < 5) d = 5;
            if (d > 40) d = 40;
            controls_set_deadzone(d);
        }
    }
}

static void activate_focused(void) {
    if (g_tab == 1) {
        if (g_focus_row >= 0 && g_focus_row < VID_ROW_COUNT) {
            video_step_setting(k_vid_rows[g_focus_row].step_row, +1);
        } else if (g_focus_row == 12) {
            video_reset_defaults();
            video_save();
            video_apply_display_mode();
        } else if (g_focus_row == 13) {
            pc_ui_close();
        }
        return;
    }
    if (g_focus_row <= 3) {
        adjust_row(g_focus_row, +1);
    } else if (g_focus_row < 4 + PC_ACT_COUNT) {
        int act = g_focus_row - 4;
        controls_begin_capture_slot((PcAction)act, g_focus_col == 0 ? 1 : 2);
    } else if (g_focus_row == 12) {
        controls_reset_defaults();
        controls_save();
    } else if (g_focus_row == 13) {
        pc_ui_close();
    }
}

int pc_ui_handle_mouse(int action, int button, int host_x, int host_y) {
    double dx = 0.0, dy = 0.0;
    fast5_resolution_to_design((double)host_x, (double)host_y, &dx, &dy);
    float mx = (float)dx, my = (float)dy;
    g_hover_dx = mx;
    g_hover_dy = my;

    if (!g_open) {
        if (shortcut_visible() && action == 0 && button == 0 && hit_rect(k_pill_rect, mx, my)) {
            pc_ui_open();
            return 1;
        }
        return 0;
    }

    if (action != 0) return 1; /* block drags/ups from passing to game while open */

    if (controls_is_capturing()) {
        controls_cancel_capture();
        return 1;
    }

    if (button == 0) {
        if (hit_rect(k_tab_ctrl, mx, my)) {
            g_tab = 0;
            g_focus_row = 0;
            return 1;
        }
        if (hit_rect(k_tab_vid, mx, my)) {
            g_tab = 1;
            g_focus_row = 0;
            return 1;
        }
        if (hit_rect(k_btn_top_x, mx, my) || hit_rect(k_btn_close, mx, my)) {
            pc_ui_close();
            return 1;
        }
        if (hit_rect(k_btn_reset, mx, my)) {
            g_focus_row = 12;
            if (g_tab == 1) {
                video_reset_defaults();
                video_save();
                video_apply_display_mode();
            } else {
                controls_reset_defaults();
                controls_save();
            }
            return 1;
        }
        if (g_tab == 1) {
            for (int r = 0; r < VID_ROW_COUNT; r++) {
                UiRect vr = vid_val_rect(r);
                if (hit_rect(vr, mx, my)) {
                    g_focus_row = r;
                    int dir = (mx < vr.x + vr.w * 0.40f) ? -1 : +1;
                    video_step_setting(k_vid_rows[r].step_row, dir);
                    return 1;
                }
            }
            return 1;
        }
        for (int i = 0; i < 4; i++) {
            if (hit_rect(k_cfg_rects[i], mx, my)) {
                g_focus_row = i;
                int dir = (mx < k_cfg_rects[i].x + k_cfg_rects[i].w * 0.65f) ? -1 : +1;
                if (i <= 1) dir = +1;
                adjust_row(i, dir);
                return 1;
            }
        }
        for (int a = 0; a < PC_ACT_COUNT; a++) {
            if (hit_rect(row_kb_rect(a), mx, my)) {
                g_focus_row = 4 + a;
                g_focus_col = 0;
                controls_begin_capture_slot((PcAction)a, 1);
                return 1;
            }
            if (hit_rect(row_pad_rect(a), mx, my)) {
                g_focus_row = 4 + a;
                g_focus_col = 1;
                controls_begin_capture_slot((PcAction)a, 2);
                return 1;
            }
        }
    } else if (button == 1 && g_tab == 0) {
        for (int a = 0; a < PC_ACT_COUNT; a++) {
            if (hit_rect(row_kb_rect(a), mx, my)) {
                controls_clear_bind((PcAction)a, 0);
                return 1;
            }
            if (hit_rect(row_pad_rect(a), mx, my)) {
                controls_clear_bind((PcAction)a, 1);
                return 1;
            }
        }
    }
    return 1;
}

int pc_ui_handle_key(uint16_t vk, int is_down) {
    if (!g_open) return 0;
    if (!is_down) return 1;
    if (controls_is_capturing()) return 1;

    if (vk == VK_TAB) {
        g_tab = !g_tab;
        g_focus_row = 0;
        return 1;
    }

    if (g_tab == 1) {
        switch (vk) {
        case VK_ESCAPE:
        case VK_BACK:
            pc_ui_close();
            return 1;
        case VK_UP:
            if (g_focus_row > 0 && g_focus_row < VID_ROW_COUNT) g_focus_row--;
            else if (g_focus_row >= 12) g_focus_row = VID_ROW_COUNT - 1;
            else g_focus_row = 13;
            return 1;
        case VK_DOWN:
            if (g_focus_row >= 0 && g_focus_row < VID_ROW_COUNT - 1) g_focus_row++;
            else if (g_focus_row == VID_ROW_COUNT - 1) g_focus_row = 13;
            else g_focus_row = 0;
            return 1;
        case VK_LEFT:
            if (g_focus_row >= 0 && g_focus_row < VID_ROW_COUNT) {
                video_step_setting(k_vid_rows[g_focus_row].step_row, -1);
            } else if (g_focus_row == 13) {
                g_focus_row = 12;
            }
            return 1;
        case VK_RIGHT:
            if (g_focus_row >= 0 && g_focus_row < VID_ROW_COUNT) {
                video_step_setting(k_vid_rows[g_focus_row].step_row, +1);
            } else if (g_focus_row == 12) {
                g_focus_row = 13;
            }
            return 1;
        case VK_RETURN:
        case VK_SPACE:
            activate_focused();
            return 1;
        default:
            return 1;
        }
    }

    switch (vk) {
    case VK_ESCAPE:
    case VK_BACK:
        pc_ui_close();
        return 1;
    case VK_UP:
        if (g_focus_row >= 2 && g_focus_row <= 3) g_focus_row -= 2;
        else if (g_focus_row == 4) g_focus_row = 2;
        else if (g_focus_row > 4 && g_focus_row <= 11) g_focus_row--;
        else if (g_focus_row >= 12) g_focus_row = 11;
        else if (g_focus_row <= 1) g_focus_row = 13;
        return 1;
    case VK_DOWN:
        if (g_focus_row <= 1) g_focus_row += 2;
        else if (g_focus_row >= 2 && g_focus_row <= 3) g_focus_row = 4;
        else if (g_focus_row >= 4 && g_focus_row < 11) g_focus_row++;
        else if (g_focus_row == 11) g_focus_row = 13;
        else if (g_focus_row >= 12) g_focus_row = 0;
        return 1;
    case VK_LEFT:
        if (g_focus_row == 1) g_focus_row = 0;
        else if (g_focus_row == 3) g_focus_row = 2;
        else if (g_focus_row == 2) adjust_row(2, -1);
        else if (g_focus_row >= 4 && g_focus_row <= 11) g_focus_col = 0;
        else if (g_focus_row == 13) g_focus_row = 12;
        return 1;
    case VK_RIGHT:
        if (g_focus_row == 0) g_focus_row = 1;
        else if (g_focus_row == 2) adjust_row(2, +1);
        else if (g_focus_row >= 4 && g_focus_row <= 11) g_focus_col = 1;
        else if (g_focus_row == 12) g_focus_row = 13;
        return 1;
    case VK_RETURN:
    case VK_SPACE:
        activate_focused();
        return 1;
    case VK_DELETE:
        if (g_focus_row >= 4 && g_focus_row < 4 + PC_ACT_COUNT) {
            controls_clear_bind((PcAction)(g_focus_row - 4), g_focus_col);
        }
        return 1;
    default:
        return 1;
    }
}

static void render_pill(void) {
    int hov = hit_rect(k_pill_rect, g_hover_dx, g_hover_dy);
    uint32_t bg = hov ? 0x16324EE8u : 0x0B182AE0u;
    uint32_t bd = hov ? 0xFFCC33FFu : 0x33D6FFFFu;
    draw_rect(k_pill_rect.x, k_pill_rect.y, k_pill_rect.w, k_pill_rect.h, bg);
    draw_border(k_pill_rect.x, k_pill_rect.y, k_pill_rect.w, k_pill_rect.h, 1.5f, bd);
    draw_text("PC VIDEO [F3] & CONTROLS [F4]",
              k_pill_rect.x + k_pill_rect.w * 0.5f, k_pill_rect.y + 8.0f, 1.35f,
              hov ? 0xFFDD55FFu : 0xFFFFFFFFu, 1);
}

static void render_full_menu(void) {
    /* Process controller navigation inside the PC UI overlay */
    int nav = controls_poll_ui_nav_edges();
    if (nav && !controls_is_capturing()) {
        if (nav & 0x01) pc_ui_handle_key(VK_UP, 1);
        if (nav & 0x02) pc_ui_handle_key(VK_DOWN, 1);
        if (nav & 0x04) pc_ui_handle_key(VK_LEFT, 1);
        if (nav & 0x08) pc_ui_handle_key(VK_RIGHT, 1);
        if (nav & 0x10) activate_focused();
        if (nav & 0x20) pc_ui_close();
    }

    draw_rect(0.0f, 0.0f, 800.0f, 480.0f, 0x060A14C8u);

    /* Main modal window */
    draw_rect(44.0f, 22.0f, 712.0f, 436.0f, 0x0E1522ECu);
    draw_rect(44.0f, 22.0f, 712.0f,  40.0f, 0x162236FFu);
    draw_border(44.0f, 22.0f, 712.0f, 436.0f, 1.5f, 0x33AADDFFu);
    draw_rect(44.0f, 61.0f, 712.0f, 1.5f, 0xFFAA22CCu);

    /* Header Tab Switchers */
    {
        int c_act = (g_tab == 0);
        int c_hov = hit_rect(k_tab_ctrl, g_hover_dx, g_hover_dy);
        draw_rect(k_tab_ctrl.x, k_tab_ctrl.y, k_tab_ctrl.w, k_tab_ctrl.h,
                  c_act ? 0x2A3F5FEEu : (c_hov ? 0x1D2F48EEu : 0x111C2DEEu));
        draw_border(k_tab_ctrl.x, k_tab_ctrl.y, k_tab_ctrl.w, k_tab_ctrl.h, 1.2f,
                    c_act ? 0xFFBB33FFu : 0x35537AFFu);
        draw_text("CONTROLS [F4]", k_tab_ctrl.x + k_tab_ctrl.w * 0.5f, k_tab_ctrl.y + 7.5f, 1.4f,
                  c_act ? 0xFFDD66FFu : 0x99BBDDEEu, 1);

        int v_act = (g_tab == 1);
        int v_hov = hit_rect(k_tab_vid, g_hover_dx, g_hover_dy);
        draw_rect(k_tab_vid.x, k_tab_vid.y, k_tab_vid.w, k_tab_vid.h,
                  v_act ? 0x2A3F5FEEu : (v_hov ? 0x1D2F48EEu : 0x111C2DEEu));
        draw_border(k_tab_vid.x, k_tab_vid.y, k_tab_vid.w, k_tab_vid.h, 1.2f,
                    v_act ? 0x44EEFFFFu : 0x35537AFFu);
        draw_text("VIDEO & DISPLAY [F3]", k_tab_vid.x + k_tab_vid.w * 0.5f, k_tab_vid.y + 7.5f, 1.4f,
                  v_act ? 0x44EEFFFFu : 0x99BBDDEEu, 1);
    }

    if (g_tab == 0) {
        char dev[64], dev_line[80];
        controls_format_device_status(dev, sizeof(dev));
        snprintf(dev_line, sizeof(dev_line), "PAD: %s", dev);
        draw_text(dev_line, 648.0f, 37.0f, 1.3f, controls_gamepad_connected() ? 0x44EE99FFu : 0xAABBCCFFu, 2);
    } else {
        char stat[64];
        video_format_status_line(stat, sizeof(stat));
        draw_text(stat, 648.0f, 37.0f, 1.3f, 0x44EEFFFFu, 2);
    }

    /* Top Close [X] button */
    {
        int hov = hit_rect(k_btn_top_x, g_hover_dx, g_hover_dy);
        draw_rect(k_btn_top_x.x, k_btn_top_x.y, k_btn_top_x.w, k_btn_top_x.h, hov ? 0x992222EEu : 0x331822EEu);
        draw_border(k_btn_top_x.x, k_btn_top_x.y, k_btn_top_x.w, k_btn_top_x.h, 1.0f, hov ? 0xFF6666FFu : 0x6688AAFFu);
        draw_text("CLOSE", k_btn_top_x.x + k_btn_top_x.w * 0.5f, k_btn_top_x.y + 6.0f, 1.4f, 0xFFFFFFFFu, 1);
    }

    if (g_tab == 1) {
        for (int r = 0; r < VID_ROW_COUNT; r++) {
            float ry = 76.0f + (float)r * 29.0f;
            UiRect vr = vid_val_rect(r);
            int foc = (g_focus_row == r) || hit_rect(vr, g_hover_dx, g_hover_dy);
            draw_rect(58.0f, ry, 232.0f, 24.0f, foc ? 0x1A2C46CCu : 0x101826AAu);
            draw_text(k_vid_rows[r].name, 66.0f, ry + 7.0f, 1.42f,
                      foc ? 0xFFDD66FFu : 0xDDE6F2FFu, 0);

            draw_rect(vr.x, vr.y, vr.w, vr.h, foc ? 0x1F3B5EEEu : 0x142238EEu);
            draw_border(vr.x, vr.y, vr.w, vr.h, 1.0f, foc ? 0x44DDFFFFu : 0x2E4A6EFFu);

            char lbl[64];
            video_format_button_label(k_vid_rows[r].label_idx, lbl, sizeof(lbl));
            const char *colon = strchr(lbl, ':');
            const char *val = (colon && colon[1] == ' ') ? colon + 2 : lbl;

            draw_text("<", vr.x + 16.0f, vr.y + 7.0f, 1.45f, foc ? 0xFFDD66FFu : 0x77AADDFFu, 1);
            draw_text(val, vr.x + vr.w * 0.5f, vr.y + 7.0f, 1.45f, foc ? 0xFFFFFFFFu : 0x99EEFFFFu, 1);
            draw_text(">", vr.x + vr.w - 16.0f, vr.y + 7.0f, 1.45f, foc ? 0xFFDD66FFu : 0x77AADDFFu, 1);
        }

        draw_rect(58.0f, 382.0f, 684.0f, 1.0f, 0x2A4160FFu);
        draw_text("LEFT/RIGHT OR CLICK < > TO ADJUST  -  TAB = SWITCH TAB  -  F11 = FULLSCREEN",
                  400.0f, 391.0f, 1.25f, 0x88AACCFFu, 1);

        int rf = (g_focus_row == 12) || hit_rect(k_btn_reset, g_hover_dx, g_hover_dy);
        draw_rect(k_btn_reset.x, k_btn_reset.y, k_btn_reset.w, k_btn_reset.h, rf ? 0x4A2B18EEu : 0x251814EEu);
        draw_border(k_btn_reset.x, k_btn_reset.y, k_btn_reset.w, k_btn_reset.h, 1.2f, rf ? 0xFFAA33FFu : 0x775533FFu);
        draw_text("RESET VIDEO", k_btn_reset.x + k_btn_reset.w * 0.5f, k_btn_reset.y + 10.0f, 1.45f, 0xFFDD99FFu, 1);

        int cf = (g_focus_row == 13) || hit_rect(k_btn_close, g_hover_dx, g_hover_dy);
        draw_rect(k_btn_close.x, k_btn_close.y, k_btn_close.w, k_btn_close.h, cf ? 0x1A5238EEu : 0x123228EEu);
        draw_border(k_btn_close.x, k_btn_close.y, k_btn_close.w, k_btn_close.h, 1.2f, cf ? 0x44FFAAFFu : 0x339966FFu);
        draw_text("SAVE & BACK [ESC]", k_btn_close.x + k_btn_close.w * 0.5f, k_btn_close.y + 10.0f, 1.45f, 0xCCFFDDFFu, 1);
        return;
    }

    /* 4 Scheme / Tuning cards */
    for (int i = 0; i < 4; i++) {
        UiRect r = k_cfg_rects[i];
        int foc = (g_focus_row == i) || hit_rect(r, g_hover_dx, g_hover_dy);
        draw_rect(r.x, r.y, r.w, r.h, foc ? 0x1D3352EEu : 0x131F32EEu);
        draw_border(r.x, r.y, r.w, r.h, 1.0f, foc ? 0xFFBB33FFu : 0x2F4B70FFu);

        char lbl[64];
        if (i == 0) {
            snprintf(lbl, sizeof(lbl), "SCHEME: %s",
                     controls_get_scheme() == PC_SCHEME_PC ? "PC (KB + CONTROLLER)" : "LEGACY (TOUCH / TILT)");
        } else if (i == 1) {
            snprintf(lbl, sizeof(lbl), "AUTO-ACCELERATE: %s",
                     controls_get_auto_accel() ? "ON" : "OFF (MANUAL)");
        } else if (i == 2) {
            snprintf(lbl, sizeof(lbl), "STEER SENSITIVITY:  < %d%% >", controls_get_sensitivity());
        } else {
            snprintf(lbl, sizeof(lbl), "ANALOG DEADZONE:    < %d%% >", controls_get_deadzone());
        }
        uint32_t tc = (i == 0 && controls_get_scheme() == PC_SCHEME_PC) ? 0x44E8FFFFu : 0xFFFFFFFFu;
        if (foc) tc = 0xFFDD66FFu;
        draw_text(lbl, r.x + r.w * 0.5f, r.y + 7.0f, 1.4f, tc, 1);
    }

    /* Table headers */
    draw_text("ACTION", 64.0f, 134.0f, 1.35f, 0x88AACCFFu, 0);
    draw_text("KEYBOARD (R-CLK=CLEAR)", 393.0f, 134.0f, 1.35f, 0x88AACCFFu, 1);
    draw_text("CONTROLLER (R-CLK=CLEAR)", 627.0f, 134.0f, 1.35f, 0x88AACCFFu, 1);
    draw_rect(58.0f, 146.0f, 684.0f, 1.0f, 0x2A4160FFu);

    /* 8 Rebindable Actions */
    int cap_act = controls_capturing_action();
    int cap_slot = controls_capturing_slot();

    for (int a = 0; a < PC_ACT_COUNT; a++) {
        float ry = 152.0f + (float)a * 28.0f;
        int row_foc = (g_focus_row == 4 + a);
        draw_rect(58.0f, ry, 222.0f, 24.0f, row_foc ? 0x1A2C46CCu : 0x101826AAu);
        draw_text(controls_action_name((PcAction)a), 66.0f, ry + 7.0f, 1.45f,
                  row_foc ? 0xFFDD66FFu : 0xDDE6F2FFu, 0);

        /* KB Slot */
        UiRect kr = row_kb_rect(a);
        int k_cap = (cap_act == a && (cap_slot == 0 || cap_slot == 1));
        int k_foc = (row_foc && g_focus_col == 0) || hit_rect(kr, g_hover_dx, g_hover_dy);
        draw_rect(kr.x, kr.y, kr.w, kr.h, k_cap ? 0x553308EEu : (k_foc ? 0x1F3B5EEEu : 0x142238EEu));
        draw_border(kr.x, kr.y, kr.w, kr.h, 1.0f, k_cap ? 0xFFAA00FFu : (k_foc ? 0x44DDFFFFu : 0x2E4A6EFFu));
        char kbuf[48];
        if (k_cap) snprintf(kbuf, sizeof(kbuf), "PRESS KEY...");
        else controls_format_kb_label((PcAction)a, kbuf, sizeof(kbuf));
        draw_text(kbuf, kr.x + kr.w * 0.5f, kr.y + 7.0f, 1.4f,
                  k_cap ? 0xFFDD44FFu : 0xFFFFFFFFu, 1);

        /* Pad Slot */
        UiRect pr = row_pad_rect(a);
        int p_cap = (cap_act == a && (cap_slot == 0 || cap_slot == 2));
        int p_foc = (row_foc && g_focus_col == 1) || hit_rect(pr, g_hover_dx, g_hover_dy);
        draw_rect(pr.x, pr.y, pr.w, pr.h, p_cap ? 0x553308EEu : (p_foc ? 0x1F3B5EEEu : 0x142238EEu));
        draw_border(pr.x, pr.y, pr.w, pr.h, 1.0f, p_cap ? 0xFFAA00FFu : (p_foc ? 0x44DDFFFFu : 0x2E4A6EFFu));
        char pbuf[48];
        if (p_cap) snprintf(pbuf, sizeof(pbuf), "PRESS PAD BUTTON...");
        else controls_format_pad_label((PcAction)a, pbuf, sizeof(pbuf));
        draw_text(pbuf, pr.x + pr.w * 0.5f, pr.y + 7.0f, 1.4f,
                  p_cap ? 0xFFDD44FFu : 0x99EEFFFFu, 1);
    }

    draw_rect(58.0f, 382.0f, 684.0f, 1.0f, 0x2A4160FFu);

    if (controls_is_capturing()) {
        draw_text("PRESS KEY OR XINPUT / USB CONTROLLER INPUT  (ESC = CANCEL)",
                  400.0f, 391.0f, 1.45f, 0xFFCC33FFu, 1);
    } else {
        draw_text("CLICK TO REBIND  -  R-CLK/DEL=CLEAR  -  TAB=VIDEO  -  F4=CLOSE",
                  58.0f, 391.0f, 1.25f, 0x88AACCFFu, 0);
    }

    /* Footer Buttons */
    {
        int rf = (g_focus_row == 12) || hit_rect(k_btn_reset, g_hover_dx, g_hover_dy);
        draw_rect(k_btn_reset.x, k_btn_reset.y, k_btn_reset.w, k_btn_reset.h, rf ? 0x4A2B18EEu : 0x251814EEu);
        draw_border(k_btn_reset.x, k_btn_reset.y, k_btn_reset.w, k_btn_reset.h, 1.2f, rf ? 0xFFAA33FFu : 0x775533FFu);
        draw_text("RESET DEFAULTS", k_btn_reset.x + k_btn_reset.w * 0.5f, k_btn_reset.y + 10.0f, 1.45f, 0xFFDD99FFu, 1);

        int cf = (g_focus_row == 13) || hit_rect(k_btn_close, g_hover_dx, g_hover_dy);
        draw_rect(k_btn_close.x, k_btn_close.y, k_btn_close.w, k_btn_close.h, cf ? 0x1A5238EEu : 0x123228EEu);
        draw_border(k_btn_close.x, k_btn_close.y, k_btn_close.w, k_btn_close.h, 1.2f, cf ? 0x44FFAAFFu : 0x339966FFu);
        draw_text("SAVE & BACK [ESC]", k_btn_close.x + k_btn_close.w * 0.5f, k_btn_close.y + 10.0f, 1.45f, 0xCCFFDDFFu, 1);
    }
}

void pc_ui_render(void) {
    if (!g_open && !shortcut_visible()) return;
    if (!load_gl()) return;

    g_vcount = 0;
    if (g_open) render_full_menu();
    else render_pill();

    if (g_vcount <= 0) return;

    /* Save GLES2 state including vertex attribute bindings 0..2, blend func, color mask, and TEXTURE0 */
    GLint prev_prog = 0, prev_fbo = 0, prev_ab = 0, prev_eb = 0, prev_tex0 = 0, prev_act = (GLint)GL_TEXTURE0;
    GLint prev_vp[4] = {0, 0, 0, 0};
    GLint prev_cmask[4] = {1, 1, 1, 1};
    GLint prev_bsrc_rgb = (GLint)GL_SRC_ALPHA, prev_bdst_rgb = (GLint)GL_ONE_MINUS_SRC_ALPHA;
    GLint prev_bsrc_a   = (GLint)GL_SRC_ALPHA, prev_bdst_a   = (GLint)GL_ONE_MINUS_SRC_ALPHA;
    GLint va_en[3] = {0, 0, 0}, va_sz[3] = {4, 4, 4}, va_ty[3] = {(GLint)GL_FLOAT, (GLint)GL_FLOAT, (GLint)GL_FLOAT};
    GLint va_norm[3] = {0, 0, 0}, va_st[3] = {0, 0, 0}, va_vb[3] = {0, 0, 0};
    void *va_ptr[3] = {NULL, NULL, NULL};

    q_glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    q_glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    q_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_ab);
    q_glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev_eb);
    q_glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_act);
    q_glActiveTexture(GL_TEXTURE0);
    q_glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex0);
    q_glGetIntegerv(GL_VIEWPORT, prev_vp);
    q_glGetIntegerv(GL_COLOR_WRITEMASK, prev_cmask);
    q_glGetIntegerv(GL_BLEND_SRC_RGB, &prev_bsrc_rgb);
    q_glGetIntegerv(GL_BLEND_DST_RGB, &prev_bdst_rgb);
    q_glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_bsrc_a);
    q_glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_bdst_a);
    for (GLuint i = 0u; i < 3u; i++) {
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &va_en[i]);
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_SIZE, &va_sz[i]);
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_TYPE, &va_ty[i]);
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &va_norm[i]);
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &va_st[i]);
        q_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &va_vb[i]);
        q_glGetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &va_ptr[i]);
    }
    GLboolean had_blend   = q_glIsEnabled(GL_BLEND);
    GLboolean had_depth   = q_glIsEnabled(GL_DEPTH_TEST);
    GLboolean had_cull    = q_glIsEnabled(GL_CULL_FACE);
    GLboolean had_scissor = q_glIsEnabled(GL_SCISSOR_TEST);
    GLboolean had_stencil = q_glIsEnabled(GL_STENCIL_TEST);

    q_glBindFramebuffer(GL_FRAMEBUFFER, 0u);
    q_glViewport(0, 0, res_width(), res_height());
    q_glDisable(GL_DEPTH_TEST);
    q_glDisable(GL_CULL_FACE);
    q_glDisable(GL_SCISSOR_TEST);
    q_glDisable(GL_STENCIL_TEST);
    q_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    q_glEnable(GL_BLEND);
    q_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    q_glUseProgram(g_prog);
    q_glActiveTexture(GL_TEXTURE0);
    q_glBindTexture(GL_TEXTURE_2D, g_atlas_tex);
    if (g_u_tex >= 0) q_glUniform1i(g_u_tex, 0);

    q_glBindBuffer(GL_ARRAY_BUFFER, 0u);
    q_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0u);
    q_glEnableVertexAttribArray(0u);
    q_glEnableVertexAttribArray(1u);
    q_glEnableVertexAttribArray(2u);
    q_glVertexAttribPointer(0u, 2, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(UiVert), &g_verts[0].x);
    q_glVertexAttribPointer(1u, 2, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(UiVert), &g_verts[0].u);
    q_glVertexAttribPointer(2u, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(UiVert), &g_verts[0].r);
    q_glDrawArrays(GL_TRIANGLES, 0, g_vcount);

    /* Restore vertex attributes 0..2 including their previous VBO binding & pointer */
    for (GLuint i = 0u; i < 3u; i++) {
        if (va_en[i]) q_glEnableVertexAttribArray(i);
        else          q_glDisableVertexAttribArray(i);
        q_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)va_vb[i]);
        GLint sz = (va_sz[i] >= 1 && va_sz[i] <= 4) ? va_sz[i] : 4;
        GLenum ty = va_ty[i] ? (GLenum)va_ty[i] : GL_FLOAT;
        if (va_vb[i] != 0 || va_ptr[i] != NULL) {
            q_glVertexAttribPointer(i, sz, ty, (GLboolean)(va_norm[i] ? GL_TRUE : GL_FALSE),
                                    (GLsizei)va_st[i], va_ptr[i]);
        }
    }

    /* Restore remaining GL state */
    q_glActiveTexture(GL_TEXTURE0);
    q_glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex0);
    q_glActiveTexture((GLenum)prev_act);
    q_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_ab);
    q_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)prev_eb);
    q_glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
    q_glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    q_glUseProgram((GLuint)prev_prog);
    q_glColorMask((GLboolean)prev_cmask[0], (GLboolean)prev_cmask[1],
                  (GLboolean)prev_cmask[2], (GLboolean)prev_cmask[3]);
    q_glBlendFuncSeparate((GLenum)prev_bsrc_rgb, (GLenum)prev_bdst_rgb,
                          (GLenum)prev_bsrc_a,   (GLenum)prev_bdst_a);
    if (!had_blend)  q_glDisable(GL_BLEND);
    if (had_depth)   q_glEnable(GL_DEPTH_TEST);
    if (had_cull)    q_glEnable(GL_CULL_FACE);
    if (had_scissor) q_glEnable(GL_SCISSOR_TEST);
    if (had_stencil) q_glEnable(GL_STENCIL_TEST);
}
