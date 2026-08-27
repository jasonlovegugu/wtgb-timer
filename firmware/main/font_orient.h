#pragma once

#include "font_5x7.h"
#include "font_cjk.h"

/*
 * 2026-08-28 实机锁定（ILI9488 横屏）：
 *   esp_lcd_panel_swap_xy(s_panel, true);
 *   esp_lcd_panel_mirror(s_panel, true, true);
 *
 * 逻辑坐标左上写出。面板 MY 会把整块 blit 上下翻，所以写入 buffer 时
 * ASCII / CJK 都要把字形先上下颠倒；MX 作用在整屏坐标上，字序已经是
 * 左→右，单个字形的 X 不要再翻。
 *
 * ASCII：列优先，bit0 = 字形底部；gy=0 取 bit0。
 * CJK：生成器 row0=顶、bit15=左；写入取 bits[15-gy] 的 bit(15-gx)。
 *
 * 禁止只改采样公式或只改 MADCTL。改完跑：python3 tools/test_glyph_orient.py
 */
static inline int font_ascii_pixel(const uint8_t *col, int gx, int gy)
{
    return gx >= 0 && gx < FONT_ASCII_W && gy >= 0 && gy < FONT_ASCII_H &&
           (col[gx] & (1U << gy));
}

static inline int font_cjk_pixel(const uint16_t *bits, int gx, int gy)
{
    return gx >= 0 && gx < CJK_GLYPH_SIZE && gy >= 0 && gy < CJK_GLYPH_SIZE &&
           (bits[CJK_GLYPH_SIZE - 1 - gy] &
            (uint16_t)(1U << (CJK_GLYPH_SIZE - 1 - gx)));
}
