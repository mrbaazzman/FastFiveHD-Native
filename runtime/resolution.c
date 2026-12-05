/* Display resolution & shared 2D/3D presentation transform for Fast Five HD. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "resolution.h"
#include "video.h"

static int g_res_w = FASTFIVE_DEFAULT_W;
static int g_res_h = FASTFIVE_DEFAULT_H;

Fast5Resolution g_resolution = {
    800, 480, FASTFIVE_DEFAULT_W, FASTFIVE_DEFAULT_H,
    1, 0, 1, 0,
    (double)FASTFIVE_DEFAULT_W / 800.0,
    (double)FASTFIVE_DEFAULT_H / 480.0,
    0.0, 0.0
};

void res_init_default(int *w_out, int *h_out) {
    int w = FASTFIVE_DEFAULT_W;
    int h = FASTFIVE_DEFAULT_H;

    const char *ew = getenv("FASTFIVE_W");
    const char *eh = getenv("FASTFIVE_H");
    if (!ew || !*ew) ew = getenv("FAST5_WIDTH");
    if (!eh || !*eh) eh = getenv("FAST5_HEIGHT");
    if (ew && atoi(ew) >= 320) w = atoi(ew);
    if (eh && atoi(eh) >= 240) h = atoi(eh);

    g_res_w = w;
    g_res_h = h;
    if (w_out) *w_out = w;
    if (h_out) *h_out = h;
}

void res_set(int w, int h) {
    if (w > 0) g_res_w = w;
    if (h > 0) g_res_h = h;
    if (g_res_w > 0 && g_res_h > 0 && g_resolution.design_w > 0 && g_resolution.design_h > 0) {
        fast5_resolution_update_frame(g_res_w, g_res_h);
    }
}

int res_width(void)  { return g_res_w; }
int res_height(void) { return g_res_h; }

int res_wants_fullscreen(void) {
    const char *ef = getenv("FASTFIVE_FULLSCREEN");
    if (ef) return atoi(ef) != 0;
    const char *ew = getenv("FASTFIVE_WINDOWED");
    if (ew && atoi(ew) != 0) return 0;
    return 0;
}

void fast5_resolution_setup(int design_w, int design_h, int frame_w, int frame_h,
                            int fill, int engine_native, int ui_native_2d, int crop) {
    if (design_w <= 0) design_w = 800;
    if (design_h <= 0) design_h = 480;
    if (frame_w <= 0) frame_w = design_w;
    if (frame_h <= 0) frame_h = design_h;

    g_resolution.design_w = design_w;
    g_resolution.design_h = design_h;
    g_resolution.frame_w = frame_w;
    g_resolution.frame_h = frame_h;
    g_resolution.fill = fill;
    g_resolution.crop = crop;
    g_resolution.engine_native = engine_native;
    g_resolution.ui_native_2d = ui_native_2d;

    int vx = 0, vy_gl = 0, vw = frame_w, vh = frame_h;
    video_get_viewport_rect(frame_w, frame_h, &vx, &vy_gl, &vw, &vh);
    int vy_top = frame_h - (vy_gl + vh);
    if (vy_top < 0) vy_top = 0;

    int eff_fill = fill;
    if (!getenv("FAST5_UI_FIT") && !getenv("FASTFIVE_UI_FIT")) {
        eff_fill = (video_get_ui_fit() == VID_FIT_FILL) ? 1 : 0;
    }

    double sx = (double)vw / (double)design_w;
    double sy = (double)vh / (double)design_h;
    if (eff_fill || ui_native_2d) {
        g_resolution.sx = sx;
        g_resolution.sy = sy;
        g_resolution.ox = (double)vx;
        g_resolution.oy = (double)vy_top;
    } else {
        double s = crop ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
        g_resolution.sx = s;
        g_resolution.sy = s;
        g_resolution.ox = (double)vx + ((double)vw - (double)design_w * s) * 0.5;
        g_resolution.oy = (double)vy_top + ((double)vh - (double)design_h * s) * 0.5;
    }

    const char *mode_name = ui_native_2d ? "native" : (eff_fill ? "fill" : (crop ? "crop" : "letterbox"));
    static int last_fw = -1, last_fh = -1, last_dw = -1, last_dh = -1, last_fill = -1, last_crop = -1;
    if (last_fw != frame_w || last_fh != frame_h || last_dw != design_w || last_dh != design_h ||
        last_fill != fill || last_crop != crop) {
        last_fw = frame_w; last_fh = frame_h;
        last_dw = design_w; last_dh = design_h;
        last_fill = fill; last_crop = crop;
        fprintf(stderr, "resolution: design=%dx%d frame=%dx%d fit=%s scale=%.4f/%.4f offset=%.1f,%.1f\n",
                design_w, design_h, frame_w, frame_h, mode_name,
                g_resolution.sx, g_resolution.sy, g_resolution.ox, g_resolution.oy);
    }
}

void fast5_resolution_update_frame(int frame_w, int frame_h) {
    fast5_resolution_setup(g_resolution.design_w, g_resolution.design_h,
                           frame_w, frame_h,
                           g_resolution.fill, g_resolution.engine_native,
                           g_resolution.ui_native_2d, g_resolution.crop);
}

void fast5_resolution_fit_rect(int *x, int *y, int *w, int *h) {
    if (!x || !y || !w || !h) return;
    double x0 = g_resolution.ox + (double)(*x) * g_resolution.sx;
    double y0 = g_resolution.oy + (double)(*y) * g_resolution.sy;
    double x1 = g_resolution.ox + (double)(*x + *w) * g_resolution.sx;
    double y1 = g_resolution.oy + (double)(*y + *h) * g_resolution.sy;
    int ix0 = (int)floor(x0 + 0.5);
    int iy0 = (int)floor(y0 + 0.5);
    int ix1 = (int)floor(x1 + 0.5);
    int iy1 = (int)floor(y1 + 0.5);
    *x = ix0;
    *y = iy0;
    *w = ix1 - ix0;
    *h = iy1 - iy0;
}

void fast5_resolution_to_frame(double dx, double dy, double *fx, double *fy) {
    if (fx) *fx = g_resolution.ox + dx * g_resolution.sx;
    if (fy) *fy = g_resolution.oy + dy * g_resolution.sy;
}

void fast5_resolution_to_design(double fx, double fy, double *dx, double *dy) {
    double s_x = g_resolution.sx > 0.0 ? g_resolution.sx : 1.0;
    double s_y = g_resolution.sy > 0.0 ? g_resolution.sy : 1.0;
    if (dx) *dx = (fx - g_resolution.ox) / s_x;
    if (dy) *dy = (fy - g_resolution.oy) / s_y;
}
