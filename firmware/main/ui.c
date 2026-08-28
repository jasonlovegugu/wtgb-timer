#include "ui.h"
#include "game.h"
#include "identity.h"
#include "hal_display.h"
#include "net_prov.h"
#include "table_snap.h"
#include "pins.h"
#include "qrcodegen.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_err.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui";
static ui_screen_t s_screen = UI_SCREEN_SETUP;

#define UI_LEFT_W   248
#define UI_TOP_H    26
#define UI_SEAT_H   28
#define UI_CLOCK_X  268
#define UI_CLOCK_Y  52
#define UI_FOOT_H   24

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

    if (net_prov_show_qr()) {
        display_text_ui_centered(8, "计时器", 1, COLOR_CYAN, COLOR_NAVY);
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
        display_text_ui(8, 8, "已联网", 1, COLOR_CYAN, COLOR_NAVY);
        if (net_prov_ip()[0]) {
            const int ip_w = (int)strlen(net_prov_ip()) * 12;
            display_text(LCD_H_RES - 8 - ip_w, 8, net_prov_ip(), 2, COLOR_WHITE, COLOR_NAVY);
        }
        snprintf(line, sizeof(line), "TMR-%s", identity_mark());
        display_text(8, 40, line, 2, COLOR_YELLOW, COLOR_NAVY);
        display_text_ui(8, 88, "等待赛事", 1, COLOR_WHITE, COLOR_NAVY);
        display_text_ui(8, LCD_V_RES - 24, "短按进入", 1, COLOR_CYAN, COLOR_NAVY);
        return;
    }

    display_text_ui_centered(120, "正在连接", 2, COLOR_YELLOW, COLOR_NAVY);
    display_text_ui_centered(200, "短按进入", 1, COLOR_WHITE, COLOR_NAVY);
}

static void draw_top_bar(const table_snap_t *snap, const game_view_t *v)
{
    display_fill_rect(0, 0, LCD_H_RES, UI_TOP_H, COLOR_NAVY);
    const char *title = (snap->valid && snap->event_name[0]) ? snap->event_name : "本地九人桌";
    display_text_ui_fit(8, 4, 280, title, 1, COLOR_CYAN, COLOR_NAVY);

    char right[24];
    if (snap->valid) {
        snprintf(right, sizeof(right), "T%d %d人", snap->table, snap->player_count);
    } else {
        snprintf(right, sizeof(right), "H%d", v->hand_id);
    }
    const int rw = display_text_ui_width(right, 1);
    display_text_ui(LCD_H_RES - 8 - rw, 4, right, 1, COLOR_YELLOW, COLOR_NAVY);
}

static void draw_seat_list(const table_snap_t *snap, const game_view_t *v)
{
    for (int i = 0; i < SEAT_COUNT; i++) {
        const int y = UI_TOP_H + i * UI_SEAT_H;
        const bool occupied = (v->phase == PHASE_WAIT_DEAL)
                                  ? (snap->valid ? snap->seats[i].occupied : true)
                                  : game_seat_occupied(i);
        const bool actor = v->phase == PHASE_ACTING && (i + 1) == v->actor_seat_1based;
        if (actor) {
            display_fill_rect(0, y, 4, UI_SEAT_H - 2, COLOR_YELLOW);
        }
        char line[40];
        if (!occupied) {
            snprintf(line, sizeof(line), "%d --", i + 1);
            display_text_ui_fit(10, y + 4, UI_LEFT_W - 16, line, 1, COLOR_CYAN, COLOR_NAVY);
            continue;
        }
        const char *name = (snap->valid && snap->seats[i].name[0]) ? snap->seats[i].name : "";
        const char *pos = game_seat_position(i);
        if (name[0] && pos[0]) {
            snprintf(line, sizeof(line), "%d %s", i + 1, name);
        } else if (name[0]) {
            snprintf(line, sizeof(line), "%d %s", i + 1, name);
        } else {
            snprintf(line, sizeof(line), "%d", i + 1);
        }
        const uint16_t fg = actor ? COLOR_YELLOW : COLOR_WHITE;
        display_text_ui_fit(10, y + 4, UI_LEFT_W - 90, line, 1, fg, COLOR_NAVY);
        if (v->phase == PHASE_ACTING && game_seat_folded(i)) {
            display_text_ui(UI_LEFT_W - 40, y + 4, "弃", 1, COLOR_YELLOW, COLOR_NAVY);
        } else if (v->phase == PHASE_ACTING && game_seat_allin(i)) {
            display_text_ui(UI_LEFT_W - 40, y + 4, "全", 1, COLOR_YELLOW, COLOR_NAVY);
        } else if (pos[0]) {
            display_text_ui_fit(UI_LEFT_W - 78, y + 4, 74, pos, 1,
                                actor ? COLOR_YELLOW : COLOR_CYAN, COLOR_NAVY);
        }
    }
}

static void draw_clock(const game_view_t *v)
{
    char line[8];
    snprintf(line, sizeof(line), "%02d", v->clock_sec);
    display_fill_rect(UI_CLOCK_X, UI_CLOCK_Y, LCD_H_RES - UI_CLOCK_X, 56, COLOR_NAVY);
    display_text(UI_CLOCK_X, UI_CLOCK_Y, line, 6,
                 v->clock_sec <= 5 ? COLOR_YELLOW : COLOR_WHITE, COLOR_NAVY);
}

static void draw_action_content(const table_snap_t *snap, const game_view_t *v)
{
    char line[48];
    draw_seat_list(snap, v);

    display_text_ui_fit(UI_CLOCK_X, UI_TOP_H + 4, LCD_H_RES - UI_CLOCK_X - 8,
                        v->phase == PHASE_ACTING ? v->street : "等待发牌",
                        1, COLOR_CYAN, COLOR_NAVY);

    if (v->phase == PHASE_ACTING) {
        draw_clock(v);
        display_text_ui_fit(UI_CLOCK_X, 116, LCD_H_RES - UI_CLOCK_X - 8,
                            v->position, 1, COLOR_WHITE, COLOR_NAVY);
        if (v->actor_name[0]) {
            display_text_ui_fit(UI_CLOCK_X, 140, LCD_H_RES - UI_CLOCK_X - 8,
                                v->actor_name, 1, COLOR_YELLOW, COLOR_NAVY);
        }
        display_text_ui(UI_CLOCK_X, 200, "弃牌", 1, COLOR_WHITE, COLOR_NAVY);
        display_text_ui(UI_CLOCK_X, 220, v->hint_passive, 1, COLOR_CYAN, COLOR_NAVY);
        display_text_ui(UI_CLOCK_X, 240, v->hint_allin, 1, COLOR_YELLOW, COLOR_NAVY);
    } else {
        display_text_ui(UI_CLOCK_X, 80, "短按开始", 1, COLOR_WHITE, COLOR_NAVY);
        snprintf(line, sizeof(line), "第%d手", v->hand_id);
        display_text_ui(UI_CLOCK_X, 108, line, 1, COLOR_CYAN, COLOR_NAVY);
    }

    display_text_ui_fit(8, LCD_V_RES - UI_FOOT_H + 2, UI_LEFT_W - 16, v->last_line, 1,
                        COLOR_WHITE, COLOR_NAVY);
    display_text_ui(LCD_H_RES - display_text_ui_width("长按退出", 1) - 8,
                    LCD_V_RES - UI_FOOT_H + 2, "长按退出", 1, COLOR_YELLOW, COLOR_NAVY);
}

static void fill_action_regions(void)
{
    const int body_h = LCD_V_RES - UI_TOP_H - UI_FOOT_H;
    display_fill_rect(0, UI_TOP_H, UI_LEFT_W, body_h, COLOR_NAVY);
    display_fill_rect(UI_CLOCK_X, UI_TOP_H, LCD_H_RES - UI_CLOCK_X, body_h, COLOR_NAVY);
    display_fill_rect(0, LCD_V_RES - UI_FOOT_H, LCD_H_RES, UI_FOOT_H, COLOR_NAVY);
}

static void ui_draw_game(void)
{
    const game_view_t *v = game_view();
    const table_snap_t snap = table_snap_copy();
    display_fill(COLOR_NAVY);
    draw_top_bar(&snap, v);
    draw_action_content(&snap, v);
}

void ui_redraw_action(void)
{
    if (s_screen != UI_SCREEN_GAME) {
        ui_draw();
        return;
    }
    const game_view_t *v = game_view();
    const table_snap_t snap = table_snap_copy();
    fill_action_regions();
    draw_action_content(&snap, v);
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
    draw_clock(v);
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
    ESP_LOGI(TAG, "enter table dma_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA));
    ui_draw();
}

void ui_poll_table(void)
{
    if (!table_snap_take_dirty()) {
        return;
    }
    game_note_table_update();
    if (s_screen == UI_SCREEN_SETUP && table_snap_get()->valid) {
        s_screen = UI_SCREEN_GAME;
    }
    ui_draw();
}

ui_screen_t ui_current_screen(void)
{
    return s_screen;
}
