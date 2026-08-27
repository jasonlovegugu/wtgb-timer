#include "ui.h"
#include "game.h"
#include "identity.h"
#include "hal_display.h"
#include "net_prov.h"
#include "pins.h"
#include "qrcodegen.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_err.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui";
static ui_screen_t s_screen = UI_SCREEN_SETUP;

static uint16_t pack_rgb565(uint16_t c)
{
    return (uint16_t)((c << 8) | (c >> 8));
}

static void draw_setup_qr(void)
{
    static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    static uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    const char *payload = net_prov_qr_payload();
    if (payload == NULL || payload[0] == '\0' ||
        !qrcodegen_encodeText(payload, tmp, qr, qrcodegen_Ecc_MEDIUM,
                              qrcodegen_VERSION_MIN, 10,
                              qrcodegen_Mask_AUTO, true)) {
        ESP_LOGE(TAG, "QR encode failed");
        display_text_centered(120, "QR FAIL", 3, COLOR_YELLOW, COLOR_NAVY);
        return;
    }

    const int n = qrcodegen_getSize(qr);
    const int quiet = 3;
    const int modules = n + quiet * 2;
    int scale = 210 / modules;
    if (scale < 3) {
        scale = 3;
    }
    const int px = modules * scale;
    const int ox = (LCD_H_RES - px) / 2;
    const int oy = 42;

    uint16_t *row = heap_caps_malloc((size_t)px * (size_t)scale * sizeof(uint16_t),
                                     MALLOC_CAP_DMA);
    ESP_ERROR_CHECK(row ? ESP_OK : ESP_ERR_NO_MEM);
    const uint16_t black = pack_rgb565(COLOR_BLACK);
    const uint16_t white = pack_rgb565(COLOR_WHITE);

    for (int my = 0; my < modules; my++) {
        for (int mx = 0; mx < modules; mx++) {
            const int qx = mx - quiet;
            const int qy = my - quiet;
            const bool dark = (qx >= 0 && qx < n && qy >= 0 && qy < n) &&
                              qrcodegen_getModule(qr, qx, qy);
            const uint16_t pixel = dark ? black : white;
            for (int sy = 0; sy < scale; sy++) {
                uint16_t *dst = row + sy * px + mx * scale;
                for (int sx = 0; sx < scale; sx++) {
                    dst[sx] = pixel;
                }
            }
        }
        display_bitmap(ox, oy + my * scale, px, scale, row);
    }
    free(row);
}

static void ui_draw_setup(void)
{
    char line[24];
    display_fill(COLOR_NAVY);
    display_text_ui_centered(8, "发牌终端", 1, COLOR_CYAN, COLOR_NAVY);

    if (net_prov_show_qr()) {
        draw_setup_qr();
        snprintf(line, sizeof(line), "TMR-%s", identity_mark());
        display_text_centered(258, line, 2, COLOR_YELLOW, COLOR_NAVY);
        switch (net_prov_status()) {
        case NET_ST_PHONE_ON:
            display_text_ui_centered(286, "手机已连接", 1, COLOR_CYAN, COLOR_NAVY);
            break;
        case NET_ST_CONNECTING:
            display_text_ui_centered(286, "正在连接", 1, COLOR_YELLOW, COLOR_NAVY);
            break;
        case NET_ST_FAIL:
            display_text_ui_centered(286, "配网失败 请重试", 1, COLOR_YELLOW, COLOR_NAVY);
            break;
        default:
            display_text_ui_centered(286, "用手机扫码配网", 1, COLOR_WHITE, COLOR_NAVY);
            break;
        }
        return;
    }

    if (net_prov_status() == NET_ST_ONLINE) {
        display_text_ui_centered(90, "已联网", 2, COLOR_CYAN, COLOR_NAVY);
        if (net_prov_ip()[0]) {
            display_text_centered(160, net_prov_ip(), 2, COLOR_WHITE, COLOR_NAVY);
        }
        display_text_ui_centered(220, "短按进入", 1, COLOR_WHITE, COLOR_NAVY);
        return;
    }

    display_text_ui_centered(120, "正在连接", 2, COLOR_YELLOW, COLOR_NAVY);
    display_text_ui_centered(200, "短按进入", 1, COLOR_WHITE, COLOR_NAVY);
}

static void ui_draw_game(void)
{
    const game_view_t *v = game_view();
    char line[48];

    if (v->phase == PHASE_WAIT_DEAL) {
        display_fill(COLOR_CYAN);
        display_text_ui_centered(12, "发牌终端", 1, COLOR_NAVY, COLOR_CYAN);
        display_text_ui_centered(72, "等待发牌", 2, COLOR_NAVY, COLOR_CYAN);
        display_text_ui_centered(150, "短按开始", 1, COLOR_NAVY, COLOR_CYAN);
        display_text_ui_centered(190, "本地九人桌", 1, COLOR_NAVY, COLOR_CYAN);
        snprintf(line, sizeof(line), "第%d手", v->hand_id);
        display_text_ui_centered(230, line, 1, COLOR_NAVY, COLOR_CYAN);
        display_text_ui_centered(286, "长按退出", 1, COLOR_NAVY, COLOR_CYAN);
        return;
    }

    display_fill(COLOR_NAVY);
    snprintf(line, sizeof(line), "第%d手  %s", v->hand_id, v->street);
    display_text_ui_centered(8, line, 1, COLOR_CYAN, COLOR_NAVY);
    display_text_ui_centered(42, v->position, 2, COLOR_WHITE, COLOR_NAVY);

    snprintf(line, sizeof(line), "%02d", v->clock_sec);
    display_text_centered(112, line, 4,
                          v->clock_sec <= 5 ? COLOR_YELLOW : COLOR_WHITE, COLOR_NAVY);

    snprintf(line, sizeof(line), "座位%d  %s", v->actor_seat_1based, v->hint_passive);
    display_text_ui_centered(176, line, 1, COLOR_CYAN, COLOR_NAVY);

    if (v->fold_enabled) {
        snprintf(line, sizeof(line), "弃牌  %s", v->hint_aggr);
    } else {
        snprintf(line, sizeof(line), "%s", v->hint_aggr);
    }
    display_text_ui_centered(208, line, 1, COLOR_YELLOW, COLOR_NAVY);

    display_text_ui_centered(244, v->last_line, 1, COLOR_WHITE, COLOR_NAVY);
    display_text_ui_centered(286, "长按退出", 1, COLOR_YELLOW, COLOR_NAVY);
}

void ui_draw(void)
{
    if (s_screen == UI_SCREEN_SETUP) {
        ui_draw_setup();
        return;
    }
    ui_draw_game();
}

void ui_draw_clock(void)
{
    if (s_screen != UI_SCREEN_GAME) {
        return;
    }
    const game_view_t *v = game_view();
    if (v->phase != PHASE_ACTING) {
        return;
    }
    char line[8];
    snprintf(line, sizeof(line), "%02d", v->clock_sec);
    display_text_centered(112, line, 4,
                          v->clock_sec <= 5 ? COLOR_YELLOW : COLOR_WHITE, COLOR_NAVY);
}

void ui_show_setup(void)
{
    s_screen = UI_SCREEN_SETUP;
    ui_draw();
}

void ui_refresh_setup(void)
{
    if (s_screen == UI_SCREEN_SETUP) {
        ui_draw_setup();
    }
}

void ui_enter_local_game(void)
{
    s_screen = UI_SCREEN_GAME;
    ESP_LOGI(TAG, "enter local 9-max dma_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA));
    ui_draw();
    ESP_LOGI(TAG, "local 9-max drawn");
}

ui_screen_t ui_current_screen(void)
{
    return s_screen;
}
