/*
 * PC Controls, Universal XInput + DirectInput/HID (WinMM) Controller Backend
 * and Persistent Keybinding Configuration for Fast Five: The Movie HD.
 * Stored in build/userdata/controls.cfg (or userdata/controls.cfg).
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "controls.h"
#include "platform.h"

int pc_ui_is_open(void);

/* CarControl bitmasks observed at 0x35078c / 0x45436c */
#define FF_BTN_THROTTLE 0x0001u
#define FF_BTN_BRAKE    0x0002u
#define FF_BTN_LEFT     0x0004u
#define FF_BTN_RIGHT    0x0008u
#define FF_BTN_CAMERA   0x0040u
#define FF_BTN_PAUSE    0x0080u
#define FF_BTN_REWIND   0x0200u
#define FF_BTN_NITRO    0x0800u

/* Android keycodes used in Fast Five menus / back navigation */
#define AKEY_BACK       4
#define AKEY_DPAD_UP    19
#define AKEY_DPAD_DOWN  20
#define AKEY_DPAD_LEFT  21
#define AKEY_DPAD_RIGHT 22
#define AKEY_ENTER      66

/* ---------------- XInput dynamic loader (zero static DLL import) ---------- */
typedef struct {
    uint16_t wButtons;
    uint8_t  bLeftTrigger;
    uint8_t  bRightTrigger;
    int16_t  sThumbLX;
    int16_t  sThumbLY;
    int16_t  sThumbRX;
    int16_t  sThumbRY;
} XI_GAMEPAD;

typedef struct {
    DWORD      dwPacketNumber;
    XI_GAMEPAD Gamepad;
} XI_STATE;

typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD, XI_STATE *);
static PFN_XInputGetState p_XInputGetState = NULL;
static int g_xi_probed = 0;

/* Track VID/PID pairs of "IG_" XInput RawInput devices to filter WinMM duplicates. */
#define MAX_IG_IDS 32
typedef struct { uint16_t vid, pid; } VidPid;
static VidPid g_ig_ids[MAX_IG_IDS];
static int    g_ig_count = 0;
static DWORD  g_last_dev_scan_ms = 0;
static int    g_preferred_joy_id = -1;

enum {
    XI_AXIS_LX = 0,
    XI_AXIS_LY = 1,
    XI_AXIS_RX = 2,
    XI_AXIS_RY = 3,
    XI_AXIS_LT = 4,
    XI_AXIS_RT = 5
};

typedef struct {
    int       xi_ok;
    int       xi_slot;
    XI_GAMEPAD xi;

    int       joy_ok;
    UINT      joy_id;
    JOYINFOEX joy;
    JOYCAPSA  joy_caps;
    char      joy_label[48];
} PadSnapshot;

/* ---------------- Persistent control settings & bindings ---------------- */
static PcBinding g_binds[PC_ACT_COUNT];
static int       g_scheme = PC_SCHEME_PC;
static int       g_auto_accel = 0;
static int       g_sensitivity = 60;
static int       g_deadzone_pct = 15;
static int       g_init_done = 0;

/* Runtime input state */
static uint8_t   g_vk_down[256];
static uint8_t   g_vk_pulsed[256];
static uint32_t  g_prev_mask = 0u;
static float     g_steer_linear = 0.0f;
static float     g_steer_smooth = 0.0f;
static LARGE_INTEGER g_qpc_freq;
static LARGE_INTEGER g_qpc_last;
static int       g_qpc_init = 0;
static float     g_throttle_val = 0.0f;
static float     g_brake_val = 0.0f;
static uint8_t   g_prev_cam = 0;
static uint8_t   g_prev_rewind = 0;
static uint8_t   g_prev_pause = 0;
static int       g_pad_connected = 0;
static int       g_joy_active_cached = 0;
static uint8_t   g_menu_pad_nav_down[7];
static int       g_prev_ui_nav = 0;

/* Interactive capture state */
static int       g_capturing = -1;
static int       g_capture_slot = 0; /* 0 = any, 1 = kb only, 2 = pad only */
static DWORD     g_capture_arm_ms = 0;
static uint8_t   g_capture_kb_wait_release[256];
static uint16_t  g_capture_xi_wait_btns = 0;
static DWORD     g_capture_joy_wait_btns = 0;
static float     g_capture_joy_rest_axes[6];
static uint8_t   g_capture_joy_have_rest = 0;
static volatile int g_ui_dirty = 0;

static const char *const k_act_cfg_names[PC_ACT_COUNT] = {
    "throttle", "brake", "steer_left", "steer_right",
    "nitro", "camera", "rewind", "pause"
};

static const char *const k_act_ui_names[PC_ACT_COUNT] = {
    "THROTTLE", "BRAKE / REV", "STEER LEFT", "STEER RIGHT",
    "NITRO", "CAMERA", "REWIND", "PAUSE / BACK"
};

static const char *cfg_path(void) {
    struct stat st;
    if (stat("build/guest.bin", &st) == 0 || stat("build/userdata", &st) == 0) {
        return "build/userdata/controls.cfg";
    }
    return "userdata/controls.cfg";
}

void controls_reset_defaults(void) {
    memset(g_binds, 0, sizeof(g_binds));
    g_binds[PC_ACT_THROTTLE]    = (PcBinding){ 'W',       VK_UP,     { PAD_KIND_XI_AXIS, XI_AXIS_RT,  +1, 1, 0x0000u } };
    g_binds[PC_ACT_BRAKE]       = (PcBinding){ 'S',       VK_DOWN,   { PAD_KIND_XI_AXIS, XI_AXIS_LT,  +1, 1, 0x0000u } };
    g_binds[PC_ACT_STEER_LEFT]  = (PcBinding){ 'A',       VK_LEFT,   { PAD_KIND_XI_AXIS, XI_AXIS_LX,  -1, 1, 0x0000u } };
    g_binds[PC_ACT_STEER_RIGHT] = (PcBinding){ 'D',       VK_RIGHT,  { PAD_KIND_XI_AXIS, XI_AXIS_LX,  +1, 1, 0x0000u } };
    g_binds[PC_ACT_NITRO]       = (PcBinding){ VK_SPACE,  VK_LSHIFT, { PAD_KIND_XI_BTN,  12,           0, 1, 0x1000u } }; /* A */
    g_binds[PC_ACT_CAMERA]      = (PcBinding){ 'C',       0,         { PAD_KIND_XI_BTN,  15,           0, 1, 0x8000u } }; /* Y */
    g_binds[PC_ACT_REWIND]      = (PcBinding){ 'R',       0,         { PAD_KIND_XI_BTN,  14,           0, 1, 0x4000u } }; /* X */
    g_binds[PC_ACT_PAUSE]       = (PcBinding){ VK_ESCAPE, 'P',       { PAD_KIND_XI_BTN,   4,           0, 1, 0x0010u } }; /* START */
    g_scheme = PC_SCHEME_PC;
    g_auto_accel = 0;
    g_sensitivity = 60;
    g_deadzone_pct = 15;
    g_ui_dirty = 1;
}

static const char *pad_kind_name(uint8_t kind) {
    switch (kind) {
    case PAD_KIND_XI_BTN:   return "XI_BTN";
    case PAD_KIND_XI_AXIS:  return "XI_AXIS";
    case PAD_KIND_JOY_BTN:  return "JOY_BTN";
    case PAD_KIND_JOY_POV:  return "JOY_POV";
    case PAD_KIND_JOY_AXIS: return "JOY_AXIS";
    default:                return "NONE";
    }
}

static uint8_t parse_pad_kind(const char *s) {
    if (strcmp(s, "XI_BTN") == 0)   return PAD_KIND_XI_BTN;
    if (strcmp(s, "XI_AXIS") == 0)  return PAD_KIND_XI_AXIS;
    if (strcmp(s, "JOY_BTN") == 0)  return PAD_KIND_JOY_BTN;
    if (strcmp(s, "JOY_POV") == 0)  return PAD_KIND_JOY_POV;
    if (strcmp(s, "JOY_AXIS") == 0) return PAD_KIND_JOY_AXIS;
    return PAD_KIND_NONE;
}

void controls_save(void) {
    FILE *f = fopen(cfg_path(), "w");
    if (!f) return;
    fprintf(f, "# Fast Five PC Controls & Controller Configuration\n");
    fprintf(f, "scheme=%d\n", g_scheme);
    fprintf(f, "auto_accel=%d\n", g_auto_accel ? 1 : 0);
    fprintf(f, "sensitivity=%d\n", g_sensitivity);
    fprintf(f, "deadzone=%d\n", g_deadzone_pct);
    for (int i = 0; i < PC_ACT_COUNT; i++) {
        const PcBinding *b = &g_binds[i];
        fprintf(f, "bind_%s=%u,%u,%s,%u,%d,%u,%u\n",
                k_act_cfg_names[i],
                (unsigned)b->vk,
                (unsigned)b->alt_vk,
                pad_kind_name(b->pad.kind),
                (unsigned)b->pad.index,
                (int)b->pad.dir,
                (unsigned)b->pad.param,
                (unsigned)b->pad.is_auto);
    }
    fclose(f);
}

void controls_load(void) {
    controls_reset_defaults();
    FILE *f = fopen(cfg_path(), "r");
    if (!f) {
        controls_save();
        return;
    }
    char line[256];
    int saw_new_format = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;

        int iv = 0;
        if (sscanf(line, "scheme=%d", &iv) == 1) {
            saw_new_format = 1;
            g_scheme = (iv == PC_SCHEME_LEGACY) ? PC_SCHEME_LEGACY : PC_SCHEME_PC;
            continue;
        }
        if (sscanf(line, "auto_accel=%d", &iv) == 1) {
            saw_new_format = 1;
            g_auto_accel = iv ? 1 : 0;
            continue;
        }
        if (sscanf(line, "sensitivity=%d", &iv) == 1) {
            saw_new_format = 1;
            if (iv < 10) iv = 10;
            if (iv > 100) iv = 100;
            g_sensitivity = iv;
            continue;
        }
        if (sscanf(line, "deadzone=%d", &iv) == 1) {
            saw_new_format = 1;
            if (iv < 5) iv = 5;
            if (iv > 40) iv = 40;
            g_deadzone_pct = iv;
            continue;
        }
        if (strncmp(line, "bind_", 5) == 0) {
            char *eq = strchr(line + 5, '=');
            if (!eq) continue;
            *eq = '\0';
            const char *name = line + 5;
            const char *vals = eq + 1;
            int idx = -1;
            for (int i = 0; i < PC_ACT_COUNT; i++) {
                if (strcmp(name, k_act_cfg_names[i]) == 0) { idx = i; break; }
            }
            if (idx < 0) continue;

            unsigned vk = 0, alt_vk = 0, p_idx = 0, p_param = 0, p_auto = 0;
            int p_dir = 0;
            char kind_s[32] = {0};
            if (sscanf(vals, "%u,%u,%31[^,],%u,%d,%u,%u",
                       &vk, &alt_vk, kind_s, &p_idx, &p_dir, &p_param, &p_auto) >= 6) {
                saw_new_format = 1;
                g_binds[idx].vk = (uint16_t)vk;
                g_binds[idx].alt_vk = (uint16_t)alt_vk;
                g_binds[idx].pad.kind = parse_pad_kind(kind_s);
                g_binds[idx].pad.index = (uint8_t)p_idx;
                g_binds[idx].pad.dir = (int8_t)p_dir;
                g_binds[idx].pad.param = (uint16_t)p_param;
                g_binds[idx].pad.is_auto = (uint8_t)(p_auto ? 1 : 0);
            }
        }
    }
    fclose(f);
    if (!saw_new_format) {
        controls_reset_defaults();
        controls_save();
    }
    g_ui_dirty = 1;
}

/* ---------------- Device enumeration (XInput + Non-XInput WinMM) --------- */
static void probe_xinput(void) {
    if (g_xi_probed) return;
    g_xi_probed = 1;
    static const char *const dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (int i = 0; i < 3; i++) {
        HMODULE h = LoadLibraryA(dlls[i]);
        if (h) {
            p_XInputGetState = (PFN_XInputGetState)(void *)GetProcAddress(h, "XInputGetState");
            if (p_XInputGetState) break;
        }
    }
}

static int parse_hex4(const char *s, uint16_t *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = (uint16_t)v;
    return 1;
}

static void refresh_xinput_raw_ids(void) {
    DWORD now = GetTickCount();
    if (g_last_dev_scan_ms != 0 && (now - g_last_dev_scan_ms) < 2000u) return;
    g_last_dev_scan_ms = now;
    g_ig_count = 0;

    UINT n = 0;
    if (GetRawInputDeviceList(NULL, &n, sizeof(RAWINPUTDEVICELIST)) != 0 || n == 0) return;
    if (n > 128) n = 128;
    RAWINPUTDEVICELIST list[128];
    if (GetRawInputDeviceList(list, &n, sizeof(RAWINPUTDEVICELIST)) == (UINT)-1) return;

    for (UINT i = 0; i < n && g_ig_count < MAX_IG_IDS; i++) {
        if (list[i].dwType != RIM_TYPEHID) continue;
        char name[256];
        UINT sz = sizeof(name);
        if (GetRawInputDeviceInfoA(list[i].hDevice, RIDI_DEVICENAME, name, &sz) == (UINT)-1) continue;
        name[sizeof(name) - 1] = '\0';
        if (!strstr(name, "IG_") && !strstr(name, "ig_")) continue;
        const char *vp = strstr(name, "VID_");
        if (!vp) vp = strstr(name, "vid_");
        const char *pp = strstr(name, "PID_");
        if (!pp) pp = strstr(name, "pid_");
        uint16_t vid = 0, pid = 0;
        if (vp && pp && parse_hex4(vp + 4, &vid) && parse_hex4(pp + 4, &pid)) {
            g_ig_ids[g_ig_count].vid = vid;
            g_ig_ids[g_ig_count].pid = pid;
            g_ig_count++;
        }
    }
}

static int is_xinput_vid_pid(uint16_t vid, uint16_t pid) {
    for (int i = 0; i < g_ig_count; i++) {
        if (g_ig_ids[i].vid == vid && g_ig_ids[i].pid == pid) return 1;
    }
    return 0;
}

static void identify_joy_label(const JOYCAPSA *caps, char *out, int cap) {
    uint16_t vid = caps->wMid, pid = caps->wPid;
    if (vid == 0x054Cu) {
        if (pid == 0x0CE6u || pid == 0x0DF2u) { snprintf(out, (size_t)cap, "DUALSENSE"); return; }
        if (pid == 0x05C4u || pid == 0x09CCu || pid == 0x0BA0u) { snprintf(out, (size_t)cap, "DUALSHOCK 4"); return; }
        snprintf(out, (size_t)cap, "PLAYSTATION PAD");
        return;
    }
    if (vid == 0x057Eu && pid == 0x2009u) { snprintf(out, (size_t)cap, "SWITCH PRO"); return; }
    if (vid == 0x046Du) { snprintf(out, (size_t)cap, "LOGITECH PAD"); return; }
    if (vid == 0x2DC8u) { snprintf(out, (size_t)cap, "8BITDO PAD"); return; }
    if (caps->szPname[0] && strncmp(caps->szPname, "Microsoft PC-joystick", 21) != 0) {
        snprintf(out, (size_t)cap, "%.22s", caps->szPname);
        for (int i = 0; out[i]; i++) out[i] = (char)toupper((unsigned char)out[i]);
        return;
    }
    snprintf(out, (size_t)cap, "USB PAD %04X:%04X", (unsigned)vid, (unsigned)pid);
}

static float joy_axis_raw_u(const JOYINFOEX *j, int idx) {
    switch (idx) {
    case 0: return (float)j->dwXpos;
    case 1: return (float)j->dwYpos;
    case 2: return (float)j->dwZpos;
    case 3: return (float)j->dwRpos;
    case 4: return (float)j->dwUpos;
    case 5: return (float)j->dwVpos;
    default: return 32768.0f;
    }
}

static void joy_axis_bounds(const JOYCAPSA *c, int idx, float *omin, float *omax) {
    UINT mn = 0, mx = 65535;
    switch (idx) {
    case 0: mn = c->wXmin; mx = c->wXmax; break;
    case 1: mn = c->wYmin; mx = c->wYmax; break;
    case 2: mn = c->wZmin; mx = c->wZmax; break;
    case 3: mn = c->wRmin; mx = c->wRmax; break;
    case 4: mn = c->wUmin; mx = c->wUmax; break;
    case 5: mn = c->wVmin; mx = c->wVmax; break;
    default: break;
    }
    if (mx <= mn) { mn = 0; mx = 65535; }
    *omin = (float)mn;
    *omax = (float)mx;
}

static float joy_axis_norm65k(const JOYINFOEX *j, const JOYCAPSA *c, int idx) {
    float amin = 0.0f, amax = 65535.0f;
    joy_axis_bounds(c, idx, &amin, &amax);
    float raw = joy_axis_raw_u(j, idx);
    float v = ((raw - amin) / (amax - amin)) * 65535.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 65535.0f) v = 65535.0f;
    return v;
}

static int joy_axis_available(const JOYCAPSA *c, int idx) {
    if (idx <= 1) return 1;
    if (idx == 2) return (c->wCaps & JOYCAPS_HASZ) != 0;
    if (idx == 3) return (c->wCaps & JOYCAPS_HASR) != 0;
    if (idx == 4) return (c->wCaps & JOYCAPS_HASU) != 0;
    if (idx == 5) return (c->wCaps & JOYCAPS_HASV) != 0;
    return 0;
}

static int joy_has_activity(const JOYINFOEX *j, const JOYCAPSA *c) {
    if (j->dwButtons != 0u) return 1;
    if (j->dwPOV != 0xFFFFu && j->dwPOV != 65535u) return 1;
    for (int a = 0; a < 2; a++) {
        float v = joy_axis_norm65k(j, c, a);
        if (fabsf(v - 32767.5f) > 9000.0f) return 1;
    }
    return 0;
}

static void sample_pad(PadSnapshot *snap) {
    memset(snap, 0, sizeof(*snap));
    probe_xinput();
    refresh_xinput_raw_ids();

    if (p_XInputGetState) {
        int fallback_xi = -1;
        for (int i = 0; i < 4; i++) {
            XI_STATE st;
            if (p_XInputGetState((DWORD)i, &st) == 0) {
                if (fallback_xi < 0) {
                    fallback_xi = i;
                    snap->xi_ok = 1;
                    snap->xi_slot = i;
                    snap->xi = st.Gamepad;
                }
                int active = (st.Gamepad.wButtons != 0u ||
                              st.Gamepad.bLeftTrigger > 32 || st.Gamepad.bRightTrigger > 32 ||
                              abs(st.Gamepad.sThumbLX) > 7000 || abs(st.Gamepad.sThumbLY) > 7000);
                if (active) {
                    snap->xi_ok = 1;
                    snap->xi_slot = i;
                    snap->xi = st.Gamepad;
                    break;
                }
            }
        }
    }

    UINT njoy = joyGetNumDevs();
    if (njoy > 16) njoy = 16;
    int first_ok = -1;
    JOYINFOEX first_jie;
    JOYCAPSA first_caps;
    int active_ok = -1;
    JOYINFOEX active_jie;
    JOYCAPSA active_caps;
    int pref_ok = 0;
    JOYINFOEX pref_jie;
    JOYCAPSA pref_caps;
    memset(&first_jie, 0, sizeof(first_jie));
    memset(&first_caps, 0, sizeof(first_caps));
    memset(&active_jie, 0, sizeof(active_jie));
    memset(&active_caps, 0, sizeof(active_caps));
    memset(&pref_jie, 0, sizeof(pref_jie));
    memset(&pref_caps, 0, sizeof(pref_caps));

    for (UINT j = 0; j < njoy; j++) {
        JOYCAPSA caps;
        if (joyGetDevCapsA(j, &caps, sizeof(caps)) != JOYERR_NOERROR) continue;
        if (snap->xi_ok && is_xinput_vid_pid(caps.wMid, caps.wPid)) continue;
        JOYINFOEX jie;
        memset(&jie, 0, sizeof(jie));
        jie.dwSize = sizeof(jie);
        jie.dwFlags = JOY_RETURNALL;
        if (joyGetPosEx(j, &jie) == JOYERR_NOERROR) {
            if (first_ok < 0) {
                first_ok = (int)j;
                first_jie = jie;
                first_caps = caps;
            }
            if ((int)j == g_preferred_joy_id) {
                pref_ok = 1;
                pref_jie = jie;
                pref_caps = caps;
            }
            if (active_ok < 0 && joy_has_activity(&jie, &caps)) {
                active_ok = (int)j;
                active_jie = jie;
                active_caps = caps;
            }
        }
    }

    if (active_ok >= 0) {
        g_preferred_joy_id = active_ok;
        snap->joy_ok = 1;
        snap->joy_id = (UINT)active_ok;
        snap->joy = active_jie;
        snap->joy_caps = active_caps;
    } else if (pref_ok) {
        snap->joy_ok = 1;
        snap->joy_id = (UINT)g_preferred_joy_id;
        snap->joy = pref_jie;
        snap->joy_caps = pref_caps;
    } else if (first_ok >= 0) {
        snap->joy_ok = 1;
        snap->joy_id = (UINT)first_ok;
        snap->joy = first_jie;
        snap->joy_caps = first_caps;
    }
    if (snap->joy_ok) {
        identify_joy_label(&snap->joy_caps, snap->joy_label, (int)sizeof(snap->joy_label));
    }
    g_pad_connected = (snap->xi_ok || snap->joy_ok) ? 1 : 0;
    g_joy_active_cached = (!snap->xi_ok && snap->joy_ok) ? 1 : 0;
}

void controls_init(void) {
    if (g_init_done) return;
    g_init_done = 1;
    probe_xinput();
    controls_load();
    PadSnapshot snap;
    sample_pad(&snap);
}

int  controls_get_scheme(void) { return g_scheme; }
void controls_set_scheme(int scheme) {
    g_scheme = (scheme == PC_SCHEME_LEGACY) ? PC_SCHEME_LEGACY : PC_SCHEME_PC;
    controls_save();
    g_ui_dirty = 1;
}
void controls_cycle_scheme(void) {
    controls_set_scheme((g_scheme == PC_SCHEME_PC) ? PC_SCHEME_LEGACY : PC_SCHEME_PC);
}
int  controls_get_auto_accel(void) { return g_auto_accel; }
void controls_set_auto_accel(int on) { g_auto_accel = on ? 1 : 0; controls_save(); g_ui_dirty = 1; }
int  controls_get_sensitivity(void) { return g_sensitivity; }
void controls_set_sensitivity(int s) { g_sensitivity = s < 10 ? 10 : (s > 100 ? 100 : s); controls_save(); g_ui_dirty = 1; }
int  controls_get_deadzone(void) { return g_deadzone_pct; }
void controls_set_deadzone(int p) { g_deadzone_pct = p < 5 ? 5 : (p > 40 ? 40 : p); controls_save(); g_ui_dirty = 1; }
void controls_cycle_deadzone(void) {
    int nxt = g_deadzone_pct + 5;
    if (nxt > 40) nxt = 5;
    controls_set_deadzone(nxt);
}

const char *controls_action_name(PcAction act) {
    return (act >= 0 && act < PC_ACT_COUNT) ? k_act_ui_names[act] : "?";
}

const PcBinding *controls_get_binding(PcAction act) {
    if (act < 0 || act >= PC_ACT_COUNT) return NULL;
    return &g_binds[act];
}

/* ---------------- Label Formatting ---------------- */
void controls_format_vk(uint16_t vk, char *buf, int cap) {
    if (!vk) { snprintf(buf, (size_t)cap, "---"); return; }
    if (vk >= 'A' && vk <= 'Z') { snprintf(buf, (size_t)cap, "%c", (char)vk); return; }
    if (vk >= '0' && vk <= '9') { snprintf(buf, (size_t)cap, "%c", (char)vk); return; }
    switch (vk) {
    case VK_UP:       snprintf(buf, (size_t)cap, "UP"); return;
    case VK_DOWN:     snprintf(buf, (size_t)cap, "DOWN"); return;
    case VK_LEFT:     snprintf(buf, (size_t)cap, "LEFT"); return;
    case VK_RIGHT:    snprintf(buf, (size_t)cap, "RIGHT"); return;
    case VK_SPACE:    snprintf(buf, (size_t)cap, "SPACE"); return;
    case VK_RETURN:   snprintf(buf, (size_t)cap, "ENTER"); return;
    case VK_ESCAPE:   snprintf(buf, (size_t)cap, "ESC"); return;
    case VK_SHIFT:
    case VK_LSHIFT:   snprintf(buf, (size_t)cap, "SHIFT"); return;
    case VK_RSHIFT:   snprintf(buf, (size_t)cap, "RSHIFT"); return;
    case VK_CONTROL:
    case VK_LCONTROL: snprintf(buf, (size_t)cap, "CTRL"); return;
    case VK_RCONTROL: snprintf(buf, (size_t)cap, "RCTRL"); return;
    case VK_MENU:
    case VK_LMENU:    snprintf(buf, (size_t)cap, "ALT"); return;
    case VK_RMENU:    snprintf(buf, (size_t)cap, "RALT"); return;
    case VK_TAB:      snprintf(buf, (size_t)cap, "TAB"); return;
    case VK_BACK:     snprintf(buf, (size_t)cap, "BKSP"); return;
    case VK_CAPITAL:  snprintf(buf, (size_t)cap, "CAPS"); return;
    case VK_INSERT:   snprintf(buf, (size_t)cap, "INS"); return;
    case VK_DELETE:   snprintf(buf, (size_t)cap, "DEL"); return;
    default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        snprintf(buf, (size_t)cap, "F%u", (unsigned)(vk - VK_F1 + 1));
        return;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        snprintf(buf, (size_t)cap, "NUM%u", (unsigned)(vk - VK_NUMPAD0));
        return;
    }
    UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    char kn[32] = {0};
    if (sc && GetKeyNameTextA((LONG)(sc << 16), kn, sizeof(kn)) > 0) {
        for (int i = 0; kn[i]; i++) kn[i] = (char)toupper((unsigned char)kn[i]);
        snprintf(buf, (size_t)cap, "%.8s", kn);
        return;
    }
    snprintf(buf, (size_t)cap, "KEY%u", (unsigned)vk);
}

void controls_format_kb_label(PcAction act, char *buf, int cap) {
    if (act < 0 || act >= PC_ACT_COUNT) { if (cap > 0) buf[0] = '\0'; return; }
    char a[24], b[24];
    controls_format_vk(g_binds[act].vk, a, sizeof(a));
    if (g_binds[act].alt_vk && g_binds[act].alt_vk != g_binds[act].vk) {
        controls_format_vk(g_binds[act].alt_vk, b, sizeof(b));
        snprintf(buf, (size_t)cap, "%s / %s", a, b);
    } else {
        snprintf(buf, (size_t)cap, "%s", a);
    }
}

static const char *xi_btn_name(uint16_t mask) {
    switch (mask) {
    case 0x0001u: return "DP-U";
    case 0x0002u: return "DP-D";
    case 0x0004u: return "DP-L";
    case 0x0008u: return "DP-R";
    case 0x0010u: return "START";
    case 0x0020u: return "BACK";
    case 0x0040u: return "LS";
    case 0x0080u: return "RS";
    case 0x0100u: return "LB";
    case 0x0200u: return "RB";
    case 0x1000u: return "A";
    case 0x2000u: return "B";
    case 0x4000u: return "X";
    case 0x8000u: return "Y";
    default:      return "BTN";
    }
}

static const char *xi_axis_name(uint8_t ax, int8_t dir) {
    switch (ax) {
    case XI_AXIS_LX: return (dir < 0) ? "LS L" : "LS R";
    case XI_AXIS_LY: return (dir > 0) ? "LS U" : "LS D";
    case XI_AXIS_RX: return (dir < 0) ? "RS L" : "RS R";
    case XI_AXIS_RY: return (dir > 0) ? "RS U" : "RS D";
    case XI_AXIS_LT: return "LT";
    case XI_AXIS_RT: return "RT";
    default:         return "AXIS";
    }
}

void controls_format_pad(const PadBind *b, int joy_active, char *buf, int cap) {
    if (!b || b->kind == PAD_KIND_NONE) {
        snprintf(buf, (size_t)cap, "---");
        return;
    }
    if (joy_active && b->is_auto) {
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_RT) { snprintf(buf, (size_t)cap, "R2/B2"); return; }
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_LT) { snprintf(buf, (size_t)cap, "L2/B1"); return; }
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_LX) { snprintf(buf, (size_t)cap, b->dir < 0 ? "STK L" : "STK R"); return; }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x1000u)     { snprintf(buf, (size_t)cap, "B3/R1"); return; }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x8000u)     { snprintf(buf, (size_t)cap, "B4/L1"); return; }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x4000u)     { snprintf(buf, (size_t)cap, "B1/SQ"); return; }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x0010u)     { snprintf(buf, (size_t)cap, "START"); return; }
    }
    switch (b->kind) {
    case PAD_KIND_XI_BTN:
        snprintf(buf, (size_t)cap, "%s", xi_btn_name(b->param));
        break;
    case PAD_KIND_XI_AXIS:
        snprintf(buf, (size_t)cap, "%s", xi_axis_name(b->index, b->dir));
        break;
    case PAD_KIND_JOY_BTN:
        snprintf(buf, (size_t)cap, "BTN %u", (unsigned)(b->index + 1u));
        break;
    case PAD_KIND_JOY_POV: {
        static const char *const dn[] = { "POV U", "POV R", "POV D", "POV L" };
        snprintf(buf, (size_t)cap, "%s", dn[b->index & 3u]);
        break;
    }
    case PAD_KIND_JOY_AXIS: {
        static const char *const an[] = { "AX", "AY", "AZ", "AR", "AU", "AV" };
        const char *nm = (b->index < 6u) ? an[b->index] : "AX";
        snprintf(buf, (size_t)cap, "%s%s", nm, b->dir < 0 ? "-" : "+");
        break;
    }
    default:
        snprintf(buf, (size_t)cap, "---");
        break;
    }
}

void controls_format_pad_label(PcAction act, char *buf, int cap) {
    if (act < 0 || act >= PC_ACT_COUNT) { if (cap > 0) buf[0] = '\0'; return; }
    controls_format_pad(&g_binds[act].pad, g_joy_active_cached, buf, cap);
}

void controls_format_button_label(PcAction act, char *buf, int cap) {
    char kbuf[32], pbuf[32];
    if (act < 0 || act >= PC_ACT_COUNT) { if (cap > 0) buf[0] = '\0'; return; }
    controls_format_kb_label(act, kbuf, sizeof(kbuf));
    controls_format_pad_label(act, pbuf, sizeof(pbuf));
    snprintf(buf, (size_t)cap, "%s: %s / %s", controls_action_name(act), kbuf, pbuf);
}

void controls_format_device_status(char *buf, int cap) {
    PadSnapshot snap;
    sample_pad(&snap);
    if (snap.xi_ok && snap.joy_ok) {
        snprintf(buf, (size_t)cap, "XINPUT#%d + %.12s", snap.xi_slot + 1, snap.joy_label);
    } else if (snap.xi_ok) {
        snprintf(buf, (size_t)cap, "XBOX / XINPUT #%d", snap.xi_slot + 1);
    } else if (snap.joy_ok) {
        snprintf(buf, (size_t)cap, "%.22s", snap.joy_label);
    } else {
        snprintf(buf, (size_t)cap, "KEYBOARD ONLY");
    }
}

int controls_gamepad_connected(void) {
    PadSnapshot snap;
    sample_pad(&snap);
    return (snap.xi_ok || snap.joy_ok) ? 1 : 0;
}

int controls_using_joy(void) { return g_joy_active_cached; }
int controls_is_typing_mode(void) { return 0; }
float controls_get_steer_axis(void) { return g_steer_smooth; }
float controls_get_throttle_axis(void) { return g_throttle_val; }
float controls_get_brake_axis(void) { return g_brake_val; }

/* ---------------- Analog & Digital Evaluation ---------------- */
static float xi_axis_value(const XI_GAMEPAD *x, uint8_t ax, int8_t dir, float dz) {
    if (ax == XI_AXIS_LT || ax == XI_AXIS_RT) {
        float v = (float)(ax == XI_AXIS_LT ? x->bLeftTrigger : x->bRightTrigger) / 255.0f;
        float t = dz * 0.5f;
        if (t < 0.12f) t = 0.12f;
        return (v > t) ? ((v - t) / (1.0f - t)) : 0.0f;
    }
    int raw = 0;
    switch (ax) {
    case XI_AXIS_LX: raw = x->sThumbLX; break;
    case XI_AXIS_LY: raw = x->sThumbLY; break;
    case XI_AXIS_RX: raw = x->sThumbRX; break;
    case XI_AXIS_RY: raw = x->sThumbRY; break;
    default: break;
    }
    float norm = (float)raw / 32767.0f;
    if (norm < -1.0f) norm = -1.0f;
    if (norm >  1.0f) norm =  1.0f;
    float signed_v = (dir < 0) ? -norm : norm;
    if (signed_v <= dz) return 0.0f;
    return (signed_v - dz) / (1.0f - dz);
}

static float joy_bind_value(const PadSnapshot *snap, const PadBind *b, float dz) {
    if (!snap->joy_ok || !b) return 0.0f;
    if (b->is_auto) {
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_LX) {
            float n65 = joy_axis_norm65k(&snap->joy, &snap->joy_caps, 0);
            float norm = (n65 - 32767.5f) / 32767.5f;
            float s = (b->dir < 0) ? -norm : norm;
            if (s > dz) return (s - dz) / (1.0f - dz);
            if (snap->joy.dwPOV != 0xFFFFu && snap->joy.dwPOV != 65535u) {
                DWORD p = snap->joy.dwPOV;
                if (b->dir < 0 && (p >= 22500u && p <= 31500u)) return 1.0f;
                if (b->dir > 0 && (p >= 4500u && p <= 13500u)) return 1.0f;
            }
            return 0.0f;
        }
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_RT) {
            return (snap->joy.dwButtons & ((1u << 1) | (1u << 7))) ? 1.0f : 0.0f;
        }
        if (b->kind == PAD_KIND_XI_AXIS && b->index == XI_AXIS_LT) {
            return (snap->joy.dwButtons & ((1u << 0) | (1u << 6))) ? 1.0f : 0.0f;
        }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x1000u) {
            return (snap->joy.dwButtons & ((1u << 2) | (1u << 5))) ? 1.0f : 0.0f;
        }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x8000u) {
            return (snap->joy.dwButtons & ((1u << 3) | (1u << 4))) ? 1.0f : 0.0f;
        }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x4000u) {
            return (snap->joy.dwButtons & (1u << 0)) ? 1.0f : 0.0f;
        }
        if (b->kind == PAD_KIND_XI_BTN && b->param == 0x0010u) {
            return (snap->joy.dwButtons & ((1u << 9) | (1u << 8))) ? 1.0f : 0.0f;
        }
        return 0.0f;
    }

    switch (b->kind) {
    case PAD_KIND_JOY_BTN:
        return (b->index < 32u && (snap->joy.dwButtons & (1u << b->index))) ? 1.0f : 0.0f;
    case PAD_KIND_JOY_POV: {
        DWORD pov = snap->joy.dwPOV;
        if (pov == 0xFFFFu || pov == 65535u) return 0.0f;
        switch (b->index & 3u) {
        case 0: return (pov <= 4500u || pov >= 31500u) ? 1.0f : 0.0f;
        case 1: return (pov >= 4500u && pov <= 13500u) ? 1.0f : 0.0f;
        case 2: return (pov >= 13500u && pov <= 22500u) ? 1.0f : 0.0f;
        case 3: return (pov >= 22500u && pov <= 31500u) ? 1.0f : 0.0f;
        default: return 0.0f;
        }
    }
    case PAD_KIND_JOY_AXIS: {
        float cur = joy_axis_norm65k(&snap->joy, &snap->joy_caps, b->index);
        float rest = (float)b->param;
        float span = (b->dir > 0) ? (65535.0f - rest) : rest;
        if (span < 16384.0f) span = 32768.0f;
        float delta = (b->dir > 0) ? (cur - rest) : (rest - cur);
        float norm = delta / span;
        if (norm <= dz) return 0.0f;
        if (norm > 1.0f) norm = 1.0f;
        return (norm - dz) / (1.0f - dz);
    }
    default:
        return 0.0f;
    }
}

static float pad_bind_value(const PadSnapshot *snap, const PadBind *b, float dz) {
    if (!b || b->kind == PAD_KIND_NONE) return 0.0f;
    if (snap->xi_ok) {
        if (b->kind == PAD_KIND_XI_BTN)  return (snap->xi.wButtons & b->param) ? 1.0f : 0.0f;
        if (b->kind == PAD_KIND_XI_AXIS) return xi_axis_value(&snap->xi, b->index, b->dir, dz);
    }
    return joy_bind_value(snap, b, dz);
}

static int key_active_or_pulsed(uint16_t vk) {
    if (!vk || vk >= 256u) return 0;
    return (g_vk_down[vk] || g_vk_pulsed[vk]) ? 1 : 0;
}

static float action_strength_parts(PcAction act, const PadSnapshot *snap, float dz, int *out_from_analog_axis) {
    const PcBinding *b = &g_binds[act];
    if (out_from_analog_axis) *out_from_analog_axis = 0;
    if (key_active_or_pulsed(b->vk) || key_active_or_pulsed(b->alt_vk)) {
        return 1.0f;
    }
    float pv = pad_bind_value(snap, &b->pad, dz);
    if (pv > 0.0f) {
        if (out_from_analog_axis && (b->pad.kind == PAD_KIND_XI_AXIS || b->pad.kind == PAD_KIND_JOY_AXIS)) {
            *out_from_analog_axis = 1;
        }
        return pv;
    }
    if (snap->xi_ok && b->pad.is_auto) {
        if (act == PC_ACT_STEER_LEFT  && (snap->xi.wButtons & 0x0004u)) return 1.0f;
        if (act == PC_ACT_STEER_RIGHT && (snap->xi.wButtons & 0x0008u)) return 1.0f;
    }
    return 0.0f;
}

/* ---------------- Interactive Key / Controller Capture ---------------- */
void controls_begin_capture_slot(PcAction act, int slot_mode) {
    if (act < 0 || act >= PC_ACT_COUNT) return;
    g_capturing = (int)act;
    g_capture_slot = slot_mode;
    g_capture_arm_ms = GetTickCount();
    memcpy(g_capture_kb_wait_release, g_vk_down, sizeof(g_capture_kb_wait_release));

    PadSnapshot snap;
    sample_pad(&snap);
    g_capture_xi_wait_btns = snap.xi_ok ? snap.xi.wButtons : 0u;
    g_capture_joy_wait_btns = snap.joy_ok ? snap.joy.dwButtons : 0u;
    g_capture_joy_have_rest = (uint8_t)(snap.joy_ok ? 1 : 0);
    if (snap.joy_ok) {
        for (int a = 0; a < 6; a++) {
            g_capture_joy_rest_axes[a] = joy_axis_norm65k(&snap.joy, &snap.joy_caps, a);
        }
    }
    g_ui_dirty = 1;
}

void controls_begin_capture(PcAction act) {
    controls_begin_capture_slot(act, 0);
}

void controls_cancel_capture(void) {
    if (g_capturing >= 0) {
        g_capturing = -1;
        g_capture_slot = 0;
        g_ui_dirty = 1;
    }
}

void controls_clear_bind(PcAction act, int slot) {
    if (act < 0 || act >= PC_ACT_COUNT) return;
    if (slot == 0) {
        g_binds[act].vk = 0;
        g_binds[act].alt_vk = 0;
    } else {
        memset(&g_binds[act].pad, 0, sizeof(g_binds[act].pad));
    }
    controls_save();
    g_ui_dirty = 1;
}

int controls_is_capturing(void)      { return g_capturing >= 0; }
int controls_capturing_action(void)  { return g_capturing; }
int controls_capturing_slot(void)    { return g_capture_slot; }
int controls_consume_ui_dirty(void)  { int d = g_ui_dirty; g_ui_dirty = 0; return d; }
void controls_mark_ui_dirty(void)    { g_ui_dirty = 1; }

static void commit_vk_capture(int act, uint16_t vk) {
    for (int i = 0; i < PC_ACT_COUNT; i++) {
        if (i != act && g_binds[i].alt_vk == vk) g_binds[i].alt_vk = 0;
    }
    g_binds[act].vk = vk;
    g_binds[act].alt_vk = 0;
    g_capturing = -1;
    g_capture_slot = 0;
    g_ui_dirty = 1;
    controls_save();
}

static void commit_pad_capture(int act, PadBind pb) {
    pb.is_auto = 0;
    g_binds[act].pad = pb;
    g_capturing = -1;
    g_capture_slot = 0;
    g_ui_dirty = 1;
    controls_save();
}

static int poll_pad_capture(const PadSnapshot *snap) {
    if (g_capturing < 0 || g_capture_slot == 1) return 0;
    if ((GetTickCount() - g_capture_arm_ms) < 200u) {
        if (snap->xi_ok) g_capture_xi_wait_btns = snap->xi.wButtons;
        if (snap->joy_ok) g_capture_joy_wait_btns = snap->joy.dwButtons;
        return 0;
    }

    if (snap->xi_ok) {
        g_capture_xi_wait_btns &= snap->xi.wButtons;
        uint16_t newly = (uint16_t)(snap->xi.wButtons & ~g_capture_xi_wait_btns);
        if (newly) {
            for (int bit = 0; bit < 16; bit++) {
                uint16_t m = (uint16_t)(1u << bit);
                if (newly & m) {
                    commit_pad_capture(g_capturing, (PadBind){ PAD_KIND_XI_BTN, (uint8_t)bit, 0, 0, m });
                    return 1;
                }
            }
        }
        if (snap->xi.bLeftTrigger  > 128) { commit_pad_capture(g_capturing, (PadBind){ PAD_KIND_XI_AXIS, XI_AXIS_LT, +1, 0, 0 }); return 1; }
        if (snap->xi.bRightTrigger > 128) { commit_pad_capture(g_capturing, (PadBind){ PAD_KIND_XI_AXIS, XI_AXIS_RT, +1, 0, 0 }); return 1; }
        struct { uint8_t ax; int16_t val; } xi_axes[4] = {
            { XI_AXIS_LX, snap->xi.sThumbLX },
            { XI_AXIS_LY, snap->xi.sThumbLY },
            { XI_AXIS_RX, snap->xi.sThumbRX },
            { XI_AXIS_RY, snap->xi.sThumbRY }
        };
        for (int i = 0; i < 4; i++) {
            if (abs(xi_axes[i].val) > 19000) {
                commit_pad_capture(g_capturing, (PadBind){
                    PAD_KIND_XI_AXIS, xi_axes[i].ax, (int8_t)(xi_axes[i].val > 0 ? +1 : -1), 0, 0
                });
                return 1;
            }
        }
    }

    if (snap->joy_ok) {
        g_capture_joy_wait_btns &= snap->joy.dwButtons;
        DWORD newly = snap->joy.dwButtons & ~g_capture_joy_wait_btns;
        if (newly) {
            for (int bit = 0; bit < 32; bit++) {
                if (newly & (1u << bit)) {
                    commit_pad_capture(g_capturing, (PadBind){ PAD_KIND_JOY_BTN, (uint8_t)bit, 0, 0, 0 });
                    return 1;
                }
            }
        }
        if (snap->joy.dwPOV != 0xFFFFu && snap->joy.dwPOV != 65535u) {
            DWORD p = snap->joy.dwPOV;
            int dir = -1;
            if (p <= 4500u || p >= 31500u) dir = 0;
            else if (p >= 4500u && p <= 13500u) dir = 1;
            else if (p >= 13500u && p <= 22500u) dir = 2;
            else if (p >= 22500u && p <= 31500u) dir = 3;
            if (dir >= 0) {
                commit_pad_capture(g_capturing, (PadBind){ PAD_KIND_JOY_POV, (uint8_t)dir, 0, 0, 0 });
                return 1;
            }
        }
        if (!g_capture_joy_have_rest) {
            g_capture_joy_have_rest = 1;
            for (int a = 0; a < 6; a++) {
                g_capture_joy_rest_axes[a] = joy_axis_norm65k(&snap->joy, &snap->joy_caps, a);
            }
        } else {
            for (int a = 0; a < 6; a++) {
                if (!joy_axis_available(&snap->joy_caps, a)) continue;
                float cur = joy_axis_norm65k(&snap->joy, &snap->joy_caps, a);
                float rest = g_capture_joy_rest_axes[a];
                float diff = cur - rest;
                if (fabsf(diff) > 16000.0f) {
                    int r_i = (int)(rest + 0.5f);
                    if (r_i < 0) r_i = 0;
                    if (r_i > 65535) r_i = 65535;
                    commit_pad_capture(g_capturing, (PadBind){
                        PAD_KIND_JOY_AXIS, (uint8_t)a, (int8_t)(diff > 0.0f ? +1 : -1), 0, (uint16_t)r_i
                    });
                    return 1;
                }
            }
        }
    }
    return 0;
}

void controls_clear_pressed_states(void) {
    memset(g_vk_down, 0, sizeof(g_vk_down));
    memset(g_vk_pulsed, 0, sizeof(g_vk_pulsed));
    if (g_prev_mask) {
        controls_emit_gamepad_btn(g_prev_mask, 0);
        g_prev_mask = 0u;
    }
    g_steer_linear = 0.0f;
    g_steer_smooth = 0.0f;
    g_throttle_val = 0.0f;
    g_brake_val = 0.0f;
}

int controls_handle_win32_key(uint16_t vk, int is_down) {
    if (vk >= 256u) return 0;

    if (is_down) {
        if (!g_vk_down[vk]) g_vk_pulsed[vk] = 1;
        g_vk_down[vk] = 1;
    } else {
        g_vk_down[vk] = 0;
        g_capture_kb_wait_release[vk] = 0;
    }

    if (g_capturing >= 0) {
        if (is_down && !g_capture_kb_wait_release[vk] && (GetTickCount() - g_capture_arm_ms) >= 120u) {
            if (vk == VK_ESCAPE) {
                controls_cancel_capture();
            } else if (g_capture_slot != 2) {
                commit_vk_capture(g_capturing, vk);
            }
            g_vk_down[vk] = 0;
            g_vk_pulsed[vk] = 0;
        }
        return 1;
    }

    if (pc_ui_is_open()) {
        return 1;
    }

    for (int i = 0; i < PC_ACT_COUNT; i++) {
        if (g_binds[i].vk == vk || (g_binds[i].alt_vk && g_binds[i].alt_vk == vk)) {
            return 1;
        }
    }
    return 0;
}

static void eval_menu_pad_nav(const PadSnapshot *snap, int out[7]) {
    memset(out, 0, sizeof(int) * 7);
    if (g_capturing >= 0) return;

    if (snap->xi_ok) {
        if ((snap->xi.wButtons & 0x0001u) || snap->xi.sThumbLY >  19000) out[0] = 1;
        if ((snap->xi.wButtons & 0x0002u) || snap->xi.sThumbLY < -19000) out[1] = 1;
        if ((snap->xi.wButtons & 0x0004u) || snap->xi.sThumbLX < -19000) out[2] = 1;
        if ((snap->xi.wButtons & 0x0008u) || snap->xi.sThumbLX >  19000) out[3] = 1;
        if (snap->xi.wButtons & 0x1000u) out[4] = 1; /* A Confirm */
        if (snap->xi.wButtons & 0x2000u) out[5] = 1; /* B Back */
        if (snap->xi.wButtons & 0x0010u) out[6] = 1; /* Start */
        return;
    }
    if (snap->joy_ok) {
        if (snap->joy.dwPOV != 0xFFFFu && snap->joy.dwPOV != 65535u) {
            DWORD p = snap->joy.dwPOV;
            if (p <= 4500u || p >= 31500u) out[0] = 1;
            else if (p >= 13500u && p <= 22500u) out[1] = 1;
            if (p >= 22500u && p <= 31500u) out[2] = 1;
            else if (p >= 4500u && p <= 13500u) out[3] = 1;
        }
        float nx = joy_axis_norm65k(&snap->joy, &snap->joy_caps, 0);
        float ny = joy_axis_norm65k(&snap->joy, &snap->joy_caps, 1);
        if (ny < 12000.0f) out[0] = 1;
        if (ny > 53535.0f) out[1] = 1;
        if (nx < 12000.0f) out[2] = 1;
        if (nx > 53535.0f) out[3] = 1;
        if (snap->joy.dwButtons & (1u << 1)) out[4] = 1; /* Cross/B */
        if (snap->joy.dwButtons & (1u << 2)) out[5] = 1; /* Circle/A */
        if (snap->joy.dwButtons & (1u << 9)) out[6] = 1; /* Options/Start */
    }
}

int controls_poll_ui_nav_edges(void) {
    PadSnapshot snap;
    sample_pad(&snap);
    int cur = 0;
    if (g_capturing < 0) {
        int nav[7];
        eval_menu_pad_nav(&snap, nav);
        if (nav[0]) cur |= 0x01;
        if (nav[1]) cur |= 0x02;
        if (nav[2]) cur |= 0x04;
        if (nav[3]) cur |= 0x08;
        if (nav[4]) cur |= 0x10;
        if (nav[5] || nav[6]) cur |= 0x20;
    }
    int edges = cur & ~g_prev_ui_nav;
    g_prev_ui_nav = cur;
    return edges;
}

void controls_poll(int in_race, int menu_open, int typing_mode) {
    if (typing_mode) return;

    PadSnapshot snap;
    sample_pad(&snap);
    float dz = (float)g_deadzone_pct / 100.0f;

    if (g_capturing >= 0) {
        poll_pad_capture(&snap);
    }

    int ui_open = pc_ui_is_open();

    /* Controller menu navigation when outside active racing and PC UI is closed */
    int pad_menu_nav[7];
    if (!ui_open && (!in_race || menu_open) && g_capturing < 0) {
        eval_menu_pad_nav(&snap, pad_menu_nav);
    } else {
        memset(pad_menu_nav, 0, sizeof(pad_menu_nav));
    }
    static const int k_menu_pad_codes[7] = {
        AKEY_DPAD_UP, AKEY_DPAD_DOWN, AKEY_DPAD_LEFT, AKEY_DPAD_RIGHT,
        AKEY_ENTER, AKEY_BACK, AKEY_BACK
    };
    for (int i = 0; i < 7; i++) {
        if (pad_menu_nav[i] != (int)g_menu_pad_nav_down[i]) {
            g_menu_pad_nav_down[i] = (uint8_t)pad_menu_nav[i];
            controls_emit_android_key(k_menu_pad_codes[i], pad_menu_nav[i]);
        }
    }

    if (ui_open || g_capturing >= 0) {
        if (g_prev_mask) {
            controls_emit_gamepad_btn(g_prev_mask, 0);
            g_prev_mask = 0u;
        }
        g_steer_linear = 0.0f;
        g_steer_smooth = 0.0f;
        g_throttle_val = 0.0f;
        g_brake_val = 0.0f;
        memset(g_vk_pulsed, 0, sizeof(g_vk_pulsed));
        return;
    }

    int analog_l = 0, analog_r = 0;
    float gas_v    = g_auto_accel ? 1.0f : action_strength_parts(PC_ACT_THROTTLE, &snap, dz, NULL);
    float brake_v  = action_strength_parts(PC_ACT_BRAKE, &snap, dz, NULL);
    float left_v   = action_strength_parts(PC_ACT_STEER_LEFT, &snap, dz, &analog_l);
    float right_v  = action_strength_parts(PC_ACT_STEER_RIGHT, &snap, dz, &analog_r);
    float nitro_v  = action_strength_parts(PC_ACT_NITRO, &snap, dz, NULL);
    float cam_v    = action_strength_parts(PC_ACT_CAMERA, &snap, dz, NULL);
    float rewind_v = action_strength_parts(PC_ACT_REWIND, &snap, dz, NULL);
    float pause_v  = action_strength_parts(PC_ACT_PAUSE, &snap, dz, NULL);

    g_throttle_val = gas_v;
    g_brake_val = brake_v;

    uint32_t mask = 0u;
    if (in_race && !menu_open) {
        if (!g_auto_accel && gas_v > 0.05f) mask |= FF_BTN_THROTTLE;
        if (brake_v > 0.05f)                 mask |= FF_BTN_BRAKE;
        if (left_v  > 0.05f && right_v <= left_v) mask |= FF_BTN_LEFT;
        if (right_v > 0.05f && left_v  <  right_v) mask |= FF_BTN_RIGHT;
        if (nitro_v > 0.05f)                 mask |= FF_BTN_NITRO;
    }

    uint32_t changed = mask ^ g_prev_mask;
    if (changed) {
        uint32_t pressed = mask & changed;
        uint32_t released = (~mask) & changed;
        if (pressed)  controls_emit_gamepad_btn(pressed, 1);
        if (released) controls_emit_gamepad_btn(released, 0);
        g_prev_mask = mask;
    }

    /* Compute dt in seconds so steering feels identical regardless of monitor refresh / FPS */
    if (!g_qpc_init) {
        QueryPerformanceFrequency(&g_qpc_freq);
        QueryPerformanceCounter(&g_qpc_last);
        g_qpc_init = 1;
    }
    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);
    float dt = (g_qpc_freq.QuadPart > 0)
        ? (float)((double)(now_qpc.QuadPart - g_qpc_last.QuadPart) / (double)g_qpc_freq.QuadPart)
        : (1.0f / 60.0f);
    g_qpc_last = now_qpc;
    if (dt < 0.002f) dt = 0.002f;
    if (dt > 0.050f) dt = 0.050f;

    /* Steering target [-1.0 .. +1.0]: progressive dt-based ramp for keyboard/DPad,
     * gentle precision curve for analog sticks, scaled by Steer Sensitivity. */
    float target_steer = (in_race && !menu_open) ? (right_v - left_v) : 0.0f;
    if (target_steer < -1.0f) target_steer = -1.0f;
    if (target_steer >  1.0f) target_steer =  1.0f;

    float sens01 = (float)g_sensitivity / 100.0f;
    float sens_authority = 0.62f + sens01 * 0.38f;

    if (!in_race || menu_open) {
        g_steer_linear = 0.0f;
        g_steer_smooth = 0.0f;
    } else if (analog_l || analog_r) {
        float mag = fabsf(target_steer);
        float sgn = (target_steer < 0.0f) ? -1.0f : 1.0f;
        float curved = sgn * powf(mag, 1.50f) * sens_authority;
        float alpha = 1.0f - expf(-24.0f * dt);
        g_steer_linear = target_steer;
        g_steer_smooth += (curved - g_steer_smooth) * alpha;
    } else {
        float turn_rate   = 0.95f + sens01 * 1.55f; /* ~1.88/s at 60%: ~0.53s full lock, quick tap = subtle lane nudge */
        float center_rate = 6.50f + sens01 * 2.50f; /* ~0.12s crisp recentering on release */
        float diff = target_steer - g_steer_linear;
        float step;
        if (target_steer == 0.0f) {
            step = center_rate * dt;
        } else if ((target_steer > 0.0f && g_steer_linear < 0.0f) ||
                   (target_steer < 0.0f && g_steer_linear > 0.0f)) {
            step = (turn_rate * 2.6f) * dt; /* fast counter-steer back through center */
        } else {
            step = turn_rate * dt;
        }
        if (fabsf(diff) <= step) g_steer_linear = target_steer;
        else g_steer_linear += (diff > 0.0f ? step : -step);

        float mag = fabsf(g_steer_linear);
        float sgn = (g_steer_linear < 0.0f) ? -1.0f : 1.0f;
        g_steer_smooth = sgn * powf(mag, 1.90f) * sens_authority;
    }

    /* Keep legacy Tilt/Accel working when PC_SCHEME_LEGACY is selected */
    platform_set_accel(0.0f, g_steer_smooth * 7.5f, 9.81f);

    int k_pause  = (pause_v > 0.50f);
    int k_cam    = (cam_v > 0.50f);
    int k_rewind = (rewind_v > 0.50f);

    if (k_pause && !g_prev_pause) controls_emit_android_key(AKEY_BACK, 1);
    else if (!k_pause && g_prev_pause) controls_emit_android_key(AKEY_BACK, 0);
    g_prev_pause = (uint8_t)(k_pause ? 1 : 0);

    if (k_cam && !g_prev_cam && in_race && !menu_open) {
        controls_emit_gamepad_pulse(FF_BTN_CAMERA);
    }
    g_prev_cam = (uint8_t)(k_cam ? 1 : 0);

    if (k_rewind && !g_prev_rewind && in_race && !menu_open) {
        controls_emit_gamepad_pulse(FF_BTN_REWIND);
    }
    g_prev_rewind = (uint8_t)(k_rewind ? 1 : 0);

    memset(g_vk_pulsed, 0, sizeof(g_vk_pulsed));
}
