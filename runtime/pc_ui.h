#ifndef FASTFIVE_PC_UI_H
#define FASTFIVE_PC_UI_H

void pc_ui_toggle(void);
void pc_ui_toggle_tab(int tab); /* 0 = Controls, 1 = Video & Display */
void pc_ui_open(void);
void pc_ui_close(void);
int  pc_ui_is_open(void);

/* Updated each frame from main_win32.c. */
void pc_ui_set_context(int in_race, int menu_open, int controls_menu_open);

/* Returns 1 if the UI consumed the input (when menu is open or pill was clicked). */
int  pc_ui_handle_mouse(int action, int button, int host_x, int host_y);
/* action: 0 = down, 1 = up, 2 = move. button: 0 = left, 1 = right. */

int  pc_ui_handle_key(uint16_t vk, int is_down);

/* Polls gamepad navigation and renders the overlay (pill or full menu) before swap. */
void pc_ui_render(void);

#endif /* FASTFIVE_PC_UI_H */
