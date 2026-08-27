#include "hal_input.h"
#include "pins.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "input";

static const int PIN_OF[BTN_COUNT] = {
    PIN_BTN_PASSIVE,
    PIN_BTN_FOLD,
    PIN_BTN_AGGRESSIVE,
};

typedef struct {
    int last_stable;
    int pending;
    int same_count;
    int64_t down_us;
    bool long_fired;
} btn_track_t;

static btn_track_t s_btn[BTN_COUNT];

void input_init(void)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << PIN_BTN_PASSIVE) |
                        (1ULL << PIN_BTN_FOLD) |
                        (1ULL << PIN_BTN_AGGRESSIVE),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    for (int i = 0; i < BTN_COUNT; i++) {
        s_btn[i].last_stable = 1;
        s_btn[i].pending = 1;
        s_btn[i].same_count = 3;
        s_btn[i].down_us = 0;
        s_btn[i].long_fired = false;
        ESP_LOGI(TAG, "GPIO%d idle=%d", PIN_OF[i], gpio_get_level(PIN_OF[i]));
    }
}

bool input_poll(input_event_t *out)
{
    out->kind = INPUT_NONE;
    const int64_t now = esp_timer_get_time();

    for (int i = 0; i < BTN_COUNT; i++) {
        btn_track_t *t = &s_btn[i];
        const int raw = gpio_get_level(PIN_OF[i]);
        if (raw == t->pending) {
            if (t->same_count < 3) {
                t->same_count++;
            }
        } else {
            t->pending = raw;
            t->same_count = 1;
        }
        if (t->same_count < 3) {
            continue;
        }

        if (raw != t->last_stable) {
            t->last_stable = raw;
            if (raw == 0) {
                t->down_us = now;
                t->long_fired = false;
            } else if (!t->long_fired && t->down_us > 0) {
                const int held_ms = (int)((now - t->down_us) / 1000);
                t->down_us = 0;
                if (held_ms >= 40) {
                    out->btn = (btn_id_t)i;
                    out->kind = INPUT_SHORT;
                    ESP_LOGI(TAG, "short GPIO%d %dms", PIN_OF[i], held_ms);
                    return true;
                }
            } else {
                t->down_us = 0;
            }
        } else if (raw == 0 && !t->long_fired && t->down_us > 0) {
            const int held_ms = (int)((now - t->down_us) / 1000);
            if (held_ms >= LONG_PRESS_MS) {
                t->long_fired = true;
                out->btn = (btn_id_t)i;
                out->kind = INPUT_LONG;
                ESP_LOGI(TAG, "long GPIO%d", PIN_OF[i]);
                return true;
            }
        }
    }
    return false;
}
