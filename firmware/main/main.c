/*
 * P0 desktop prototype: blinds countdown + GPIO 4 start/pause.
 * Dealer-console state machine (P1+) must not keep growing in this file.
 * See docs/ARCHITECTURE.md.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_ili9488.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_err.h"

static const char *TAG = "timer";

#define LCD_HOST           SPI2_HOST
#define PIN_LCD_SCK        12
#define PIN_LCD_MOSI       11
#define PIN_LCD_CS         10
#define PIN_LCD_DC         9
#define PIN_LCD_RST        8
#define PIN_BTN            4   /* 大按钮 OUT：按下为低电平 */

#define BTN_POLL_MS        20
#define BTN_DEBOUNCE_N     3   /* 约 60 ms */
#define TICK_MS            1000

#define LCD_H_RES          480
#define LCD_V_RES          320
#define LCD_PCLK_HZ        (8 * 1000 * 1000)
#define LCD_STRIP_LINES    20

#define COLOR_NAVY         0x0010
#define COLOR_WHITE        0xFFFF
#define COLOR_CYAN         0x07FF
#define COLOR_YELLOW       0xFFE0

#define LEVEL_COUNT        3
#define LEVEL_SECONDS      600  /* 产品第一版：每级 10 分钟 */

typedef enum {
    TIMER_RUNNING = 0,
    TIMER_PAUSED,
    TIMER_LEVEL_UP,
} timer_state_t;

typedef struct {
    const char *blinds;
    const char *next_blinds;
} timer_level_t;

static const timer_level_t s_levels[LEVEL_COUNT] = {
    {.blinds = "100 / 200", .next_blinds = "NEXT 200 / 400"},
    {.blinds = "200 / 400", .next_blinds = "NEXT 400 / 800"},
    {.blinds = "400 / 800", .next_blinds = "NEXT ---"},
};

static timer_state_t s_state = TIMER_RUNNING;
static int s_level = 0;
static int s_remaining = LEVEL_SECONDS;

/* 5x7，列优先，bit0 为顶部像素。按 ASCII 下标取字形。 */
static const uint8_t FONT_5X7[][5] = {
    [' '] = {0x00, 0x00, 0x00, 0x00, 0x00},
    ['-'] = {0x08, 0x08, 0x08, 0x08, 0x08},
    ['/'] = {0x02, 0x04, 0x08, 0x10, 0x20},
    ['0'] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['1'] = {0x00, 0x21, 0x7F, 0x01, 0x00},
    ['2'] = {0x23, 0x45, 0x49, 0x49, 0x31},
    ['3'] = {0x22, 0x41, 0x49, 0x49, 0x36},
    ['4'] = {0x0C, 0x14, 0x24, 0x7F, 0x04},
    ['5'] = {0x72, 0x51, 0x51, 0x51, 0x4E},
    ['6'] = {0x3E, 0x49, 0x49, 0x49, 0x26},
    ['7'] = {0x40, 0x47, 0x48, 0x50, 0x60},
    ['8'] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9'] = {0x32, 0x49, 0x49, 0x49, 0x3E},
    [':'] = {0x00, 0x36, 0x36, 0x00, 0x00},
    ['A'] = {0x3F, 0x44, 0x44, 0x44, 0x3F},
    ['B'] = {0x7F, 0x49, 0x49, 0x49, 0x36},
    ['C'] = {0x3E, 0x41, 0x41, 0x41, 0x22},
    ['D'] = {0x7F, 0x41, 0x41, 0x41, 0x3E},
    ['E'] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['F'] = {0x7F, 0x48, 0x48, 0x48, 0x40},
    ['G'] = {0x3E, 0x41, 0x49, 0x49, 0x2E},
    ['H'] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I'] = {0x00, 0x41, 0x7F, 0x41, 0x00},
    ['L'] = {0x7F, 0x01, 0x01, 0x01, 0x01},
    ['M'] = {0x7F, 0x20, 0x18, 0x20, 0x7F},
    ['N'] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['O'] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['P'] = {0x7F, 0x48, 0x48, 0x48, 0x30},
    ['R'] = {0x7F, 0x48, 0x4C, 0x4A, 0x31},
    ['S'] = {0x32, 0x49, 0x49, 0x49, 0x26},
    ['T'] = {0x40, 0x40, 0x7F, 0x40, 0x40},
    ['U'] = {0x7E, 0x01, 0x01, 0x01, 0x7E},
    ['V'] = {0x7C, 0x02, 0x01, 0x02, 0x7C},
    ['W'] = {0x7E, 0x01, 0x0E, 0x01, 0x7E},
    ['X'] = {0x63, 0x14, 0x08, 0x14, 0x63},
    ['Y'] = {0x03, 0x04, 0x78, 0x04, 0x03},
};

static uint16_t swap_rgb565(uint16_t c)
{
    return (uint16_t)((c << 8) | (c >> 8));
}

static const uint8_t *glyph_for(char ch)
{
    const unsigned idx = (unsigned char)ch;
    if (idx >= (sizeof(FONT_5X7) / sizeof(FONT_5X7[0]))) {
        return FONT_5X7[' '];
    }
    return FONT_5X7[idx];
}

static void lcd_fill(esp_lcd_panel_handle_t panel, uint16_t color)
{
    const uint16_t packed = swap_rgb565(color);
    const size_t count = LCD_H_RES * LCD_STRIP_LINES;
    uint16_t *buf = heap_caps_malloc(count * sizeof(uint16_t), MALLOC_CAP_DMA);
    ESP_ERROR_CHECK(buf ? ESP_OK : ESP_ERR_NO_MEM);
    for (size_t i = 0; i < count; i++) {
        buf[i] = packed;
    }
    for (int y = 0; y < LCD_V_RES; y += LCD_STRIP_LINES) {
        int lines = LCD_STRIP_LINES;
        if (y + lines > LCD_V_RES) {
            lines = LCD_V_RES - y;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_H_RES, y + lines, buf));
    }
    free(buf);
}

static void draw_text(esp_lcd_panel_handle_t panel, int x, int y, const char *text,
                      int scale, uint16_t fg, uint16_t bg)
{
    const int n = (int)strlen(text);
    if (n <= 0) {
        return;
    }
    const int advance = 6 * scale;
    const int w = n * advance;
    const int h = 8 * scale;
    uint16_t *buf = heap_caps_malloc((size_t)w * h * sizeof(uint16_t), MALLOC_CAP_DMA);
    ESP_ERROR_CHECK(buf ? ESP_OK : ESP_ERR_NO_MEM);

    const uint16_t fg_p = swap_rgb565(fg);
    const uint16_t bg_p = swap_rgb565(bg);

    for (int row = 0; row < h; row++) {
        const int gy = row / scale;
        for (int col = 0; col < w; col++) {
            const int char_index = col / advance;
            const int gx = (col % advance) / scale;
            const uint8_t *glyph = glyph_for(text[char_index]);
            uint16_t pixel = bg_p;
            if (gx < 5 && gy < 7 && (glyph[gx] & (1U << gy))) {
                pixel = fg_p;
            }
            buf[row * w + col] = pixel;
        }
    }
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, x, y, x + w, y + h, buf));
    free(buf);
}

static void draw_text_centered(esp_lcd_panel_handle_t panel, int y, const char *text,
                              int scale, uint16_t fg, uint16_t bg)
{
    const int width = (int)strlen(text) * 6 * scale;
    const int x = (LCD_H_RES - width) / 2;
    draw_text(panel, x, y, text, scale, fg, bg);
}

static const char *state_label(void)
{
    switch (s_state) {
    case TIMER_RUNNING:
        return "RUNNING";
    case TIMER_PAUSED:
        return "PAUSED";
    case TIMER_LEVEL_UP:
        return "LEVEL UP";
    }
    return "PAUSED";
}

static void format_clock(char *out, size_t out_len)
{
    const int mm = s_remaining / 60;
    const int ss = s_remaining % 60;
    snprintf(out, out_len, "%02d:%02d", mm, ss);
}

static void draw_static_ui(esp_lcd_panel_handle_t panel)
{
    char level_line[24];
    snprintf(level_line, sizeof(level_line), "LEVEL %d / %d", s_level + 1, LEVEL_COUNT);

    lcd_fill(panel, COLOR_NAVY);
    draw_text_centered(panel, 12, "WTGB TIMER", 3, COLOR_CYAN, COLOR_NAVY);
    draw_text_centered(panel, 52, level_line, 3, COLOR_WHITE, COLOR_NAVY);
    draw_text_centered(panel, 210, s_levels[s_level].blinds, 3, COLOR_WHITE, COLOR_NAVY);
    draw_text_centered(panel, 250, s_levels[s_level].next_blinds, 2, COLOR_CYAN, COLOR_NAVY);
}

static void draw_clock_and_status(esp_lcd_panel_handle_t panel)
{
    char clock[8];
    format_clock(clock, sizeof(clock));
    const uint16_t clock_color = (s_state == TIMER_LEVEL_UP) ? COLOR_YELLOW : COLOR_WHITE;
    draw_text_centered(panel, 100, clock, 8, clock_color, COLOR_NAVY);
    draw_text_centered(panel, 286, "         ", 3, COLOR_NAVY, COLOR_NAVY);
    draw_text_centered(panel, 286, state_label(), 3,
                       (s_state == TIMER_RUNNING) ? COLOR_CYAN : COLOR_YELLOW, COLOR_NAVY);
}

/* 短按：运行↔暂停；LEVEL UP 时进入下一级并暂停。返回是否需要重绘级别文字。 */
static bool timer_toggle_pause(void)
{
    if (s_state == TIMER_LEVEL_UP) {
        if (s_level + 1 < LEVEL_COUNT) {
            s_level++;
            s_remaining = LEVEL_SECONDS;
            s_state = TIMER_PAUSED;
            return true;
        }
        return false;
    }
    s_state = (s_state == TIMER_RUNNING) ? TIMER_PAUSED : TIMER_RUNNING;
    return false;
}

static void button_init(void)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
    ESP_LOGI(TAG, "Button GPIO%d idle level=%d (pressed should be 0)",
             PIN_BTN, gpio_get_level(PIN_BTN));
}

/* 松开→按下的边沿，已去抖。模块是按下拉低。 */
static bool button_pressed_edge(void)
{
    static int last_stable = 1;
    static int pending = 1;
    static int same_count = BTN_DEBOUNCE_N;

    const int raw = gpio_get_level(PIN_BTN);
    if (raw == pending) {
        if (same_count < BTN_DEBOUNCE_N) {
            same_count++;
        }
    } else {
        pending = raw;
        same_count = 1;
    }
    if (same_count < BTN_DEBOUNCE_N || raw == last_stable) {
        return false;
    }
    last_stable = raw;
    return raw == 0;
}

static void timer_tick(void)
{
    if (s_state != TIMER_RUNNING) {
        return;
    }
    if (s_remaining > 0) {
        s_remaining--;
    }
    if (s_remaining == 0) {
        s_state = TIMER_LEVEL_UP;
        ESP_LOGW(TAG, "Level %d ended, paused", s_level + 1);
    }
}

static void lcd_init(esp_lcd_panel_handle_t *panel_out)
{
    const spi_bus_config_t buscfg = {
        .sclk_io_num = PIN_LCD_SCK,
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_STRIP_LINES * sizeof(uint16_t) * 3,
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
    const size_t conv_buf = LCD_H_RES * LCD_STRIP_LINES * sizeof(uint16_t);
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9488(io, &panel_config, conv_buf, panel_out));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(*panel_out));
    ESP_ERROR_CHECK(esp_lcd_panel_init(*panel_out));
    /* 横屏：所有文字和数字沿长边同一方向。整行一次绘制，避免逐字翻转。 */
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(*panel_out, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(*panel_out, true, true));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(*panel_out, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(*panel_out, true));
}

void app_main(void)
{
    esp_lcd_panel_handle_t panel = NULL;
    lcd_init(&panel);
    button_init();

    s_state = TIMER_PAUSED;
    s_level = 0;
    s_remaining = LEVEL_SECONDS;
    draw_static_ui(panel);
    draw_clock_and_status(panel);
    ESP_LOGI(TAG, "Countdown ready. Press button on GPIO%d to start.", PIN_BTN);

    TickType_t last_tick = xTaskGetTickCount();
    while (1) {
        bool redraw_static = false;
        if (button_pressed_edge()) {
            redraw_static = timer_toggle_pause();
            ESP_LOGI(TAG, "Button -> L%d %02d:%02d %s", s_level + 1,
                     s_remaining / 60, s_remaining % 60, state_label());
            if (redraw_static) {
                draw_static_ui(panel);
            }
            draw_clock_and_status(panel);
        }

        const TickType_t now = xTaskGetTickCount();
        if ((now - last_tick) >= pdMS_TO_TICKS(TICK_MS)) {
            last_tick = now;
            const int prev_remaining = s_remaining;
            const timer_state_t prev_state = s_state;
            timer_tick();
            if (s_remaining != prev_remaining || s_state != prev_state) {
                draw_clock_and_status(panel);
                ESP_LOGI(TAG, "L%d %02d:%02d %s", s_level + 1,
                         s_remaining / 60, s_remaining % 60, state_label());
            }
        }
        vTaskDelay(pdMS_TO_TICKS(BTN_POLL_MS));
    }
}
