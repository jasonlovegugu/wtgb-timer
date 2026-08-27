#include "hal_input.h"
#include "hal_display.h"
#include "hal_audio.h"
#include "game.h"
#include "identity.h"
#include "net_prov.h"
#include "ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "main";

#define POLL_MS  20
#define TICK_MS  1000

static void handle_input(const input_event_t *ev)
{
    ESP_LOGI(TAG, "btn=%d kind=%s", (int)ev->btn,
             ev->kind == INPUT_SHORT ? "short" : "long");

    if (ui_current_screen() == UI_SCREEN_SETUP) {
        /* Fold / Bet 脚可能没接，出码页只认已接上的 Check 键。 */
        if (ev->btn == BTN_PASSIVE) {
            ui_enter_local_game();
        }
        return;
    }

    const game_view_t *v = game_view();

    /* 长按 Check（GPIO 4）随时回到出码页，方便反复扫码配网。 */
    if (ev->kind == INPUT_LONG && ev->btn == BTN_PASSIVE) {
        ESP_LOGI(TAG, "long press exit to setup");
        game_init();
        ui_show_setup();
        return;
    }

    if (ev->kind == INPUT_LONG && ev->btn == BTN_FOLD) {
        if (game_undo()) {
            audio_play_undo();
            ESP_LOGW(TAG, "undo");
        } else {
            audio_play_error();
            ESP_LOGW(TAG, "undo empty");
        }
        ui_draw();
        return;
    }

    if (ev->kind != INPUT_SHORT) {
        return;
    }

    if (v->phase == PHASE_WAIT_DEAL) {
        game_start_hand();
        ui_draw();
        return;
    }

    bool ok = false;
    switch (ev->btn) {
    case BTN_PASSIVE:
        ok = game_apply_passive();
        break;
    case BTN_FOLD:
        ok = game_apply_fold();
        break;
    case BTN_AGGRESSIVE:
        ok = game_apply_aggressive();
        break;
    default:
        break;
    }
    if (ok) {
        ui_draw();
    }
}

void app_main(void)
{
    identity_init();
    display_init();
    input_init();
    audio_init();
    game_init();
    net_prov_init();
    ui_show_setup();
    ESP_LOGI(TAG, "BLE name %s. Scan QR with ESP BLE Provisioning.", net_prov_ble_name());
    ESP_LOGI(TAG, "P1 keys: GPIO4 CHECK/CALL  GPIO5 FOLD  GPIO6 BET/RAISE");

    TickType_t last_tick = xTaskGetTickCount();
    net_status_t last_net = net_prov_status();
    char last_ip[16] = {0};
    while (1) {
        input_event_t ev;
        if (input_poll(&ev) && ev.kind != INPUT_NONE) {
            handle_input(&ev);
        }

        if (ui_current_screen() == UI_SCREEN_SETUP) {
            const net_status_t st = net_prov_status();
            const char *ip = net_prov_ip();
            if (st != last_net || strncmp(ip, last_ip, sizeof(last_ip)) != 0) {
                last_net = st;
                strncpy(last_ip, ip, sizeof(last_ip) - 1);
                last_ip[sizeof(last_ip) - 1] = '\0';
                ui_refresh_setup();
            }
        }

        const TickType_t now = xTaskGetTickCount();
        if ((now - last_tick) >= pdMS_TO_TICKS(TICK_MS)) {
            last_tick = now;
            const int prev = game_view()->clock_sec;
            game_clock_tick();
            if (game_view()->clock_sec != prev) {
                ui_draw_clock();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}
