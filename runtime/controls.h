#ifndef FASTFIVE_CONTROLS_H
#define FASTFIVE_CONTROLS_H

#include <stdint.h>

typedef enum {
    PC_SCHEME_PC = 0,     /* Dedicated PC Keyboard + Controller (XInput & WinMM/DirectInput) */
    PC_SCHEME_LEGACY = 1  /* Pass-through to game's mobile Touch/Tilt schemes */
} PcControlScheme;

typedef enum {
    PC_ACT_THROTTLE = 0,
    PC_ACT_BRAKE,
    PC_ACT_STEER_LEFT,
    PC_ACT_STEER_RIGHT,
    PC_ACT_NITRO,
    PC_ACT_CAMERA,
    PC_ACT_REWIND,
    PC_ACT_PAUSE,
    PC_ACT_COUNT
} PcAction;

typedef enum {
    PAD_KIND_NONE = 0,
    PAD_KIND_XI_BTN,
    PAD_KIND_XI_AXIS,
    PAD_KIND_JOY_BTN,
    PAD_KIND_JOY_POV,
    PAD_KIND_JOY_AXIS
} PadBindKind;

typedef struct {
    uint8_t  kind;     /* PadBindKind */
    uint8_t  index;    /* XInput bit/axis idx, WinMM btn/axis idx, or POV dir (0=U,1=R,2=D,3=L) */
    int8_t   dir;      /* +1 or -1 for axes */
    uint8_t  is_auto;  /* 1 if untouched default (allows WinMM fallback if no XInput pad) */
    uint16_t param;    /* XInput wButtons mask or normalized WinMM rest position (0..65535) */
} PadBind;

typedef struct {
    uint16_t vk;       /* primary Win32 VK code (0 = unbound) */
    uint16_t alt_vk;   /* optional default alt VK */
    PadBind  pad;      /* controller binding (XInput or DirectInput/HID/WinMM) */
} PcBinding;

/* Initialization and persistence (build/userdata/controls.cfg or userdata/controls.cfg). */
void controls_init(void);
void controls_load(void);
void controls_save(void);
void controls_reset_defaults(void);

/* Config getters / setters. */
int  controls_get_scheme(void);
void controls_set_scheme(int scheme);
void controls_cycle_scheme(void);
int  controls_get_auto_accel(void);
void controls_set_auto_accel(int on);
int  controls_get_sensitivity(void);
void controls_set_sensitivity(int sens_10_100);
int  controls_get_deadzone(void);
void controls_set_deadzone(int pct_5_40);
void controls_cycle_deadzone(void);

/* Query bindings and formatting labels for UI. */
const char *controls_action_name(PcAction act);
const PcBinding *controls_get_binding(PcAction act);
void controls_format_vk(uint16_t vk, char *buf, int cap);
void controls_format_kb_label(PcAction act, char *buf, int cap);
void controls_format_pad(const PadBind *b, int joy_active, char *buf, int cap);
void controls_format_pad_label(PcAction act, char *buf, int cap);
void controls_format_button_label(PcAction act, char *buf, int cap);
void controls_format_device_status(char *buf, int cap);

/* Win32 window keyboard hook + per-frame controller/race polling. */
int  controls_handle_win32_key(uint16_t vk, int is_down);
void controls_clear_pressed_states(void);
void controls_poll(int in_race, int menu_open, int typing_mode);
int  controls_gamepad_connected(void);
int  controls_using_joy(void);
int  controls_is_typing_mode(void);
float controls_get_steer_axis(void);
float controls_get_throttle_axis(void);
float controls_get_brake_axis(void);

/* Live key / controller capture and clearing for interactive rebinding. */
void controls_begin_capture(PcAction act);
void controls_begin_capture_slot(PcAction act, int slot_mode); /* 0=any, 1=kb, 2=pad */
void controls_cancel_capture(void);
void controls_clear_bind(PcAction act, int slot); /* 0=kb, 1=pad */
int  controls_is_capturing(void);
int  controls_capturing_action(void);
int  controls_capturing_slot(void);
int  controls_consume_ui_dirty(void);
void controls_mark_ui_dirty(void);

/* Poll controller navigation directions + Confirm/Back/Start for PC UI overlay.
 * Returns bitmask: 0x01=Up, 0x02=Down, 0x04=Left, 0x08=Right, 0x10=Confirm(A), 0x20=Back(B/Start). */
int  controls_poll_ui_nav_edges(void);

/* Host/guest event bridges implemented in main_win32.c. */
void controls_emit_android_key(int android_keycode, int is_down);
void controls_emit_gamepad_btn(uint32_t gp_mask, int is_down);
void controls_emit_gamepad_pulse(uint32_t gp_mask);

#endif /* FASTFIVE_CONTROLS_H */
