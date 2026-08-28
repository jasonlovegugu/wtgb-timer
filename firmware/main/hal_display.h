#pragma once

#include "esp_lcd_panel_ops.h"
#include <stdint.h>

#define COLOR_NAVY    0x0010
#define COLOR_WHITE   0xFFFF
#define COLOR_CYAN    0x07FF
#define COLOR_YELLOW  0xFFE0
#define COLOR_RED     0xF800
#define COLOR_BLACK   0x0000

void display_init(void);
esp_lcd_panel_handle_t display_panel(void);
void display_fill(uint16_t color);
void display_fill_rect(int x, int y, int w, int h, uint16_t color);
void display_bitmap(int x, int y, int w, int h, const uint16_t *rgb565);
void display_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg);
void display_text_centered(int y, const char *text, int scale, uint16_t fg, uint16_t bg);
int display_text_ui_width(const char *text, int cjk_scale);
void display_text_ui(int x, int y, const char *text, int cjk_scale, uint16_t fg, uint16_t bg);
void display_text_ui_centered(int y, const char *text, int cjk_scale, uint16_t fg, uint16_t bg);
void display_text_ui_fit(int x, int y, int max_w, const char *text, int cjk_scale, uint16_t fg, uint16_t bg);
