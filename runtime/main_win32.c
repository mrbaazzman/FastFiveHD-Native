/*
 * Native Windows host entry point for Fast Five: The Movie HD (v1.0.9 PowerVR).
 *
 * Strictly read-only access to 00742-Fast-5-HD-1.0.9-PowerVR.apk and GloftF5HP/.
 * All saves and configuration writes go to build/userdata/ (or userdata/).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#include <io.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "cpu.h"
#include "mem.h"
#include "movie.h"
#include "pc_ui.h"
#include "platform.h"
#include "resolution.h"
#include "video.h"

/* Function addresses in libFast5.so */
#define FN_JNI_ONLOAD                0x0029c604u
#define FN_GLRESLOADER_NATIVE_INIT   0x0029bf2cu
#define FN_DEVICE_NATIVE_INIT        0x0029a1b4u
#define FN_GLMEDIA_NATIVE_INIT       0x0029a814u
#define FN_GLGAME_NATIVE_INIT        0x002996ecu
#define FN_RENDERER_NATIVE_INIT      0x002991d8u
#define FN_RENDERER_NATIVE_RESIZE    0x00299440u
#define FN_RENDERER_NATIVE_RENDER    0x00299460u
#define FN_RENDERER_NATIVE_DESTROY   0x00299470u
#define FN_GLGAME_NATIVE_PAUSE       0x00299154u
#define FN_GLGAME_NATIVE_RESUME      0x00299180u
#define FN_GLGAME_NATIVE_KEY_UP      0x00299cf4u
#define FN_GLGAME_NATIVE_KEY_DOWN    0x00299d28u
#define FN_GLGAME_NATIVE_TOUCH_MOVE  0x00299d5cu
#define FN_GLGAME_NATIVE_TOUCH_DOWN  0x00299d6cu
#define FN_GLGAME_NATIVE_TOUCH_UP    0x00299de4u
#define FN_GLGAME_NATIVE_ACCEL       0x00299e28u
#define FN_APP_HANDLE_RESUME         0x0029cac8u

#define ADDR_GAME_INSTANCE           0x007f980cu
#define ADDR_INIT_ARRAY              0x0079f090u
#define INIT_ARRAY_COUNT             433u

#define MAIN_STACK_TOP               0x01800000u
#define JNI_FALLBACK_OBJ             0x00918FF0u

void     call_target(Cpu *c, uint8_t *mem, uint32_t target);
void     guest_init_data(uint8_t *mem, uint32_t mem_size);
void     imports_set_mem(uint8_t *mem);
void     java_bridge_init(uint8_t *mem, uint32_t mem_size);
uint32_t java_bridge_env(void);
uint32_t java_bridge_vm(void);
void     sync_guest_resize(Cpu *c, uint8_t *mem, int w, int h);
void     overrides_sync_2d_app_scale(uint8_t *mem);
void     overrides_apply_graphics_settings(uint8_t *mem);
int      overrides_in_race(const uint8_t *mem);
int      overrides_menu_open(const uint8_t *mem);
int      overrides_controls_menu_open(const uint8_t *mem);
long     gl_bridge_frame_draw_calls(void);

uint32_t guest_mem_size = GUEST_MEM_SIZE;
static uint8_t *g_mem = NULL;
static volatile int g_fault_armed = 0;
static jmp_buf g_fault_jmp;
static uint32_t g_fault_addr = 0;
static int g_fault_kind = 0;
static int g_pending_resize_w = 0, g_pending_resize_h = 0, g_has_pending_resize = 0;
static int g_game_ready = 0;

void guest_fault(uint32_t addr, int write) {
    g_fault_addr = addr;
    g_fault_kind = write;
    if (g_fault_armed) longjmp(g_fault_jmp, 1);
    fprintf(stderr, "FATAL guest_fault addr=0x%08x kind=%d\n", addr, write);
    fflush(stderr);
    exit(2);
}

static void init_cpu(Cpu *c) {
    memset(c, 0, sizeof(*c));
    c->sp = MAIN_STACK_TOP;
    c->lr = 0xDEADBEE0u;
}

static void invoke_guest(Cpu *c, uint32_t addr, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3) {
    c->r0 = r0;
    c->r1 = r1;
    c->r2 = r2;
    c->r3 = r3;
    c->sp = MAIN_STACK_TOP;
    c->lr = 0xDEADBEE0u;
    call_target(c, g_mem, addr);
}

static uint32_t f32_u32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void on_touch(int action, int pointer_id, int x, int y) {
    if (!g_mem || !g_game_ready) return;
    if (pc_ui_handle_mouse(action, 0, x, y)) return;
    double dx = (double)x, dy = (double)y;
    fast5_resolution_to_design((double)x, (double)y, &dx, &dy);
    int px = (int)(dx + 0.5);
    int py = (int)(dy + 0.5);
    int max_w = g_resolution.design_w > 0 ? g_resolution.design_w : 800;
    int max_h = g_resolution.design_h > 0 ? g_resolution.design_h : 480;
    if (px < 0) px = 0;
    if (px >= max_w) px = max_w - 1;
    if (py < 0) py = 0;
    if (py >= max_h) py = max_h - 1;

    Cpu c;
    init_cpu(&c);
    uint32_t sp_arg = MAIN_STACK_TOP - 16u;
    st4(g_mem, sp_arg, (uint32_t)pointer_id);
    c.sp = sp_arg;
    c.r0 = java_bridge_env();
    c.r1 = JNI_FALLBACK_OBJ;
    c.r2 = (uint32_t)px;
    c.r3 = (uint32_t)py;
    c.lr = 0xDEADBEE0u;
    uint32_t target = (action == 0) ? FN_GLGAME_NATIVE_TOUCH_DOWN :
                      (action == 1) ? FN_GLGAME_NATIVE_TOUCH_UP : FN_GLGAME_NATIVE_TOUCH_MOVE;
    call_target(&c, g_mem, target);
}

static void on_key(int android_keycode, int is_down) {
    if (!g_mem || !g_game_ready) return;
    Cpu c;
    init_cpu(&c);
    invoke_guest(&c, is_down ? FN_GLGAME_NATIVE_KEY_DOWN : FN_GLGAME_NATIVE_KEY_UP,
                 java_bridge_env(), JNI_FALLBACK_OBJ, (uint32_t)android_keycode, 0u);
}

static void on_resize(int w, int h) {
    g_pending_resize_w = w;
    g_pending_resize_h = h;
    g_has_pending_resize = 1;
}

static void on_focus(int active) {
    if (!g_mem || !g_game_ready) return;
    Cpu c;
    init_cpu(&c);
    invoke_guest(&c, active ? FN_GLGAME_NATIVE_RESUME : FN_GLGAME_NATIVE_PAUSE,
                 java_bridge_env(), JNI_FALLBACK_OBJ, 0u, 0u);
}

void controls_emit_android_key(int android_keycode, int is_down) {
    on_key(android_keycode, is_down);
}

void controls_emit_ui_tap(int x800, int y480) {
    if (!g_mem || !g_game_ready) return;
    Cpu c;
    init_cpu(&c);
    c.sp = MAIN_STACK_TOP - 16u;
    st4(g_mem, c.sp, 0u);
    c.r0 = java_bridge_env();
    c.r1 = JNI_FALLBACK_OBJ;
    c.r2 = (uint32_t)x800;
    c.r3 = (uint32_t)y480;
    c.lr = 0xDEADBEE0u;
    call_target(&c, g_mem, FN_GLGAME_NATIVE_TOUCH_DOWN);

    init_cpu(&c);
    c.sp = MAIN_STACK_TOP - 16u;
    st4(g_mem, c.sp, 0u);
    c.r0 = java_bridge_env();
    c.r1 = JNI_FALLBACK_OBJ;
    c.r2 = (uint32_t)x800;
    c.r3 = (uint32_t)y480;
    c.lr = 0xDEADBEE0u;
    call_target(&c, g_mem, FN_GLGAME_NATIVE_TOUCH_UP);
}

void controls_emit_gamepad_btn(uint32_t gp_mask, int is_down) {
    if (!g_mem) return;
    uint32_t game = ld4(g_mem, ADDR_GAME_INSTANCE);
    if (!game || !guest_ok(game + 0xB0u, 4)) return;
    uint32_t p0 = ld4(g_mem, game + 0x9Cu);
    uint32_t p1 = ld4(g_mem, game + 0xA0u);
    if (is_down) {
        p0 |= gp_mask;
        p1 |= gp_mask;
    } else {
        p0 &= ~gp_mask;
        p1 &= ~gp_mask;
    }
    st4(g_mem, game + 0x9Cu, p0);
    st4(g_mem, game + 0xA0u, p1);
}

void controls_emit_gamepad_pulse(uint32_t gp_mask) {
    if (!g_mem) return;
    uint32_t game = ld4(g_mem, ADDR_GAME_INSTANCE);
    if (!game || !guest_ok(game + 0xB0u, 4)) return;
    /* GamePadManager (+0x98) lives on Game::ms_instance (0x007f980c).
     * ProcessGamePads (0x30a678) only dispatches release event (+0x14 -> +0x0C, mode 2)
     * when (old_held & mask) != 0, so seed +0x08 (= game+0xA0) and +0x14 (= game+0xAC) together. */
    st4(g_mem, game + 0xA0u, ld4(g_mem, game + 0xA0u) | gp_mask);
    st4(g_mem, game + 0xACu, ld4(g_mem, game + 0xACu) | gp_mask);
}

static void pump_accel_to_guest(void) {
    if (!g_mem) return;
    float ax = 0.0f, ay = 0.0f, az = 9.81f;
    platform_get_accel(&ax, &ay, &az);
    Cpu c;
    init_cpu(&c);
    c.sp = MAIN_STACK_TOP - 16u;
    st4(g_mem, c.sp, f32_u32(az));
    c.r0 = java_bridge_env();
    c.r1 = JNI_FALLBACK_OBJ;
    c.r2 = f32_u32(ax);
    c.r3 = f32_u32(ay);
    c.lr = 0xDEADBEE0u;
    call_target(&c, g_mem, FN_GLGAME_NATIVE_ACCEL);
}

static void ensure_dir_tree(void) {
    _mkdir("userdata");
    _mkdir("userdata/res");
    if (GetFileAttributesA("build/guest.bin") != INVALID_FILE_ATTRIBUTES) {
        _mkdir("build/userdata");
        _mkdir("build/userdata/res");
    }
}

static int file_exists_local(const char *p) {
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

static FILE *open_guest_image(void) {
    static const char *const cands[] = { "build/guest.bin", "guest.bin" };
    for (int i = 0; i < 2; i++) {
        FILE *f = fopen(cands[i], "rb");
        if (f) return f;
    }
    return NULL;
}

int main(int argc, char **argv) {
    int want_debug_log = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--debug-log") == 0) want_debug_log = 1;
    }
    if (!file_exists_local("build/guest.bin") && !file_exists_local("guest.bin")) {
        char exe_dir[MAX_PATH];
        DWORD n = GetModuleFileNameA(NULL, exe_dir, (DWORD)sizeof(exe_dir));
        if (n > 0 && n < (DWORD)sizeof(exe_dir)) {
            char *sl = strrchr(exe_dir, '\\');
            if (!sl) sl = strrchr(exe_dir, '/');
            if (sl) {
                *sl = '\0';
                _chdir(exe_dir);
            }
        }
    }
    if (want_debug_log) {
        FILE *lf = fopen("fastfive_debug.log", "w");
        if (lf) {
            _dup2(_fileno(lf), _fileno(stdout));
            _dup2(_fileno(lf), _fileno(stderr));
            fclose(lf);
            setvbuf(stderr, NULL, _IONBF, 0);
        }
    }
    ensure_dir_tree();
    video_init();
    controls_init();

    g_mem = (uint8_t *)calloc(1, guest_mem_size);
    if (!g_mem) {
        fprintf(stderr, "OOM allocating %u bytes\n", guest_mem_size);
        return 1;
    }

    FILE *f = open_guest_image();
    if (!f) {
        fprintf(stderr, "missing build/guest.bin or guest.bin\n");
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || (uint32_t)sz > guest_mem_size ||
        fread(g_mem, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "failed reading guest.bin\n");
        fclose(f);
        return 1;
    }
    fclose(f);

    imports_set_mem(g_mem);
    guest_init_data(g_mem, guest_mem_size);
    java_bridge_init(g_mem, guest_mem_size);

    /* Run C++ static constructors (.init_array) */
    uint32_t ctor_ran = 0;
    for (uint32_t i = 0; i < INIT_ARRAY_COUNT; i++) {
        uint32_t fn = ld4(g_mem, ADDR_INIT_ARRAY + i * 4u);
        if (!fn || fn == 0xFFFFFFFFu) continue;
        Cpu c;
        init_cpu(&c);
        g_fault_armed = 1;
        if (setjmp(g_fault_jmp) == 0) {
            call_target(&c, g_mem, fn);
            ctor_ran++;
        } else {
            g_fault_armed = 0;
            fprintf(stderr, "CTOR[%u] 0x%08x FAULTED at 0x%08x kind=%d\n",
                    i, fn, g_fault_addr, g_fault_kind);
            return 1;
        }
        g_fault_armed = 0;
    }
    fprintf(stderr, "fastfive: %u/%u ctors OK\n", ctor_ran, INIT_ARRAY_COUNT);

    int w = FASTFIVE_DEFAULT_W, h = FASTFIVE_DEFAULT_H;
    res_init_default(&w, &h);
    platform_set_callbacks(on_touch, on_key, on_resize, on_focus);
    if (!platform_init(w, h, "Fast Five: The Movie HD")) {
        return 1;
    }
    w = platform_width();
    h = platform_height();

    {
        const char *ui_env = getenv("FAST5_UI_2D");
        int ui_native_2d = (ui_env && strcmp(ui_env, "native") == 0) ? 1 : 0;
        const char *fit_env = getenv("FAST5_UI_FIT");
        int fill = (video_get_ui_fit() == VID_FIT_FILL) ? 1 : 0, crop = 0;
        if (fit_env && strcmp(fit_env, "letterbox") == 0) fill = 0;
        else if (fit_env && strcmp(fit_env, "fill") == 0) fill = 1;
        else if (fit_env && strcmp(fit_env, "crop") == 0) { fill = 0; crop = 1; }
        const char *mode_env = getenv("FAST5_ENGINE_RES");
        int engine_native = (mode_env && strcmp(mode_env, "design") == 0) ? 0 : 1;
        int dw = ui_native_2d ? w : 800;
        int dh = ui_native_2d ? h : 480;
        fast5_resolution_setup(dw, dh, w, h, fill, engine_native, ui_native_2d, crop);
    }

    Cpu cpu;
    init_cpu(&cpu);
    uint32_t env = java_bridge_env();
    uint32_t vm  = java_bridge_vm();

    invoke_guest(&cpu, FN_JNI_ONLOAD, vm, 0u, 0u, 0u);
    invoke_guest(&cpu, FN_GLRESLOADER_NATIVE_INIT, env, JNI_FALLBACK_OBJ, 0u, 0u);
    invoke_guest(&cpu, FN_DEVICE_NATIVE_INIT, env, JNI_FALLBACK_OBJ, 0u, 0u);
    invoke_guest(&cpu, FN_GLGAME_NATIVE_INIT, env, JNI_FALLBACK_OBJ, 0u, 0u);

    /* Play intro video cleanly over ANGLE before game init if present */
    if (file_exists_local("GloftF5HP/res/LOGO_Gameloft_480x800.mp4")) {
        movie_play_mp4("GloftF5HP/res/LOGO_Gameloft_480x800.mp4");
    }
    platform_set_video_completed(1);

    /* Initialize game at native host resolution (lang = 0 = English) */
    int eng_w = g_resolution.engine_native ? w : g_resolution.design_w;
    int eng_h = g_resolution.engine_native ? h : g_resolution.design_h;
    cpu.sp = MAIN_STACK_TOP - 16u;
    st4(g_mem, cpu.sp, 0u); /* arg5: lang = 0 */
    cpu.r0 = env;
    cpu.r1 = JNI_FALLBACK_OBJ;
    cpu.r2 = (uint32_t)eng_w;
    cpu.r3 = (uint32_t)eng_h;
    cpu.lr = 0xDEADBEE0u;
    call_target(&cpu, g_mem, FN_RENDERER_NATIVE_INIT);
    overrides_sync_2d_app_scale(g_mem);

    /* Keep audio/focus awake immediately */
    g_game_ready = 1;
    invoke_guest(&cpu, FN_GLGAME_NATIVE_RESUME, env, JNI_FALLBACK_OBJ, 0u, 0u);

    int max_frames = 0;
    const char *emf = getenv("FASTFIVE_MAX_FRAMES");
    if (emf) max_frames = atoi(emf);
    const char *sshot = getenv("FASTFIVE_SCREENSHOT");
    int sshot_frame = 120;
    if (getenv("FASTFIVE_SCREENSHOT_FRAME")) sshot_frame = atoi(getenv("FASTFIVE_SCREENSHOT_FRAME"));
    const char *shots_env = getenv("FASTFIVE_SHOTS"); /* "f1:path1,f2:path2" */
    const char *taps_env  = getenv("FASTFIVE_TAP");   /* "f1:x1:y1,f2:x2:y2" */
    const char *keys_env  = getenv("FASTFIVE_KEYS");  /* "f1:vk1:down1,..." */

    int frame = 0;
    while (platform_poll()) {
        if (g_has_pending_resize) {
            g_has_pending_resize = 0;
            sync_guest_resize(&cpu, g_mem, g_pending_resize_w, g_pending_resize_h);
        }
        if (video_consume_resize_needed()) {
            sync_guest_resize(&cpu, g_mem, platform_width(), platform_height());
        }

        if (keys_env && *keys_env) {
            const char *p = keys_env;
            while (*p) {
                int kf = -1, kv = 0, kd = 0;
                if (sscanf(p, "%d:%i:%d", &kf, &kv, &kd) == 3 && kf == frame && kv > 0 && kv < 256) {
                    if (kv == VK_F3 && kd && !controls_is_capturing()) {
                        pc_ui_toggle_tab(1);
                    } else if (kv == VK_F4 && kd && !controls_is_capturing()) {
                        pc_ui_toggle_tab(0);
                    } else if (pc_ui_is_open() && !controls_is_capturing()) {
                        pc_ui_handle_key((uint16_t)kv, kd);
                    } else {
                        controls_handle_win32_key((uint16_t)kv, kd);
                    }
                }
                const char *comma = strchr(p, ',');
                if (!comma) break;
                p = comma + 1;
            }
        }

        overrides_apply_graphics_settings(g_mem);
        overrides_sync_2d_app_scale(g_mem);
        {
            int in_r = overrides_in_race(g_mem);
            int m_op = overrides_menu_open(g_mem);
            int c_op = overrides_controls_menu_open(g_mem);
            pc_ui_set_context(in_r, m_op, c_op);
            controls_poll(in_r, m_op, controls_is_typing_mode());
        }
        pump_accel_to_guest();

        if (taps_env && *taps_env) {
            const char *p = taps_env;
            while (*p) {
                int tf = -1, tx = 0, ty = 0, nch = 0;
                if (sscanf(p, "%d:%d:%d%n", &tf, &tx, &ty, &nch) == 3 && tf >= 0) {
                    if (frame == tf) on_touch(0, 0, tx, ty);
                    else if (frame == tf + 2) on_touch(1, 0, tx, ty);
                }
                const char *comma = strchr(p, ',');
                if (!comma) break;
                p = comma + 1;
            }
        }

        if (sshot && frame == sshot_frame) {
            platform_screenshot_next(sshot);
        }
        if (shots_env && *shots_env) {
            const char *p = shots_env;
            while (*p) {
                int sf = -1;
                char spath[260] = {0};
                if (sscanf(p, "%d:%259[^,]", &sf, spath) == 2 && sf == frame) {
                    platform_screenshot_next(spath);
                    break;
                }
                const char *comma = strchr(p, ',');
                if (!comma) break;
                p = comma + 1;
            }
        }

        uint32_t sw_before = platform_swap_count();
        invoke_guest(&cpu, FN_RENDERER_NATIVE_RENDER, env, JNI_FALLBACK_OBJ, 0u, 0u);
        long dc = gl_bridge_frame_draw_calls();
        if (platform_swap_count() == sw_before) {
            platform_swap();
        }
        if (getenv("FASTFIVE_FRAME_TRACE") && (frame < 5 || (frame % 30) == 0)) {
            fprintf(stderr, "frame=%d draw_calls=%ld swaps=%u\n", frame, dc, platform_swap_count());
        }

        frame++;
        if (max_frames > 0 && frame >= max_frames) break;
        video_pace_frame();
    }

    invoke_guest(&cpu, FN_RENDERER_NATIVE_DESTROY, env, JNI_FALLBACK_OBJ, 0u, 0u);
    platform_shutdown();
    return 0;
}
