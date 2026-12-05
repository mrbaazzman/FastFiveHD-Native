#ifndef FASTFIVE_PLATFORM_H
#define FASTFIVE_PLATFORM_H

#include <stdint.h>

typedef void (*PlatformTouchFn)(int action, int pointer_id, int x, int y);
typedef void (*PlatformKeyFn)(int android_keycode, int is_down);
typedef void (*PlatformResizeFn)(int w, int h);
typedef void (*PlatformFocusFn)(int active);

int   platform_init(int w, int h, const char *title);
void  platform_shutdown(void);
void  platform_request_quit(void);
int   platform_poll(void);
void  platform_swap(void);
int   platform_width(void);
int   platform_height(void);
int   platform_focused(void);
void *platform_gl_proc(const char *name);
int   platform_set_vsync(int interval);
void  platform_query_monitor_size(int *w_out, int *h_out);
void  platform_apply_video_mode(int fullscreen, int w, int h);
int   platform_set_context(int idx);
void  platform_set_accel(float x, float y, float z);
void  platform_get_accel(float *x, float *y, float *z);
int   platform_gamepad_connected(void);
int   platform_is_video_completed(void);
void  platform_set_video_completed(int done);
void  platform_screenshot_next(const char *path);
uint32_t platform_swap_count(void);

void  platform_set_callbacks(PlatformTouchFn touch_cb,
                             PlatformKeyFn key_cb,
                             PlatformResizeFn resize_cb,
                             PlatformFocusFn focus_cb);

#endif /* FASTFIVE_PLATFORM_H */
