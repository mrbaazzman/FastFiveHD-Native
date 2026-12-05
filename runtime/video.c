/*
 * PC Video Settings, Display/Quality Config, and QPC Frame Pacer for Fast Five HD.
 * Stored in build/userdata/video.cfg (or userdata/video.cfg).
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "platform.h"
#include "resolution.h"
#include "video.h"

typedef struct { int w; int h; const char *label; } ResPreset;

static const ResPreset k_res_presets[] = {
    { 1920, 1080, "1920X1080" },
    { 1280,  720, "1280X720"  },
    { 1366,  768, "1366X768"  },
    { 1600,  900, "1600X900"  },
    { 2560, 1440, "2560X1440" },
    { 3840, 2160, "3840X2160" },
    { 1920, 1200, "1920X1200" },
    { 2560, 1080, "2560X1080" },
    { 3440, 1440, "3440X1440" },
    { 1024,  768, "1024X768"  },
    {  800,  600, "800X600"   },
    {    0,    0, "MONITOR NATIVE" },
};
#define NUM_RES_PRESETS ((int)(sizeof(k_res_presets) / sizeof(k_res_presets[0])))

static const int k_fps_limits[] = { 30, 60, 120, 144, 0 };
#define NUM_FPS_LIMITS ((int)(sizeof(k_fps_limits) / sizeof(k_fps_limits[0])))

static const int k_aniso_levels[] = { 1, 2, 4, 8, 16 };
#define NUM_ANISO_LEVELS ((int)(sizeof(k_aniso_levels) / sizeof(k_aniso_levels[0])))

static int g_fullscreen = 0;
static int g_res_idx = 0;
static int g_aspect_mode = VID_ASPECT_AUTO;
static int g_ui_fit = VID_FIT_FILL;
static int g_fps_idx = 0; /* 30 */
static int g_vsync = 1;
static int g_quality = VID_QUAL_ULTRA;
static int g_draw_dist = VID_DRAW_ULTRA;
static int g_aniso_idx = 4; /* 16x */
static int g_fov_mode = VID_FOV_DEFAULT;

static volatile int g_ui_dirty = 0;
static volatile int g_resize_needed = 0;
static int g_init_done = 0;

static const char *cfg_path(void) {
    struct stat st;
    if (stat("build/guest.bin", &st) == 0 || stat("build/userdata", &st) == 0) {
        return "build/userdata/video.cfg";
    }
    return "userdata/video.cfg";
}

void video_reset_defaults(void) {
    g_fullscreen = 0;
    g_res_idx = 0;
    g_aspect_mode = VID_ASPECT_AUTO;
    g_ui_fit = VID_FIT_FILL;
    g_fps_idx = 0;
    g_vsync = 1;
    g_quality = VID_QUAL_ULTRA;
    g_draw_dist = VID_DRAW_ULTRA;
    g_aniso_idx = 4;
    g_fov_mode = VID_FOV_DEFAULT;
    g_resize_needed = 1;
    g_ui_dirty = 1;
}

static void video_load(void) {
    video_reset_defaults();
    FILE *f = fopen(cfg_path(), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char k[64];
        int v = 0;
        if (sscanf(line, "%63s %d", k, &v) != 2) continue;
        if (strcmp(k, "fullscreen") == 0) g_fullscreen = v ? 1 : 0;
        else if (strcmp(k, "res_idx") == 0 && v >= 0 && v < NUM_RES_PRESETS) g_res_idx = v;
        else if (strcmp(k, "aspect") == 0 && v >= 0 && v < VID_ASPECT_COUNT) g_aspect_mode = v;
        else if (strcmp(k, "ui_fit") == 0 && v >= 0 && v < VID_FIT_COUNT) g_ui_fit = v;
        else if (strcmp(k, "fps_idx") == 0 && v >= 0 && v < NUM_FPS_LIMITS) g_fps_idx = v;
        else if (strcmp(k, "vsync") == 0) g_vsync = v ? 1 : 0;
        else if (strcmp(k, "quality") == 0 && v >= 0 && v < VID_QUAL_COUNT) g_quality = v;
        else if (strcmp(k, "draw_dist") == 0 && v >= 0 && v < VID_DRAW_COUNT) g_draw_dist = v;
        else if (strcmp(k, "aniso_idx") == 0 && v >= 0 && v < NUM_ANISO_LEVELS) g_aniso_idx = v;
        else if (strcmp(k, "fov") == 0 && v >= 0 && v < VID_FOV_COUNT) g_fov_mode = v;
    }
    fclose(f);
}

void video_save(void) {
    const char *p = cfg_path();
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "fullscreen %d\nres_idx %d\naspect %d\nui_fit %d\nfps_idx %d\nvsync %d\n"
               "quality %d\ndraw_dist %d\naniso_idx %d\nfov %d\n",
            g_fullscreen, g_res_idx, g_aspect_mode, g_ui_fit, g_fps_idx, g_vsync,
            g_quality, g_draw_dist, g_aniso_idx, g_fov_mode);
    fclose(f);
}

void video_init(void) {
    if (g_init_done) return;
    g_init_done = 1;
    video_load();
    const char *e;
    if ((e = getenv("FASTFIVE_QUALITY")) != NULL) {
        int q = atoi(e);
        if (q >= 0 && q < VID_QUAL_COUNT) g_quality = q;
    }
    if ((e = getenv("FASTFIVE_FPS")) != NULL) {
        int f = atoi(e);
        for (int i = 0; i < NUM_FPS_LIMITS; i++) {
            if (k_fps_limits[i] == f) { g_fps_idx = i; break; }
        }
    }
    if ((e = getenv("FASTFIVE_VSYNC")) != NULL) g_vsync = atoi(e) ? 1 : 0;
    if ((e = getenv("FASTFIVE_ASPECT")) != NULL) {
        int a = atoi(e);
        if (a >= 0 && a < VID_ASPECT_COUNT) g_aspect_mode = a;
    }
    if ((e = getenv("FASTFIVE_FOV")) != NULL) {
        int fv = atoi(e);
        if (fv >= 0 && fv < VID_FOV_COUNT) g_fov_mode = fv;
    }
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
}

int video_wants_fullscreen(int env_override) {
    video_init();
    if (env_override >= 0) return env_override ? 1 : 0;
    return g_fullscreen;
}

void video_get_startup_size(int *w_out, int *h_out, int has_env_wh) {
    video_init();
    if (!has_env_wh && g_res_idx >= 0 && g_res_idx < NUM_RES_PRESETS) {
        int w = k_res_presets[g_res_idx].w;
        int h = k_res_presets[g_res_idx].h;
        if (w <= 0 || h <= 0) platform_query_monitor_size(&w, &h);
        if (w_out) *w_out = w;
        if (h_out) *h_out = h;
    }
}

int video_get_initial_vsync(void) {
    video_init();
    return g_vsync;
}

void video_apply_display_mode(void) {
    int w = k_res_presets[g_res_idx].w;
    int h = k_res_presets[g_res_idx].h;
    if (w <= 0 || h <= 0) platform_query_monitor_size(&w, &h);
    platform_apply_video_mode(g_fullscreen, w, h);
    platform_set_vsync(g_vsync);
    g_resize_needed = 1;
    g_ui_dirty = 1;
}

void video_notify_fullscreen(int fullscreen) {
    g_fullscreen = fullscreen ? 1 : 0;
    video_save();
    g_ui_dirty = 1;
    g_resize_needed = 1;
}

int video_consume_ui_dirty(void) {
    int d = g_ui_dirty;
    g_ui_dirty = 0;
    return d;
}

int video_consume_resize_needed(void) {
    int d = g_resize_needed;
    g_resize_needed = 0;
    return d;
}

void video_pace_frame(void) {
#ifdef _WIN32
    int limit = k_fps_limits[g_fps_idx];
    if (limit <= 0) return;
    static LARGE_INTEGER freq = {{0}}, prev = {{0}};
    if (!freq.QuadPart) {
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&prev);
        return;
    }
    double target_s = 1.0 / (double)limit;
    for (;;) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        if (dt >= target_s) {
            prev = now;
            break;
        }
        double rem_ms = (target_s - dt) * 1000.0;
        if (rem_ms > 2.0) Sleep(1);
        else SwitchToThread();
    }
#endif
}

int video_is_fullscreen(void) { return g_fullscreen; }
int video_get_res_index(void) { return g_res_idx; }
void video_get_res_dims(int idx, int *w_out, int *h_out) {
    if (idx < 0 || idx >= NUM_RES_PRESETS) idx = 0;
    int w = k_res_presets[idx].w, h = k_res_presets[idx].h;
    if (w <= 0 || h <= 0) platform_query_monitor_size(&w, &h);
    if (w_out) *w_out = w;
    if (h_out) *h_out = h;
}
int video_get_aspect_mode(void) { return g_aspect_mode; }
int video_get_ui_fit(void) { return g_ui_fit; }
int video_get_fps_limit(void) { return k_fps_limits[g_fps_idx]; }
int video_get_vsync(void) { return g_vsync; }
int video_get_quality(void) { return g_quality; }
int video_get_draw_distance(void) { return g_draw_dist; }
int video_get_anisotropy(void) { return k_aniso_levels[g_aniso_idx]; }
int video_get_fov_mode(void) { return g_fov_mode; }

void video_cycle_display_mode(void) { g_fullscreen = !g_fullscreen; video_save(); video_apply_display_mode(); }
void video_cycle_resolution(void) { g_res_idx = (g_res_idx + 1) % NUM_RES_PRESETS; video_save(); video_apply_display_mode(); }
void video_cycle_aspect(void) { g_aspect_mode = (g_aspect_mode + 1) % VID_ASPECT_COUNT; video_save(); fast5_resolution_update_frame(res_width(), res_height()); g_ui_dirty = 1; g_resize_needed = 1; }
void video_cycle_ui_fit(void) { g_ui_fit = (g_ui_fit + 1) % VID_FIT_COUNT; video_save(); fast5_resolution_update_frame(res_width(), res_height()); g_ui_dirty = 1; g_resize_needed = 1; }
void video_cycle_fps(void) { g_fps_idx = (g_fps_idx + 1) % NUM_FPS_LIMITS; video_save(); g_ui_dirty = 1; }
void video_cycle_vsync(void) { g_vsync = !g_vsync; video_save(); platform_set_vsync(g_vsync); g_ui_dirty = 1; }
void video_cycle_quality(void) { g_quality = (g_quality + 1) % VID_QUAL_COUNT; video_save(); g_ui_dirty = 1; }
void video_cycle_draw_distance(void) { g_draw_dist = (g_draw_dist + 1) % VID_DRAW_COUNT; video_save(); g_ui_dirty = 1; }
void video_cycle_anisotropy(void) { g_aniso_idx = (g_aniso_idx + 1) % NUM_ANISO_LEVELS; video_save(); g_ui_dirty = 1; }
void video_cycle_fov(void) { g_fov_mode = (g_fov_mode + 1) % VID_FOV_COUNT; video_save(); g_ui_dirty = 1; }

void video_step_setting(int row, int dir) {
    int d = (dir < 0) ? -1 : 1;
    switch (row) {
    case 0: video_cycle_display_mode(); return;
    case 1:
        g_res_idx = (g_res_idx + d + NUM_RES_PRESETS) % NUM_RES_PRESETS;
        video_save();
        video_apply_display_mode();
        return;
    case 2:
        g_aspect_mode = (g_aspect_mode + d + VID_ASPECT_COUNT) % VID_ASPECT_COUNT;
        video_save();
        fast5_resolution_update_frame(res_width(), res_height());
        g_ui_dirty = 1;
        g_resize_needed = 1;
        return;
    case 3:
        g_ui_fit = (g_ui_fit + d + VID_FIT_COUNT) % VID_FIT_COUNT;
        video_save();
        fast5_resolution_update_frame(res_width(), res_height());
        g_ui_dirty = 1;
        g_resize_needed = 1;
        return;
    case 4:
        g_quality = (g_quality + d + VID_QUAL_COUNT) % VID_QUAL_COUNT;
        video_save();
        g_ui_dirty = 1;
        return;
    case 5:
        g_draw_dist = (g_draw_dist + d + VID_DRAW_COUNT) % VID_DRAW_COUNT;
        video_save();
        g_ui_dirty = 1;
        return;
    case 6:
        g_aniso_idx = (g_aniso_idx + d + NUM_ANISO_LEVELS) % NUM_ANISO_LEVELS;
        video_save();
        g_ui_dirty = 1;
        return;
    case 7:
        g_fov_mode = (g_fov_mode + d + VID_FOV_COUNT) % VID_FOV_COUNT;
        video_save();
        g_ui_dirty = 1;
        return;
    case 8:
        g_fps_idx = (g_fps_idx + d + NUM_FPS_LIMITS) % NUM_FPS_LIMITS;
        video_save();
        g_ui_dirty = 1;
        return;
    case 9:
        video_cycle_vsync();
        return;
    default:
        return;
    }
}

void video_format_button_label(int btn_idx, char *buf, int cap) {
    switch (btn_idx) {
    case 0: snprintf(buf, (size_t)cap, "DISPLAY: %s", g_fullscreen ? "FULLSCREEN" : "WINDOWED"); break;
    case 1: snprintf(buf, (size_t)cap, "RES: %s", k_res_presets[g_res_idx].label); break;
    case 2: {
        static const char *const nm[] = { "AUTO", "16:9", "16:10", "21:9", "4:3" };
        snprintf(buf, (size_t)cap, "ASPECT: %s", nm[g_aspect_mode]);
        break;
    }
    case 3:
        if (k_fps_limits[g_fps_idx] == 0) snprintf(buf, (size_t)cap, "FPS LIMIT: UNLIMITED");
        else snprintf(buf, (size_t)cap, "FPS LIMIT: %d FPS", k_fps_limits[g_fps_idx]);
        break;
    case 4: snprintf(buf, (size_t)cap, "VSYNC: %s", g_vsync ? "ON" : "OFF"); break;
    case 5: {
        static const char *const qn[] = { "LOW", "MEDIUM", "HIGH", "ULTRA" };
        snprintf(buf, (size_t)cap, "QUALITY: %s", qn[g_quality]);
        break;
    }
    case 6: {
        static const char *const dn[] = { "DEFAULT (1X)", "FAR (1.75X)", "VERY FAR (2.75X)", "ULTRA (4X)" };
        snprintf(buf, (size_t)cap, "DRAW DISTANCE: %s", dn[g_draw_dist]);
        break;
    }
    case 7: snprintf(buf, (size_t)cap, "ANISOTROPY: %dX", k_aniso_levels[g_aniso_idx]); break;
    case 8: {
        static const char *const fn[] = { "DEFAULT", "WIDE", "ULTRA WIDE" };
        snprintf(buf, (size_t)cap, "FOV: %s", fn[g_fov_mode]);
        break;
    }
    case 9:
        snprintf(buf, (size_t)cap, "2D HUD FIT: %s", g_ui_fit == VID_FIT_FILL ? "FILL SCREEN" : "KEEP RATIO");
        break;
    default: if (cap > 0) buf[0] = '\0'; break;
    }
}

void video_format_status_line(char *buf, int cap) {
    char fps_s[16];
    if (k_fps_limits[g_fps_idx] == 0) snprintf(fps_s, sizeof(fps_s), "UNLIM");
    else snprintf(fps_s, sizeof(fps_s), "%dFPS", k_fps_limits[g_fps_idx]);
    snprintf(buf, (size_t)cap, "%s  %dx%d  %s  %dX AF",
             g_fullscreen ? "FS" : "WIN",
             res_width(), res_height(),
             fps_s,
             k_aniso_levels[g_aniso_idx]);
}

float video_get_far_multiplier(void) {
    static const float m[] = { 1.0f, 1.75f, 2.75f, 4.0f };
    return m[g_draw_dist];
}

float video_get_lod_multiplier(void) {
    static const float m[] = { 1.0f, 1.4f, 2.0f, 3.0f };
    return m[g_quality];
}

float video_get_aspect_override(void) {
    switch (g_aspect_mode) {
    case VID_ASPECT_16_9:  return 16.0f / 9.0f;
    case VID_ASPECT_16_10: return 16.0f / 10.0f;
    case VID_ASPECT_21_9:  return 21.0f / 9.0f;
    case VID_ASPECT_4_3:   return 4.0f / 3.0f;
    default: return 0.0f;
    }
}

void video_get_viewport_rect(int win_w, int win_h, int *x_out, int *y_out, int *w_out, int *h_out) {
    float target = video_get_aspect_override();
    if (target <= 0.0f || win_w <= 0 || win_h <= 0) {
        *x_out = 0; *y_out = 0; *w_out = win_w; *h_out = win_h;
        return;
    }
    float win_a = (float)win_w / (float)win_h;
    if (win_a > target) {
        int vw = (int)((float)win_h * target + 0.5f);
        *x_out = (win_w - vw) / 2;
        *y_out = 0;
        *w_out = vw;
        *h_out = win_h;
    } else {
        int vh = (int)((float)win_w / target + 0.5f);
        *x_out = 0;
        *y_out = (win_h - vh) / 2;
        *w_out = win_w;
        *h_out = vh;
    }
}

float video_get_fov_multiplier(void) {
    static const float m[] = { 1.0f, 1.15f, 1.30f };
    return m[g_fov_mode];
}

float video_get_anisotropy_float(void) {
    return (float)k_aniso_levels[g_aniso_idx];
}
