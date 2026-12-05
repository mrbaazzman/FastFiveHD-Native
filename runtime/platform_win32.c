/*
 * Win32 window + ANGLE EGL (libEGL.dll + libGLESv2.dll + d3dcompiler_47.dll) host platform
 * for Fast Five: The Movie HD.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "pc_ui.h"
#include "platform.h"
#include "resolution.h"
#include "video.h"

typedef void *EGLDisplay;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef void *EGLConfig;
typedef void *EGLNativeDisplayType;
typedef void *EGLNativeWindowType;
typedef unsigned int EGLBoolean;
typedef int32_t EGLint;
typedef uint32_t EGLenum;

#define EGL_NO_DISPLAY      ((EGLDisplay)0)
#define EGL_NO_SURFACE      ((EGLSurface)0)
#define EGL_NO_CONTEXT      ((EGLContext)0)
#define EGL_DEFAULT_DISPLAY ((EGLNativeDisplayType)0)
#define EGL_TRUE            1u
#define EGL_NONE            0x3038
#define EGL_RED_SIZE        0x3024
#define EGL_GREEN_SIZE      0x3023
#define EGL_BLUE_SIZE       0x3022
#define EGL_ALPHA_SIZE      0x3021
#define EGL_DEPTH_SIZE      0x3025
#define EGL_STENCIL_SIZE    0x3026
#define EGL_SURFACE_TYPE    0x3033
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_WINDOW_BIT      0x0004
#define EGL_PBUFFER_BIT     0x0001
#define EGL_OPENGL_ES2_BIT  0x0004
#define EGL_OPENGL_ES_API   0x30A0u
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WIDTH           0x3057
#define EGL_HEIGHT          0x3056

typedef EGLDisplay (__stdcall *PFN_eglGetDisplay)(EGLNativeDisplayType);
typedef EGLBoolean (__stdcall *PFN_eglInitialize)(EGLDisplay, EGLint *, EGLint *);
typedef EGLBoolean (__stdcall *PFN_eglTerminate)(EGLDisplay);
typedef EGLBoolean (__stdcall *PFN_eglBindAPI)(EGLenum);
typedef EGLBoolean (__stdcall *PFN_eglChooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
typedef EGLSurface (__stdcall *PFN_eglCreateWindowSurface)(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *);
typedef EGLSurface (__stdcall *PFN_eglCreatePbufferSurface)(EGLDisplay, EGLConfig, const EGLint *);
typedef EGLBoolean (__stdcall *PFN_eglDestroySurface)(EGLDisplay, EGLSurface);
typedef EGLContext (__stdcall *PFN_eglCreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
typedef EGLBoolean (__stdcall *PFN_eglDestroyContext)(EGLDisplay, EGLContext);
typedef EGLBoolean (__stdcall *PFN_eglMakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
typedef EGLBoolean (__stdcall *PFN_eglSwapBuffers)(EGLDisplay, EGLSurface);
typedef EGLBoolean (__stdcall *PFN_eglSwapInterval)(EGLDisplay, EGLint);
typedef EGLBoolean (__stdcall *PFN_eglQuerySurface)(EGLDisplay, EGLSurface, EGLint, EGLint *);
typedef EGLint     (__stdcall *PFN_eglGetError)(void);
typedef void      *(__stdcall *PFN_eglGetProcAddress)(const char *);

static HMODULE g_d3d_mod = NULL, g_gles_mod = NULL, g_egl_mod = NULL;
static HWND    g_hwnd = NULL;
static HDC     g_hdc = NULL;
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLConfig  g_cfg = NULL;
static EGLSurface g_surf = EGL_NO_SURFACE, g_aux_surf = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT, g_aux_ctx = EGL_NO_CONTEXT;

static PFN_eglGetDisplay           p_eglGetDisplay;
static PFN_eglInitialize           p_eglInitialize;
static PFN_eglTerminate            p_eglTerminate;
static PFN_eglBindAPI              p_eglBindAPI;
static PFN_eglChooseConfig         p_eglChooseConfig;
static PFN_eglCreateWindowSurface  p_eglCreateWindowSurface;
static PFN_eglCreatePbufferSurface p_eglCreatePbufferSurface;
static PFN_eglDestroySurface       p_eglDestroySurface;
static PFN_eglCreateContext        p_eglCreateContext;
static PFN_eglDestroyContext       p_eglDestroyContext;
static PFN_eglMakeCurrent          p_eglMakeCurrent;
static PFN_eglSwapBuffers          p_eglSwapBuffers;
static PFN_eglSwapInterval         p_eglSwapInterval;
static PFN_eglQuerySurface         p_eglQuerySurface;
static PFN_eglGetError             p_eglGetError;
static PFN_eglGetProcAddress       p_eglGetProcAddress;

static volatile int g_quit = 0;
static int          g_focused = 1;
static int          g_fullscreen = 0;
static int          g_video_completed = 0;
static WINDOWPLACEMENT g_prev_wp;

static PlatformTouchFn  g_touch_cb = NULL;
static PlatformKeyFn    g_key_cb = NULL;
static PlatformResizeFn g_resize_cb = NULL;
static PlatformFocusFn  g_focus_cb = NULL;

static float g_accel[3] = { 0.0f, 0.0f, 9.81f };
static int   g_mouse_down = 0, g_mouse_x = 0, g_mouse_y = 0;
static char  g_screenshot_path[260] = {0};

void gl_bridge_reset_letterbox(void);
int  gl_bridge_save_ppm(const char *path);

static void enable_dpi_awareness(void) {
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        typedef BOOL (WINAPI *PFN_SetDpiCtx)(HANDLE);
        typedef BOOL (WINAPI *PFN_SetDpiAware)(void);
        PFN_SetDpiCtx pSetCtx = (PFN_SetDpiCtx)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (pSetCtx && pSetCtx((HANDLE)(intptr_t)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) {
            return;
        }
        PFN_SetDpiAware pAware = (PFN_SetDpiAware)(void *)GetProcAddress(u32, "SetProcessDPIAware");
        if (pAware) pAware();
    }
}

static HMODULE load_angle_dll(const char *name) {
    HMODULE h = LoadLibraryA(name);
    if (h) return h;
    char exe[MAX_PATH], buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        char *sl = strrchr(exe, '\\');
        if (sl) {
            *(sl + 1) = '\0';
            snprintf(buf, sizeof(buf), "%s%s", exe, name);
            h = LoadLibraryA(buf);
            if (h) return h;
        }
    }
    snprintf(buf, sizeof(buf), "build\\%s", name);
    return LoadLibraryA(buf);
}

static HMONITOR select_target_monitor(HWND hwnd) {
    if (hwnd) return MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    POINT pt;
    if (GetCursorPos(&pt)) return MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    return MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

static void compute_toggle_windowed_size(const MONITORINFO *mi, int *w_io, int *h_io) {
    int work_w = (int)(mi->rcWork.right - mi->rcWork.left);
    int work_h = (int)(mi->rcWork.bottom - mi->rcWork.top);
    int w = *w_io, h = *h_io;
    if (w >= work_w || h >= work_h) {
        w = (work_w * 4) / 5;
        h = (w * 9) / 16;
        if (h > (work_h * 4) / 5) {
            h = (work_h * 4) / 5;
            w = (h * 16) / 9;
        }
    }
    *w_io = w; *h_io = h;
}

static void compute_centered_window_rect(const MONITORINFO *mi, int cw, int ch, RECT *out) {
    RECT rc = { 0, 0, cw, ch };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    int ww = (int)(rc.right - rc.left);
    int wh = (int)(rc.bottom - rc.top);
    int avail_w = (int)(mi->rcWork.right - mi->rcWork.left);
    int avail_h = (int)(mi->rcWork.bottom - mi->rcWork.top);
    int x = (int)mi->rcWork.left + (avail_w > ww ? (avail_w - ww) / 2 : 0);
    int y = (int)mi->rcWork.top  + (avail_h > wh ? (avail_h - wh) / 2 : 0);
    out->left = x; out->top = y; out->right = x + ww; out->bottom = y + wh;
}

static int map_typing_vk_to_android(WPARAM wp) {
    if (wp == VK_ESCAPE) return 4;   /* KEYCODE_BACK */
    if (wp == VK_RETURN || wp == VK_SPACE) return 66; /* KEYCODE_ENTER */
    if (wp == VK_LEFT)  return 21;
    if (wp == VK_RIGHT) return 22;
    if (wp == VK_UP)    return 19;
    if (wp == VK_DOWN)  return 20;
    if (wp == VK_BACK)  return 67;
    return 0;
}

void platform_query_monitor_size(int *w_out, int *h_out) {
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoA(select_target_monitor(g_hwnd), &mi)) {
        if (w_out) *w_out = (int)(mi.rcMonitor.right - mi.rcMonitor.left);
        if (h_out) *h_out = (int)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    } else {
        if (w_out) *w_out = GetSystemMetrics(SM_CXSCREEN);
        if (h_out) *h_out = GetSystemMetrics(SM_CYSCREEN);
    }
}

void platform_apply_video_mode(int fullscreen, int w, int h) {
    if (!g_hwnd) return;
    DWORD style = (DWORD)GetWindowLongPtrA(g_hwnd, GWL_STYLE);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    int has_mi = GetMonitorInfoA(select_target_monitor(g_hwnd), &mi) != 0;
    if (fullscreen) {
        if (!g_fullscreen) {
            memset(&g_prev_wp, 0, sizeof(g_prev_wp));
            g_prev_wp.length = sizeof(g_prev_wp);
            GetWindowPlacement(g_hwnd, &g_prev_wp);
        }
        DWORD fs_style = (style & ~(DWORD)WS_OVERLAPPEDWINDOW) | WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
        SetWindowLongPtrA(g_hwnd, GWL_STYLE, (LONG_PTR)fs_style);
        if (has_mi) {
            SetWindowPos(g_hwnd, HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        g_fullscreen = 1;
    } else {
        DWORD win_style = (style & ~(DWORD)WS_POPUP) | WS_OVERLAPPEDWINDOW;
        SetWindowLongPtrA(g_hwnd, GWL_STYLE, (LONG_PTR)win_style);
        if (w < 320 || h < 240) { w = FASTFIVE_DEFAULT_W; h = FASTFIVE_DEFAULT_H; }
        if (has_mi) {
            int mon_w = (int)(mi.rcMonitor.right - mi.rcMonitor.left);
            int mon_h = (int)(mi.rcMonitor.bottom - mi.rcMonitor.top);
            if (w >= mon_w || h >= mon_h) compute_toggle_windowed_size(&mi, &w, &h);
        }
        RECT wrc = { 0, 0, w, h };
        if (has_mi) compute_centered_window_rect(&mi, w, h, &wrc);
        else AdjustWindowRect(&wrc, WS_OVERLAPPEDWINDOW, FALSE);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST,
                     wrc.left, wrc.top, wrc.right - wrc.left, wrc.bottom - wrc.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = 0;
    }
    RECT crect;
    if (GetClientRect(g_hwnd, &crect)) {
        int cw = (int)(crect.right - crect.left);
        int ch = (int)(crect.bottom - crect.top);
        if (cw >= 320 && ch >= 240) {
            res_set(cw, ch);
            if (g_resize_cb) g_resize_cb(cw, ch);
        }
    }
}

static void toggle_fullscreen(void) {
    if (!g_hwnd) return;
    DWORD style = (DWORD)GetWindowLongPtrA(g_hwnd, GWL_STYLE);
    if (!g_fullscreen) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        memset(&g_prev_wp, 0, sizeof(g_prev_wp));
        g_prev_wp.length = sizeof(g_prev_wp);
        if (GetWindowPlacement(g_hwnd, &g_prev_wp) &&
            GetMonitorInfoA(select_target_monitor(g_hwnd), &mi)) {
            DWORD fs_style = (style & ~(DWORD)WS_OVERLAPPEDWINDOW) | WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
            SetWindowLongPtrA(g_hwnd, GWL_STYLE, (LONG_PTR)fs_style);
            SetWindowPos(g_hwnd, HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_fullscreen = 1;
        }
    } else {
        DWORD win_style = (style & ~(DWORD)WS_POPUP) | WS_OVERLAPPEDWINDOW;
        SetWindowLongPtrA(g_hwnd, GWL_STYLE, (LONG_PTR)win_style);
        if (g_prev_wp.length == sizeof(g_prev_wp) &&
            g_prev_wp.rcNormalPosition.right > g_prev_wp.rcNormalPosition.left) {
            SetWindowPlacement(g_hwnd, &g_prev_wp);
            SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        } else {
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            RECT wrc = { 0, 0, FASTFIVE_DEFAULT_W, FASTFIVE_DEFAULT_H };
            if (GetMonitorInfoA(select_target_monitor(g_hwnd), &mi)) {
                int ww = FASTFIVE_DEFAULT_W, wh = FASTFIVE_DEFAULT_H;
                compute_toggle_windowed_size(&mi, &ww, &wh);
                compute_centered_window_rect(&mi, ww, wh, &wrc);
            } else {
                AdjustWindowRect(&wrc, WS_OVERLAPPEDWINDOW, FALSE);
            }
            SetWindowPos(g_hwnd, HWND_NOTOPMOST,
                         wrc.left, wrc.top, wrc.right - wrc.left, wrc.bottom - wrc.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        g_fullscreen = 0;
    }
    video_notify_fullscreen(g_fullscreen);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        g_quit = 1;
        PostQuitMessage(0);
        return 0;
    case WM_DESTROY:
        g_quit = 1;
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        if (mmi->ptMaxTrackSize.x < 16384) mmi->ptMaxTrackSize.x = 16384;
        if (mmi->ptMaxTrackSize.y < 16384) mmi->ptMaxTrackSize.y = 16384;
        return 0;
    }
    case WM_DISPLAYCHANGE: {
        if (g_fullscreen && !IsIconic(hwnd)) {
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoA(select_target_monitor(hwnd), &mi)) {
                SetWindowPos(hwnd, HWND_TOP,
                             mi.rcMonitor.left, mi.rcMonitor.top,
                             mi.rcMonitor.right - mi.rcMonitor.left,
                             mi.rcMonitor.bottom - mi.rcMonitor.top,
                             SWP_NOOWNERZORDER | SWP_NOACTIVATE);
            }
        }
        return 0;
    }
    case WM_DPICHANGED: {
        if (!g_fullscreen) {
            const RECT *suggested = (const RECT *)lp;
            SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_ACTIVATE: {
        int active = (LOWORD(wp) != WA_INACTIVE);
        g_focused = active;
        if (!active) {
            controls_clear_pressed_states();
            if (g_mouse_down) {
                g_mouse_down = 0;
                ReleaseCapture();
                if (g_touch_cb) g_touch_cb(1, 0, g_mouse_x, g_mouse_y);
            }
        }
        if (g_focus_cb && !getenv("FASTFIVE_ALWAYS_ACTIVE")) {
            g_focus_cb(active);
        }
        return 0;
    }
    case WM_SIZE: {
        int w = (int)LOWORD(lp);
        int h = (int)HIWORD(lp);
        if (w >= 320 && h >= 240 && wp != SIZE_MINIMIZED) {
            res_set(w, h);
            if (g_resize_cb) g_resize_cb(w, h);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
        g_mouse_x = GET_X_LPARAM(lp);
        g_mouse_y = GET_Y_LPARAM(lp);
        if (pc_ui_handle_mouse(0, 0, g_mouse_x, g_mouse_y)) return 0;
        if (!g_mouse_down) {
            SetCapture(hwnd);
            g_mouse_down = 1;
            if (g_touch_cb) g_touch_cb(0, 0, g_mouse_x, g_mouse_y);
        }
        return 0;
    case WM_RBUTTONDOWN:
        g_mouse_x = GET_X_LPARAM(lp);
        g_mouse_y = GET_Y_LPARAM(lp);
        if (pc_ui_handle_mouse(0, 1, g_mouse_x, g_mouse_y)) return 0;
        return 0;
    case WM_MOUSEMOVE:
        g_mouse_x = GET_X_LPARAM(lp);
        g_mouse_y = GET_Y_LPARAM(lp);
        if (pc_ui_handle_mouse(2, 0, g_mouse_x, g_mouse_y)) return 0;
        if (g_mouse_down && g_touch_cb) g_touch_cb(2, 0, g_mouse_x, g_mouse_y);
        return 0;
    case WM_LBUTTONUP:
        g_mouse_x = GET_X_LPARAM(lp);
        g_mouse_y = GET_Y_LPARAM(lp);
        if (pc_ui_handle_mouse(1, 0, g_mouse_x, g_mouse_y)) {
            if (g_mouse_down) { g_mouse_down = 0; ReleaseCapture(); }
            return 0;
        }
        if (g_mouse_down) {
            g_mouse_down = 0;
            ReleaseCapture();
            if (g_touch_cb) g_touch_cb(1, 0, g_mouse_x, g_mouse_y);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (g_mouse_down) {
            g_mouse_down = 0;
            if (g_touch_cb) g_touch_cb(1, 0, g_mouse_x, g_mouse_y);
        }
        return 0;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
        if ((msg == WM_SYSKEYDOWN && wp == VK_RETURN) || wp == VK_F11) {
            if (!(lp & (1 << 30))) toggle_fullscreen();
            return 0;
        }
        if (wp == VK_F3 && !(lp & (1 << 30)) && !controls_is_capturing()) {
            pc_ui_toggle_tab(1);
            return 0;
        }
        if (wp == VK_F4 && !(lp & (1 << 30)) && !controls_is_capturing()) {
            pc_ui_toggle_tab(0);
            return 0;
        }
        if (pc_ui_is_open() && !controls_is_capturing()) {
            if (!(lp & (1 << 30)) && pc_ui_handle_key((uint16_t)wp, 1)) return 0;
            return 0;
        }
        if (!(lp & (1 << 30)) && !controls_is_capturing()) {
            int cyc_idx = -1;
            switch (wp) {
            case VK_F2:  video_cycle_vsync();         cyc_idx = 4; break;
            case VK_F5:  video_cycle_quality();       cyc_idx = 5; break;
            case VK_F6:  video_cycle_draw_distance(); cyc_idx = 6; break;
            case VK_F7:  video_cycle_anisotropy();    cyc_idx = 7; break;
            case VK_F8:  video_cycle_fov();           cyc_idx = 8; break;
            case VK_F9:  video_cycle_aspect();        cyc_idx = 2; break;
            case VK_F10: video_cycle_fps();           cyc_idx = 3; break;
            default: break;
            }
            if (cyc_idx >= 0) {
                char lbl[64];
                video_format_button_label(cyc_idx, lbl, (int)sizeof(lbl));
                fprintf(stderr, "video: %s\n", lbl);
                return 0;
            }
        }
        if (!(lp & (1 << 30))) {
            int handled = controls_handle_win32_key((uint16_t)wp, 1);
            if (!handled && g_key_cb) {
                int kc = map_typing_vk_to_android(wp);
                if (kc) g_key_cb(kc, 1);
            }
        }
        return 0;
    }
    case WM_SYSKEYUP:
    case WM_KEYUP: {
        if (pc_ui_is_open() && !controls_is_capturing()) {
            pc_ui_handle_key((uint16_t)wp, 0);
            return 0;
        }
        int handled = controls_handle_win32_key((uint16_t)wp, 0);
        if (!handled && g_key_cb) {
            int kc = map_typing_vk_to_android(wp);
            if (kc) g_key_cb(kc, 0);
        }
        return 0;
    }
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

int platform_init(int w, int h, const char *title) {
    enable_dpi_awareness();
    res_set(w, h);
    g_d3d_mod  = load_angle_dll("d3dcompiler_47.dll");
    g_gles_mod = load_angle_dll("libGLESv2.dll");
    g_egl_mod  = load_angle_dll("libEGL.dll");
    if (!g_egl_mod || !g_gles_mod) {
        fprintf(stderr, "platform: failed to load libEGL.dll (%p) / libGLESv2.dll (%p)\n",
                (void *)g_egl_mod, (void *)g_gles_mod);
        return 0;
    }

#define LOAD_EGL(fn) \
    p_##fn = (PFN_##fn)(void *)GetProcAddress(g_egl_mod, #fn); \
    if (!p_##fn) { fprintf(stderr, "platform: missing EGL export %s\n", #fn); return 0; }
    LOAD_EGL(eglGetDisplay)
    LOAD_EGL(eglInitialize)
    LOAD_EGL(eglTerminate)
    LOAD_EGL(eglBindAPI)
    LOAD_EGL(eglChooseConfig)
    LOAD_EGL(eglCreateWindowSurface)
    LOAD_EGL(eglCreatePbufferSurface)
    LOAD_EGL(eglDestroySurface)
    LOAD_EGL(eglCreateContext)
    LOAD_EGL(eglDestroyContext)
    LOAD_EGL(eglMakeCurrent)
    LOAD_EGL(eglSwapBuffers)
    LOAD_EGL(eglSwapInterval)
    LOAD_EGL(eglQuerySurface)
    LOAD_EGL(eglGetError)
    LOAD_EGL(eglGetProcAddress)
#undef LOAD_EGL

    HINSTANCE hi = GetModuleHandleA(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hi;
    wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "FastFiveWinClass";
    RegisterClassA(&wc);

    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    int has_mi = GetMonitorInfoA(select_target_monitor(NULL), &mi) != 0;

    int has_env_fs = (getenv("FASTFIVE_WINDOWED") || getenv("FASTFIVE_FULLSCREEN") ||
                      getenv("FASTFIVE_W") || getenv("FASTFIVE_H")) ? 1 : 0;
    int start_fs = video_wants_fullscreen(has_env_fs ? res_wants_fullscreen() : -1);
    int req_w = res_width();
    int req_h = res_height();
    int has_env_wh = (getenv("FASTFIVE_W") && getenv("FASTFIVE_H")) ? 1 : 0;
    if (!start_fs) {
        video_get_startup_size(&req_w, &req_h, has_env_wh);
        res_set(req_w, req_h);
    } else if (has_mi) {
        req_w = (int)(mi.rcMonitor.right - mi.rcMonitor.left);
        req_h = (int)(mi.rcMonitor.bottom - mi.rcMonitor.top);
        res_set(req_w, req_h);
    }
    DWORD style = 0;
    int win_x = CW_USEDEFAULT, win_y = CW_USEDEFAULT, win_w = 0, win_h = 0;
    if (start_fs) {
        style = WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
        win_x = has_mi ? (int)mi.rcMonitor.left : 0;
        win_y = has_mi ? (int)mi.rcMonitor.top  : 0;
        win_w = req_w;
        win_h = req_h;
        g_fullscreen = 1;
        memset(&g_prev_wp, 0, sizeof(g_prev_wp));
    } else {
        style = WS_OVERLAPPEDWINDOW;
        RECT rc = { 0, 0, req_w, req_h };
        AdjustWindowRect(&rc, style, FALSE);
        win_w = (int)(rc.right - rc.left);
        win_h = (int)(rc.bottom - rc.top);
        if (has_mi) {
            int avail_w = (int)(mi.rcWork.right - mi.rcWork.left);
            int avail_h = (int)(mi.rcWork.bottom - mi.rcWork.top);
            win_x = (int)mi.rcWork.left + (avail_w > win_w ? (avail_w - win_w) / 2 : 0);
            win_y = (int)mi.rcWork.top  + (avail_h > win_h ? (avail_h - win_h) / 2 : 0);
        }
        g_fullscreen = 0;
    }

    int show_win = getenv("FASTFIVE_HEADLESS") ? 0 : 1;
    g_hwnd = CreateWindowA(
        "FastFiveWinClass",
        title ? title : "Fast Five: The Movie HD",
        style | (show_win ? WS_VISIBLE : 0),
        win_x, win_y, win_w, win_h,
        NULL, NULL, hi, NULL);
    if (!g_hwnd) {
        fprintf(stderr, "platform: CreateWindowA failed (err=%lu)\n", GetLastError());
        return 0;
    }

    RECT crect;
    if (GetClientRect(g_hwnd, &crect)) {
        int cw = (int)(crect.right - crect.left);
        int ch = (int)(crect.bottom - crect.top);
        if (cw >= 320 && ch >= 240) res_set(cw, ch);
    }
    g_hdc = GetDC(g_hwnd);

    g_dpy = p_eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) g_dpy = p_eglGetDisplay((EGLNativeDisplayType)g_hdc);
    EGLint maj = 0, min = 0;
    if (g_dpy == EGL_NO_DISPLAY || !p_eglInitialize(g_dpy, &maj, &min)) {
        fprintf(stderr, "platform: eglInitialize failed (0x%x)\n", (unsigned)p_eglGetError());
        return 0;
    }
    p_eglBindAPI(EGL_OPENGL_ES_API);

    static const EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_DEPTH_SIZE,      24,
        EGL_STENCIL_SIZE,    8,
        EGL_NONE
    };
    EGLint ncfg = 0;
    if (!p_eglChooseConfig(g_dpy, cfg_attrs, &g_cfg, 1, &ncfg) || ncfg < 1) {
        fprintf(stderr, "platform: eglChooseConfig failed (0x%x)\n", (unsigned)p_eglGetError());
        return 0;
    }
    g_surf = p_eglCreateWindowSurface(g_dpy, g_cfg, (EGLNativeWindowType)g_hwnd, NULL);
    static const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    g_ctx = p_eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, ctx_attrs);
    if (g_surf == EGL_NO_SURFACE || g_ctx == EGL_NO_CONTEXT ||
        !p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) {
        fprintf(stderr, "platform: EGL context/surface bind failed (0x%x)\n", (unsigned)p_eglGetError());
        return 0;
    }

    EGLint surf_w = res_width(), surf_h = res_height();
    p_eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &surf_w);
    p_eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &surf_h);
    if (surf_w >= 320 && surf_h >= 240 && (surf_w != res_width() || surf_h != res_height())) {
        res_set((int)surf_w, (int)surf_h);
    }

    int vsync = video_get_initial_vsync();
    p_eglSwapInterval(g_dpy, vsync);
    platform_set_accel(0.0f, 0.0f, 9.81f);

    fprintf(stderr, "platform: ANGLE EGL %d.%d ready (%dx%d, surf=%dx%d, fullscreen=%d, vsync=%d)\n",
            maj, min, res_width(), res_height(), (int)surf_w, (int)surf_h, g_fullscreen, vsync);
    return 1;
}

void platform_shutdown(void) {
    if (g_dpy != EGL_NO_DISPLAY) {
        p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_aux_ctx != EGL_NO_CONTEXT) p_eglDestroyContext(g_dpy, g_aux_ctx);
        if (g_aux_surf != EGL_NO_SURFACE) p_eglDestroySurface(g_dpy, g_aux_surf);
        if (g_ctx != EGL_NO_CONTEXT) p_eglDestroyContext(g_dpy, g_ctx);
        if (g_surf != EGL_NO_SURFACE) p_eglDestroySurface(g_dpy, g_surf);
        p_eglTerminate(g_dpy);
        g_dpy = EGL_NO_DISPLAY;
    }
    if (g_hwnd) {
        if (g_hdc) ReleaseDC(g_hwnd, g_hdc);
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
    }
    if (g_egl_mod) FreeLibrary(g_egl_mod);
    if (g_gles_mod) FreeLibrary(g_gles_mod);
    if (g_d3d_mod) FreeLibrary(g_d3d_mod);
}

void platform_request_quit(void) {
    g_quit = 1;
    if (g_hwnd) PostQuitMessage(0);
}

int platform_poll(void) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) g_quit = 1;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return !g_quit;
}

static int      g_screenshot_req = 0;
static uint32_t g_swap_count = 0;

uint32_t platform_swap_count(void) { return g_swap_count; }

void platform_screenshot_next(const char *path) {
    if (path && *path) {
        snprintf(g_screenshot_path, sizeof(g_screenshot_path), "%s", path);
        g_screenshot_req = 1;
    }
}

void platform_swap(void) {
    if (g_dpy != EGL_NO_DISPLAY && g_surf != EGL_NO_SURFACE) {
        pc_ui_render();
        if (g_screenshot_req && g_screenshot_path[0]) {
            gl_bridge_save_ppm(g_screenshot_path);
            g_screenshot_req = 0;
        }
        p_eglSwapBuffers(g_dpy, g_surf);
        gl_bridge_reset_letterbox();
        g_swap_count++;
    }
}

int platform_width(void)   { return res_width(); }
int platform_height(void)  { return res_height(); }
int platform_focused(void) { return g_focused; }
int platform_is_video_completed(void) { return g_video_completed; }
void platform_set_video_completed(int done) { g_video_completed = done ? 1 : 0; }

int platform_set_vsync(int interval) {
    if (g_dpy == EGL_NO_DISPLAY) return 0;
    return p_eglSwapInterval(g_dpy, interval) == EGL_TRUE;
}

int platform_set_context(int idx) {
    if (g_dpy == EGL_NO_DISPLAY || !g_cfg) return 0;
    if (idx < 0) return p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) == EGL_TRUE;
    if (idx == 0) return p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx) == EGL_TRUE;
    if (g_aux_ctx == EGL_NO_CONTEXT) {
        static const EGLint pb_attrs[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
        static const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
        g_aux_surf = p_eglCreatePbufferSurface(g_dpy, g_cfg, pb_attrs);
        g_aux_ctx = p_eglCreateContext(g_dpy, g_cfg, g_ctx, ctx_attrs);
    }
    if (g_aux_surf == EGL_NO_SURFACE || g_aux_ctx == EGL_NO_CONTEXT) return 0;
    return p_eglMakeCurrent(g_dpy, g_aux_surf, g_aux_surf, g_aux_ctx) == EGL_TRUE;
}

void platform_set_accel(float x, float y, float z) {
    g_accel[0] = x; g_accel[1] = y; g_accel[2] = z;
}

void platform_get_accel(float *x, float *y, float *z) {
    if (x) *x = g_accel[0];
    if (y) *y = g_accel[1];
    if (z) *z = g_accel[2];
}

int platform_gamepad_connected(void) { return controls_gamepad_connected(); }

void platform_set_callbacks(PlatformTouchFn touch_cb,
                            PlatformKeyFn key_cb,
                            PlatformResizeFn resize_cb,
                            PlatformFocusFn focus_cb) {
    g_touch_cb = touch_cb;
    g_key_cb = key_cb;
    g_resize_cb = resize_cb;
    g_focus_cb = focus_cb;
}

void *platform_gl_proc(const char *name) {
    if (!name) return NULL;
    void *p = g_gles_mod ? (void *)GetProcAddress(g_gles_mod, name) : NULL;
    if (!p && p_eglGetProcAddress) p = p_eglGetProcAddress(name);
    return p;
}
