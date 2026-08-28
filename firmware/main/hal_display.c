#include "hal_display.h"
#include "pins.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_ili9488.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_err.h"
#include "font_orient.h"
#include <stdint.h>
#include <string.h>

static const char *TAG = "display";
static esp_lcd_panel_handle_t s_panel;

/* ili9488 的 buffer_size 是像素数，驱动内部再 ×3 转 RGB666。 */
#define CONV_PIXELS  (LCD_H_RES * LCD_STRIP_LINES)

static uint16_t s_strip[CONV_PIXELS];

static uint16_t swap_rgb565(uint16_t c)
{
    return (uint16_t)((c << 8) | (c >> 8));
}

static void blit(int x, int y, int w, int h, const uint16_t *data)
{
    if (w <= 0 || h <= 0 || s_panel == NULL || data == NULL) {
        return;
    }
    if (x < 0 || y < 0 || x + w > LCD_H_RES || y + h > LCD_V_RES) {
        ESP_LOGW(TAG, "blit offscreen x=%d y=%d w=%d h=%d", x, y, w, h);
        return;
    }
    const esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, x, y, x + w, y + h, data);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "draw_bitmap %s x=%d y=%d w=%d h=%d",
                 esp_err_to_name(err), x, y, w, h);
    }
}

static const uint8_t *glyph_for(char ch)
{
    const unsigned idx = (unsigned char)ch;
    if (idx >= (sizeof(FONT_5X7) / sizeof(FONT_5X7[0]))) {
        return FONT_5X7[' '];
    }
    return FONT_5X7[idx];
}

void display_init(void)
{
    const spi_bus_config_t buscfg = {
        .sclk_io_num = PIN_LCD_SCK,
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = CONV_PIXELS * 3 + 64,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = PIN_LCD_DC,
        .cs_gpio_num = PIN_LCD_CS,
        .pclk_hz = LCD_PCLK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(LCD_HOST, &io_config, &io));

    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 18,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9488(io, &panel_config, CONV_PIXELS, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_panel, true, true));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));
    ESP_LOGI(TAG, "ILI9488 ready dma_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA));
}

esp_lcd_panel_handle_t display_panel(void)
{
    return s_panel;
}

void display_fill(uint16_t color)
{
    const uint16_t packed = swap_rgb565(color);
    for (size_t i = 0; i < CONV_PIXELS; i++) {
        s_strip[i] = packed;
    }
    for (int y = 0; y < LCD_V_RES; y += LCD_STRIP_LINES) {
        int lines = LCD_STRIP_LINES;
        if (y + lines > LCD_V_RES) {
            lines = LCD_V_RES - y;
        }
        blit(0, y, LCD_H_RES, lines, s_strip);
    }
}

void display_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0) {
        return;
    }
    if (x + w > LCD_H_RES) {
        w = LCD_H_RES - x;
    }
    if (y + h > LCD_V_RES) {
        h = LCD_V_RES - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }

    int max_lines = LCD_STRIP_LINES;
    if ((size_t)w * (size_t)max_lines > CONV_PIXELS) {
        max_lines = (int)(CONV_PIXELS / (size_t)w);
        if (max_lines < 1) {
            max_lines = 1;
        }
    }

    const uint16_t packed = swap_rgb565(color);
    const int fill_n = w * max_lines;
    for (int i = 0; i < fill_n; i++) {
        s_strip[i] = packed;
    }

    int row = 0;
    while (row < h) {
        int chunk = h - row;
        if (chunk > max_lines) {
            chunk = max_lines;
        }
        blit(x, y + row, w, chunk, s_strip);
        row += chunk;
    }
}

void display_bitmap(int x, int y, int w, int h, const uint16_t *rgb565_swapped)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    int row = 0;
    while (row < h) {
        int chunk = h - row;
        if (chunk > LCD_STRIP_LINES) {
            chunk = LCD_STRIP_LINES;
        }
        blit(x, y + row, w, chunk, rgb565_swapped + (size_t)row * (size_t)w);
        row += chunk;
    }
}

void display_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg)
{
    const int n = (int)strlen(text);
    if (n <= 0 || scale <= 0) {
        return;
    }
    const int advance = 6 * scale;
    const int w = n * advance;
    const int h = 8 * scale;
    if (w > LCD_H_RES) {
        ESP_LOGW(TAG, "text too wide '%s' scale=%d w=%d", text, scale, w);
        return;
    }

    const uint16_t fg_p = swap_rgb565(fg);
    const uint16_t bg_p = swap_rgb565(bg);
    int row0 = 0;
    while (row0 < h) {
        int chunk = h - row0;
        if (chunk > LCD_STRIP_LINES) {
            chunk = LCD_STRIP_LINES;
        }
        for (int row = 0; row < chunk; row++) {
            const int gy = (row0 + row) / scale;
            for (int col = 0; col < w; col++) {
                const int char_index = col / advance;
                const int gx = (col % advance) / scale;
                const uint8_t *glyph = glyph_for(text[char_index]);
                uint16_t pixel = bg_p;
                if (gx < 5 && gy < 7 && (glyph[gx] & (1U << gy))) {
                    pixel = fg_p;
                }
                s_strip[row * w + col] = pixel;
            }
        }
        blit(x, y + row0, w, chunk, s_strip);
        row0 += chunk;
    }
}

void display_text_centered(int y, const char *text, int scale, uint16_t fg, uint16_t bg)
{
    const int width = (int)strlen(text) * 6 * scale;
    const int x = (LCD_H_RES - width) / 2;
    display_text(x, y, text, scale, fg, bg);
}

static uint32_t utf8_next(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    if (p == NULL || p[0] == 0) {
        return 0;
    }
    if (p[0] < 0x80) {
        *s += 1;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && p[1] != 0) {
        const uint32_t cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        *s += 2;
        return cp;
    }
    if ((p[0] & 0xF0) == 0xE0 && p[1] != 0 && p[2] != 0) {
        const uint32_t cp = ((uint32_t)(p[0] & 0x0F) << 12) |
                            ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        *s += 3;
        return cp;
    }
    *s += 1;
    return (uint32_t)'?';
}

static const cjk_glyph_t *cjk_find(uint32_t cp)
{
    for (int i = 0; i < CJK_GLYPH_COUNT; i++) {
        if (CJK_GLYPHS[i].cp == cp) {
            return &CJK_GLYPHS[i];
        }
    }
    return NULL;
}

static int ui_advance(uint32_t cp, int cjk_scale)
{
    if (cp < 0x80) {
        return 6 * cjk_scale * 2;
    }
    return CJK_GLYPH_SIZE * cjk_scale;
}

int display_text_ui_width(const char *text, int cjk_scale)
{
    if (text == NULL || cjk_scale <= 0) {
        return 0;
    }
    int width = 0;
    const char *p = text;
    uint32_t cp;
    while ((cp = utf8_next(&p)) != 0) {
        width += ui_advance(cp, cjk_scale);
    }
    return width;
}

void display_text_ui(int x, int y, const char *text, int cjk_scale, uint16_t fg, uint16_t bg)
{
    if (text == NULL || cjk_scale <= 0) {
        return;
    }
    const int ascii_scale = cjk_scale * 2;
    const int h = CJK_GLYPH_SIZE * cjk_scale;
    const int w = display_text_ui_width(text, cjk_scale);
    if (w <= 0 || w > LCD_H_RES) {
        ESP_LOGW(TAG, "ui text width=%d", w);
        return;
    }

    const uint16_t fg_p = swap_rgb565(fg);
    const uint16_t bg_p = swap_rgb565(bg);
    int row0 = 0;
    while (row0 < h) {
        int chunk = h - row0;
        if (chunk > LCD_STRIP_LINES) {
            chunk = LCD_STRIP_LINES;
        }
        for (int row = 0; row < chunk; row++) {
            const int gy_px = row0 + row;
            const char *p = text;
            int col = 0;
            uint32_t cp;
            while ((cp = utf8_next(&p)) != 0) {
                const int adv = ui_advance(cp, cjk_scale);
                for (int dx = 0; dx < adv; dx++) {
                    uint16_t pixel = bg_p;
                    if (cp < 0x80) {
                        const int gx = dx / ascii_scale;
                        const int gy = gy_px / ascii_scale;
                        const uint8_t *glyph = glyph_for((char)cp);
                        if (font_ascii_pixel(glyph, gx, gy)) {
                            pixel = fg_p;
                        }
                    } else {
                        const cjk_glyph_t *g = cjk_find(cp);
                        const int gx = dx / cjk_scale;
                        const int gy = gy_px / cjk_scale;
                        if (g != NULL && font_cjk_pixel(g->bits, gx, gy)) {
                            pixel = fg_p;
                        }
                    }
                    s_strip[row * w + col] = pixel;
                    col++;
                }
            }
        }
        blit(x, y + row0, w, chunk, s_strip);
        row0 += chunk;
    }
}

void display_text_ui_centered(int y, const char *text, int cjk_scale, uint16_t fg, uint16_t bg)
{
    const int width = display_text_ui_width(text, cjk_scale);
    const int x = (LCD_H_RES - width) / 2;
    display_text_ui(x, y, text, cjk_scale, fg, bg);
}

void display_text_ui_fit(int x, int y, int max_w, const char *text, int cjk_scale, uint16_t fg, uint16_t bg)
{
    if (text == NULL || max_w <= 0 || cjk_scale <= 0) {
        return;
    }
    char buf[96];
    size_t used = 0;
    int width = 0;
    const char *p = text;
    while (1) {
        const char *glyph_start = p;
        const uint32_t cp = utf8_next(&p);
        if (cp == 0) {
            break;
        }
        const int adv = ui_advance(cp, cjk_scale);
        if (width + adv > max_w) {
            break;
        }
        const size_t glyph_len = (size_t)(p - glyph_start);
        if (used + glyph_len >= sizeof(buf)) {
            break;
        }
        memcpy(buf + used, glyph_start, glyph_len);
        used += glyph_len;
        width += adv;
    }
    buf[used] = '\0';
    if (used > 0) {
        display_text_ui(x, y, buf, cjk_scale, fg, bg);
    }
}
