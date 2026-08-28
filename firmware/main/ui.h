#pragma once

#include <stdbool.h>

typedef enum {
    UI_SCREEN_SETUP = 0,
    UI_SCREEN_GAME,
} ui_screen_t;

void ui_draw(void);
void ui_draw_clock(void);
void ui_redraw_action(void);
void ui_show_setup(void);
void ui_refresh_setup(void);
void ui_enter_local_game(void);
void ui_poll_table(void);
ui_screen_t ui_current_screen(void);
