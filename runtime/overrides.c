/*
 * PC overrides and runtime 2D/3D menu, car color, live reflection, resize, and texture hooks
 * for Fast Five: The Movie HD.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "cpu.h"
#include "mem.h"
#include "platform.h"
#include "resolution.h"
#include "video.h"

void call_original_target(Cpu *c, uint8_t *mem, uint32_t target);
void call_target(Cpu *c, uint8_t *mem, uint32_t target);
uint32_t gl_bridge_bound_fbo(void);
void     gl_bridge_set_engine_size(int w, int h);
void     gl_bridge_get_engine_size(int *w_out, int *h_out);

/* Key guest function addresses in libFast5.so */
#define FN_NATIVE_CAN_MENU_3D        0x0029a0b4u /* nativeCanAndroidPhonesUsingMenu3D */
#define FN_APP_REINIT_HELPER         0x0029d504u /* Application re-init helper */
#define FN_APP_INIT                  0x0029eaecu /* Application::Init */
#define FN_DEV_SETUP_GAME_FOR_DEVICE 0x002b6680u /* DeviceConfig::SetupGameForDevice */
#define FN_PHYSICCAR_MAX_STEER       0x003359b8u /* PhysicCar::GetMaxSteeringAngle */
#define FN_CARCTRL_SET_MANUAL_FLAGS  0x0035078cu /* CarControl::SetManualInputFlags */
#define FN_CARCTRL_CALC_WHEEL_ANGLE  0x00350f54u /* CarControl::CalculateWheelAngle */
#define FN_POSTFX_IS_RACE            0x00393978u /* PostEffects GS_Race reflection gate */
#define FN_MENU_GET_RAY              0x003e6f80u /* CMenuManager::GetRayFromScreenCoordinates */
#define FN_CAMERA_SET_FAR            0x004d8210u /* CCameraSceneNode::setFarValue */
#define FN_CAMERA_SET_ASPECT         0x004d8228u /* CCameraSceneNode::setAspectRatio */
#define FN_VIDEO_DRIVER_ON_RESIZE    0x00564954u /* COpenGLES2Driver::OnResize */
#define FN_GL_DEVICE_SET_RESIZE      0x005c8700u
#define FN_FS_ARCHIVES               0x00619170u
#define FN_FS_OPEN                   0x00619238u
#define FN_FS_EXISTS                 0x0061a260u
#define FN_GL_DRAW_2D_RECT           0x00631da0u /* CCommonGLDriver::draw2DRectangle */
#define FN_GL_DRAW_2D_QUAD           0x0065d22cu /* COpenGLES2Driver::draw2DImageQuad */
#define FN_MAT_GET_TEXTURE           0x0051db64u /* SMaterial::getTexture */

#define UI_CANVAS_W                  800
#define UI_CANVAS_H                  480

/* Key guest data addresses in libFast5.so */
#define ADDR_SCR_WIDTH               0x007d7820u
#define ADDR_SCR_HEIGHT              0x007d7824u
#define ADDR_NATIVE_SCREEN_W         0x007d8204u
#define ADDR_NATIVE_SCREEN_H         0x007d8208u
#define ADDR_USE_FULL_RES_DAMAGE     0x007d821cu
#define ADDR_DEV_DETAIL_0            0x007d8c5cu
#define ADDR_DEV_DETAIL_1            0x007d8c60u
#define ADDR_DEV_DETAIL_2            0x007d8c64u
#define ADDR_DEV_FAR_CLIP            0x007d8c70u
#define ADDR_DEV_FACTOR_LOD          0x007d8c74u
#define ADDR_DEV_HIGH_MEM            0x007d8c78u
#define ADDR_APP_INSTANCE            0x007f8758u
#define ADDR_GAME_INSTANCE           0x007f980cu
#define ADDR_USE_PVR_BODY_TEX        0x007f981eu
#define ADDR_USE_1024_PVR_BODY       0x007f981fu
#define ADDR_DEV_TAN_DEFAULT_FOV     0x007ffef4u
#define ADDR_STATESTACK_INST         0x007fa884u
#define ADDR_CMENUMANAGER_INST       0x007fa86cu

#define VTABLE_GS_CONTROLS           0x007b3480u
#define VTABLE_GS_IGM                0x007b3620u
#define VTABLE_GS_IGP                0x007b3688u
#define VTABLE_GS_IGTUTORIAL         0x007b36f0u
#define VTABLE_GS_RACE               0x007b38e8u
#define VTABLE_GS_TUTORIAL           0x007b3958u

static float g_base_far_clip = 0.0f;
static float g_base_factor_lod = 0.0f;
static float g_base_tan_fov = 0.0f;
static int   g_base_captured = 0;

static int read_guest_cstr(const uint8_t *mem, uint32_t addr, char *out, size_t cap) {
    if (!mem || !addr || !out || cap == 0 || !guest_ok(addr, 1u)) return 0;
    size_t i = 0;
    while (i + 1u < cap && guest_ok(addr + (uint32_t)i, 1u)) {
        char ch = (char)mem[addr + (uint32_t)i];
        out[i] = ch;
        if (ch == '\0') return 1;
        i++;
    }
    out[cap - 1u] = '\0';
    return 0;
}

/*
 * Shipped Favelas / menu assets store some variants as Track/Favelas/<name>.LINEAR.pvr
 * (or .pvr) while the engine suffix table probes *.PVRTC2.tga / mm_*.PVRTC4.tga.
 * Rewrite only when a loose override exists in userdata/ or GloftF5HP/res/.
 */
static int texture_alias(const char *name, char *out, size_t cap) {
    const char *file = strrchr(name, '/');
    file = file ? file + 1 : name;
    const char *suffix = strstr(file, ".PVRTC2.tga");
    int pvrtc4 = 0;
    if (!suffix) {
        suffix = strstr(file, ".PVRTC4.tga");
        pvrtc4 = (suffix != NULL);
    }
    if (!suffix) return 0;
    if (pvrtc4 && strncmp(file, "mm_", 3) != 0) return 0;

    if (strncmp(file, "mm_", 3) == 0) file += 3;
    suffix = strstr(file, ".PVRTC2.tga");
    if (!suffix) suffix = strstr(file, ".PVRTC4.tga");
    if (!suffix) return 0;

    size_t stem = (size_t)(suffix - file);
    if (stem == 0 || stem > 180u) return 0;

    const char *ext = ".LINEAR.pvr";
    if (stem == 4 && strncmp(file, "rock", 4) == 0) ext = ".pvr";
    else if (stem == 5 && strncmp(file, "grass", 5) == 0) ext = ".pvr";
    else if (stem == 9 && strncmp(file, "cement_00", 9) == 0) ext = ".pvr";

    const char *prefix = "Track/Favelas/";
    size_t plen = strlen(prefix), elen = strlen(ext);
    if (plen + stem + elen + 1u > cap) return 0;
    memcpy(out, prefix, plen);
    memcpy(out + plen, file, stem);
    memcpy(out + plen + stem, ext, elen + 1u);

    char probe[512];
    snprintf(probe, sizeof probe, "userdata/res/%s", out);
    FILE *pf = fopen(probe, "rb");
    if (!pf) {
        snprintf(probe, sizeof probe, "GloftF5HP/res/%s", out);
        pf = fopen(probe, "rb");
    }
    if (!pf) return 0;
    fclose(pf);
    return 1;
}

static void alias_guest_name(Cpu *c, uint8_t *mem) {
    static int alias_on = -1;
    if (alias_on < 0) alias_on = (getenv("FAST5_NO_TEXTURE_ALIAS") == NULL);
    if (!alias_on) return;
    char name[512], alias[256];
    if (!read_guest_cstr(mem, c->r1, name, sizeof name)) return;
    if (!texture_alias(name, alias, sizeof alias)) return;
    size_t alen = strlen(alias);
    if (alen > strlen(name) || !guest_ok(c->r1, (uint32_t)(alen + 1u))) return;
    memcpy(mem + c->r1, alias, alen + 1u);
}

static void capture_base_device_config(const uint8_t *mem) {
    if (g_base_captured || !mem) return;
    uint32_t fbits = ld4(mem, ADDR_DEV_FAR_CLIP);
    uint32_t lbits = ld4(mem, ADDR_DEV_FACTOR_LOD);
    uint32_t fovbits = ld4(mem, ADDR_DEV_TAN_DEFAULT_FOV);
    memcpy(&g_base_far_clip, &fbits, 4);
    memcpy(&g_base_factor_lod, &lbits, 4);
    memcpy(&g_base_tan_fov, &fovbits, 4);
    if (g_base_far_clip < 100.0f) g_base_far_clip = 1000.0f;
    if (g_base_factor_lod <= 0.01f) g_base_factor_lod = 0.6f;
    g_base_captured = 1;
}

void overrides_apply_graphics_settings(uint8_t *mem) {
    if (!mem || !g_base_captured) return;
    float far_v = g_base_far_clip * video_get_far_multiplier();
    int q = video_get_quality();
    /* CustomSceneManager computes frustum fraction as (1.0f - s_GameplayFactorLOD),
     * so 0.0f disables distance pop-in / LOD culling completely at ULTRA. */
    float lod_v = g_base_factor_lod / video_get_lod_multiplier();
    if (q >= VID_QUAL_ULTRA) lod_v = 0.0f;
    uint32_t fb, lb;
    memcpy(&fb, &far_v, 4);
    memcpy(&lb, &lod_v, 4);
    st4(mem, ADDR_DEV_FAR_CLIP, fb);
    st4(mem, ADDR_DEV_FACTOR_LOD, lb);

    uint32_t tier = (q >= VID_QUAL_HIGH) ? 3u : ((q == VID_QUAL_MEDIUM) ? 2u : 1u);
    st4(mem, ADDR_DEV_DETAIL_0, tier);
    st4(mem, ADDR_DEV_DETAIL_1, tier);
    st4(mem, ADDR_DEV_DETAIL_2, tier);

    if (g_base_tan_fov > 0.05f && g_base_tan_fov < 5.0f) {
        float fov_v = g_base_tan_fov * video_get_fov_multiplier();
        uint32_t fvb;
        memcpy(&fvb, &fov_v, 4);
        st4(mem, ADDR_DEV_TAN_DEFAULT_FOV, fvb);
    }

    /* High memory for desktop pools, while keeping the shipped high-mem NOPVR car-body
     * path (s_bUsePVRBodyTexture = 0) so painted body/window TGAs load with exact colors. */
    if (q >= VID_QUAL_HIGH) {
        mem[ADDR_DEV_HIGH_MEM] = 1u;
        mem[ADDR_USE_FULL_RES_DAMAGE] = 1u;
        mem[ADDR_USE_1024_PVR_BODY] = 1u;
    }
    const char *pvr_env = getenv("FASTFIVE_PVR_BODY");
    if (pvr_env && *pvr_env) {
        mem[ADDR_USE_PVR_BODY_TEX] = (uint8_t)(atoi(pvr_env) != 0 ? 1u : 0u);
    }
}

void overrides_sync_2d_app_scale(uint8_t *mem) {
    if (!mem) return;
    if (!g_resolution.engine_native || g_resolution.ui_native_2d) return;

    st4(mem, ADDR_SCR_WIDTH, (uint32_t)UI_CANVAS_W);
    st4(mem, ADDR_SCR_HEIGHT, (uint32_t)UI_CANVAS_H);

    uint32_t app = ld4(mem, ADDR_APP_INSTANCE);
    if (app && guest_ok(app + 0x260u, 4)) {
        float scale = 2.0f;
        uint32_t sbits;
        memcpy(&sbits, &scale, 4);
        st4(mem, app + 0x250u, (uint32_t)(UI_CANVAS_W / 2));
        st4(mem, app + 0x254u, (uint32_t)(UI_CANVAS_H / 2));
        st4(mem, app + 0x258u, sbits);
    }
}

void sync_guest_resize(Cpu *c, uint8_t *mem, int w, int h) {
    if (!mem || w < 320 || h < 240) return;

    fast5_resolution_update_frame(w, h);
    st4(mem, ADDR_NATIVE_SCREEN_W, (uint32_t)w);
    st4(mem, ADDR_NATIVE_SCREEN_H, (uint32_t)h);

    uint32_t game = ld4(mem, ADDR_GAME_INSTANCE);
    if (c && g_resolution.engine_native && game && guest_ok(game + 0x110u, 4)) {
        uint32_t dev = ld4(mem, game + 0x10cu);
        if (dev && guest_ok(dev + 0x14u, 4)) {
            uint32_t drv = ld4(mem, dev + 0x10u);
            if (drv && guest_ok(drv + 0x120u, 4)) {
                uint32_t dim_addr = 0x00902B00u;
                st4(mem, dim_addr + 0u, (uint32_t)w);
                st4(mem, dim_addr + 4u, (uint32_t)h);
                Cpu sub = *c;
                sub.r0 = drv;
                sub.r1 = dim_addr;
                sub.sp = c->sp - 64u;
                sub.lr = 0xDEADBEE0u;
                call_target(&sub, mem, FN_VIDEO_DRIVER_ON_RESIZE);
            }
        }
    }

    overrides_sync_2d_app_scale(mem);
}

static uint32_t current_state_vtable(const uint8_t *mem) {
    if (!mem) return 0u;
    uint32_t ss = ld4(mem, ADDR_STATESTACK_INST);
    if (!ss || !guest_ok(ss + 0x38u, 4)) return 0u;
    uint32_t cur = ld4(mem, ss + 0x28u);
    uint32_t beg = ld4(mem, ss + 0x18u);
    if (cur == beg) return 0u;
    uint32_t end = ld4(mem, ss + 0x2cu);
    uint32_t st = 0u;
    if (cur == end) {
        uint32_t node = ld4(mem, ss + 0x34u);
        if (!node || !guest_ok(node - 4u, 4)) return 0u;
        uint32_t prev = ld4(mem, node - 4u);
        if (!prev || !guest_ok(prev + 0x1fcu, 4)) return 0u;
        st = ld4(mem, prev + 0x1fcu);
    } else {
        if (!cur || !guest_ok(cur - 4u, 4)) return 0u;
        st = ld4(mem, cur - 4u);
    }
    if (!st || !guest_ok(st, 4)) return 0u;
    return ld4(mem, st);
}

int overrides_in_race(const uint8_t *mem) {
    uint32_t vt = current_state_vtable(mem);
    return (vt == VTABLE_GS_RACE || vt == VTABLE_GS_TUTORIAL) ? 1 : 0;
}

int overrides_menu_open(const uint8_t *mem) {
    if (!overrides_in_race(mem)) return 1;
    uint32_t cm = ld4(mem, ADDR_CMENUMANAGER_INST);
    if (cm && guest_ok(cm + 0x14u, 4u)) {
        uint32_t b = ld4(mem, cm + 0x0cu);
        uint32_t e = ld4(mem, cm + 0x10u);
        if (e > b && guest_ok(e - 4u, 4u)) {
            uint32_t scr = ld4(mem, e - 4u);
            uint32_t tid = (scr && guest_ok(scr + 8u, 4u)) ? ld4(mem, scr + 8u) : 0u;
            /* Screen ID 0x1 (stack depth 1) is the base in-race HUD slot; Pause/Options pushes 0x3b+ on top. */
            if (tid != 0x1u || (e - b) > 4u) return 1;
        }
    }
    return 0;
}

int overrides_controls_menu_open(const uint8_t *mem) {
    if (!mem) return 0;
    uint32_t vt = current_state_vtable(mem);
    if (vt == VTABLE_GS_CONTROLS || vt == VTABLE_GS_IGM || vt == VTABLE_GS_IGP || vt == VTABLE_GS_IGTUTORIAL) return 1;
    uint32_t cm = ld4(mem, ADDR_CMENUMANAGER_INST);
    if (cm && guest_ok(cm + 0x14u, 4u)) {
        uint32_t b = ld4(mem, cm + 0x0cu);
        uint32_t e = ld4(mem, cm + 0x10u);
        if (e > b && guest_ok(e - 4u, 4u)) {
            uint32_t scr = ld4(mem, e - 4u);
            if (scr && guest_ok(scr + 8u, 4u) && ld4(mem, scr + 8u) == 0x22u) {
                return 1;
            }
        }
    }
    return 0;
}

int is_overridden_target(uint32_t target) {
    switch (target & ~1u) {
    case FN_NATIVE_CAN_MENU_3D:
    case FN_APP_REINIT_HELPER:
    case FN_APP_INIT:
    case FN_DEV_SETUP_GAME_FOR_DEVICE:
    case FN_CARCTRL_SET_MANUAL_FLAGS:
    case FN_CARCTRL_CALC_WHEEL_ANGLE:
    case FN_POSTFX_IS_RACE:
    case FN_MENU_GET_RAY:
    case FN_CAMERA_SET_FAR:
    case FN_CAMERA_SET_ASPECT:
    case FN_FS_ARCHIVES:
    case FN_FS_OPEN:
    case FN_FS_EXISTS:
    case FN_GL_DRAW_2D_RECT:
    case FN_GL_DRAW_2D_QUAD:
        return 1;
    default:
        return 0;
    }
}

int call_override(Cpu *c, uint8_t *mem, uint32_t target) {
    uint32_t key = target & ~1u;
    switch (key) {
    case FN_NATIVE_CAN_MENU_3D:
        c->r0 = 1u;
        return 1;

    case FN_APP_REINIT_HELPER:
    case FN_APP_INIT:
        call_original_target(c, mem, key);
        overrides_sync_2d_app_scale(mem);
        return 1;

    case FN_DEV_SETUP_GAME_FOR_DEVICE:
        call_original_target(c, mem, key);
        capture_base_device_config(mem);
        overrides_apply_graphics_settings(mem);
        return 1;

    case FN_CARCTRL_SET_MANUAL_FLAGS: {
        uint32_t cc = c->r0;
        if (controls_get_scheme() == PC_SCHEME_PC && cc && guest_ok(cc + 0x98u, 4u)) {
            uint32_t lc = ld4(mem, cc + 8u);
            if (lc && guest_ok(lc + 0x404u, 4u) && ld4(mem, lc + 0x400u) == 0u) {
                /* Route player car through digital/pedal branch (0=manual, 2=auto-accel) rather than Tilt pitch */
                st4(mem, cc + 0x90u, 0u);
                st4(mem, cc + 0x94u, controls_get_auto_accel() ? 2u : 0u);
            }
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_CARCTRL_CALC_WHEEL_ANGLE: {
        uint32_t cc = c->r0;
        if (controls_get_scheme() == PC_SCHEME_PC && cc && guest_ok(cc + 0x98u, 4u)) {
            uint32_t lc = ld4(mem, cc + 8u);
            if (lc && guest_ok(lc + 0x404u, 4u) && ld4(mem, lc + 0x400u) == 0u) {
                /* Route player car through Gameloft's shipped UpdateSteeringOnscreenButtons (0x34fbc8)
                 * rather than accelerometer steering, preserving native rate limits, speed damping, and clamping. */
                st4(mem, cc + 0x90u, 0u);
            }
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_POSTFX_IS_RACE: {
        static int live_refl = -1;
        if (live_refl < 0) {
            const char *e = getenv("FAST5_LIVE_REFLECTION");
            if (!e || !*e) e = getenv("FASTFIVE_LIVE_REFLECTION");
            live_refl = !(e && e[0] == '0' && e[1] == '\0');
        }
        if (live_refl) {
            c->r0 = 0u;
            return 1;
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_MENU_GET_RAY:
        if (g_resolution.engine_native &&
            (g_resolution.frame_w != g_resolution.design_w ||
             g_resolution.frame_h != g_resolution.design_h) &&
            c->r2 && guest_ok(c->r2, 8u)) {
            int32_t pos[2];
            pos[0] = (int32_t)ld4(mem, c->r2 + 0u);
            pos[1] = (int32_t)ld4(mem, c->r2 + 4u);
            double dw = (double)(g_resolution.design_w > 0 ? g_resolution.design_w : 800);
            double dh = (double)(g_resolution.design_h > 0 ? g_resolution.design_h : 480);
            double fx = (double)pos[0] * (double)g_resolution.frame_w / dw;
            double fy = (double)pos[1] * (double)g_resolution.frame_h / dh;
            st4(mem, c->r2 + 0u, (uint32_t)(int32_t)floor(fx + 0.5));
            st4(mem, c->r2 + 4u, (uint32_t)(int32_t)floor(fy + 0.5));
            call_original_target(c, mem, key);
            return 1;
        }
        call_original_target(c, mem, key);
        return 1;

    case FN_CAMERA_SET_FAR: {
        float far_v = 0.0f;
        memcpy(&far_v, &c->r1, 4);
        if (far_v >= 400.0f) {
            far_v *= video_get_far_multiplier();
            uint32_t fb = 0u;
            memcpy(&fb, &far_v, 4);
            c->r1 = fb;
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_CAMERA_SET_ASPECT: {
        int vx = 0, vy = 0, vw = res_width(), vh = res_height();
        video_get_viewport_rect(res_width(), res_height(), &vx, &vy, &vw, &vh);
        float want_aspect = video_get_aspect_override();
        if (want_aspect <= 0.0f && vw > 0 && vh > 0) {
            want_aspect = (float)((double)vw / (double)vh);
        }
        if (want_aspect > 0.1f) {
            float cur_a = 0.0f;
            memcpy(&cur_a, &c->r1, 4);
            if (fabsf(cur_a - 1.0f) > 0.02f) {
                uint32_t abits = 0u;
                memcpy(&abits, &want_aspect, 4);
                c->r1 = abits;
            }
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_FS_ARCHIVES:
    case FN_FS_OPEN:
    case FN_FS_EXISTS:
        alias_guest_name(c, mem);
        call_original_target(c, mem, key);
        return 1;

    case FN_GL_DRAW_2D_RECT: {
        if (gl_bridge_bound_fbo() == 0u && g_resolution.engine_native && !g_resolution.ui_native_2d) {
            uint32_t dest = c->r1;
            uint32_t clip = (c->sp && guest_ok(c->sp, 4u)) ? ld4(mem, c->sp) : 0u;
            if (dest && guest_ok(dest, 16u) && clip && guest_ok(clip, 16u)) {
                int32_t d_saved[4], c_saved[4];
                for (int i = 0; i < 4; i++) {
                    d_saved[i] = (int32_t)ld4(mem, dest + (uint32_t)i * 4u);
                    c_saved[i] = (int32_t)ld4(mem, clip + (uint32_t)i * 4u);
                }
                int dx = d_saved[0], dy = d_saved[1];
                int dw = d_saved[2] - d_saved[0], dh = d_saved[3] - d_saved[1];
                int cx = c_saved[0], cy = c_saved[1];
                int cw = c_saved[2] - c_saved[0], ch = c_saved[3] - c_saved[1];
                fast5_resolution_fit_rect(&dx, &dy, &dw, &dh);
                fast5_resolution_fit_rect(&cx, &cy, &cw, &ch);
                st4(mem, dest + 0u, (uint32_t)dx);
                st4(mem, dest + 4u, (uint32_t)dy);
                st4(mem, dest + 8u, (uint32_t)(dx + dw));
                st4(mem, dest + 12u, (uint32_t)(dy + dh));
                st4(mem, clip + 0u, (uint32_t)cx);
                st4(mem, clip + 4u, (uint32_t)cy);
                st4(mem, clip + 8u, (uint32_t)(cx + cw));
                st4(mem, clip + 12u, (uint32_t)(cy + ch));
                call_original_target(c, mem, key);
                for (int i = 0; i < 4; i++) {
                    st4(mem, dest + (uint32_t)i * 4u, (uint32_t)d_saved[i]);
                    st4(mem, clip + (uint32_t)i * 4u, (uint32_t)c_saved[i]);
                }
                return 1;
            }
        }
        call_original_target(c, mem, key);
        return 1;
    }

    case FN_GL_DRAW_2D_QUAD: {
        uint32_t drv = c->r0;
        uint32_t uv_addr = c->r2;
        if (drv && guest_ok(drv + 0xccu, 4u) && uv_addr && guest_ok(uv_addr, 16u)) {
            uint32_t mat_holder = ld4(mem, drv + 0xc8u);
            if (mat_holder && guest_ok(mat_holder + 8u, 4u)) {
                uint32_t out_tex_addr = 0x00902B10u;
                st4(mem, out_tex_addr, 0u);
                Cpu sub = *c;
                sub.r0 = mat_holder;
                sub.r1 = ld4(mem, mat_holder + 4u);
                sub.r2 = 0u;
                sub.r3 = out_tex_addr;
                sub.sp = c->sp - 64u;
                sub.lr = 0xDEADBEE0u;
                call_target(&sub, mem, FN_MAT_GET_TEXTURE);
                uint32_t tex = ld4(mem, out_tex_addr);
                if (tex && guest_ok(tex + 0x14u, 4u)) {
                    int32_t tw = (int32_t)ld4(mem, tex + 0xcu);
                    int32_t th = (int32_t)ld4(mem, tex + 0x10u);
                    if (tw >= 8 && tw <= 4096 && th >= 8 && th <= 4096) {
                        uint32_t saved_uv[4];
                        float uv[4];
                        for (int i = 0; i < 4; i++) {
                            saved_uv[i] = ld4(mem, uv_addr + (uint32_t)i * 4u);
                            memcpy(&uv[i], &saved_uv[i], 4);
                        }
                        if (uv[0] != uv[2] || uv[1] != uv[3]) {
                            float du = 0.5f / (float)tw;
                            float dv = 0.5f / (float)th;
                            float su = fabsf(uv[2] - uv[0]);
                            float sv = fabsf(uv[3] - uv[1]);
                            if (su > 0.0f && su <= 1.001f) {
                                if (su > 2.0f * du) {
                                    if (uv[0] < uv[2]) { uv[0] += du; uv[2] -= du; }
                                    else               { uv[0] -= du; uv[2] += du; }
                                } else {
                                    float m = 0.5f * (uv[0] + uv[2]);
                                    uv[0] = m; uv[2] = m;
                                }
                            }
                            if (sv > 0.0f && sv <= 1.001f) {
                                if (sv > 2.0f * dv) {
                                    if (uv[1] < uv[3]) { uv[1] += dv; uv[3] -= dv; }
                                    else               { uv[1] -= dv; uv[3] += dv; }
                                } else {
                                    float m = 0.5f * (uv[1] + uv[3]);
                                    uv[1] = m; uv[3] = m;
                                }
                            }
                            for (int i = 0; i < 4; i++) {
                                uint32_t bits;
                                memcpy(&bits, &uv[i], 4);
                                st4(mem, uv_addr + (uint32_t)i * 4u, bits);
                            }
                            call_original_target(c, mem, key);
                            for (int i = 0; i < 4; i++) {
                                st4(mem, uv_addr + (uint32_t)i * 4u, saved_uv[i]);
                            }
                            return 1;
                        }
                    }
                }
            }
        }
        call_original_target(c, mem, key);
        return 1;
    }

    default:
        return 0;
    }
}
