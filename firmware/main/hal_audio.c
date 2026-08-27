#include "hal_audio.h"
#include "pins.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "audio";

#define SAMPLE_HZ     44100
#define TONE_MS       140

typedef enum {
    TONE_NONE = 0,
    TONE_UNDO,
    TONE_ERROR,
} tone_id_t;

static i2s_chan_handle_t s_tx;
static QueueHandle_t s_q;
static bool s_ok;

static void write_square(int freq_hz, int duration_ms, int amplitude)
{
    const int samples = SAMPLE_HZ * duration_ms / 1000;
    const int period = SAMPLE_HZ / freq_hz;
    const int half = period > 1 ? period / 2 : 1;
    int16_t chunk[256 * 2];
    int produced = 0;
    while (produced < samples) {
        const int n = (samples - produced) > 256 ? 256 : (samples - produced);
        for (int i = 0; i < n; i++) {
            const int16_t level = ((produced + i) / half) % 2 == 0
                                      ? (int16_t)amplitude
                                      : (int16_t)(-amplitude);
            chunk[i * 2] = level;
            chunk[i * 2 + 1] = level;
        }
        size_t written = 0;
        i2s_channel_write(s_tx, chunk, (size_t)n * 2 * sizeof(int16_t),
                          &written, pdMS_TO_TICKS(100));
        produced += n;
    }
}

static void play_undo(void)
{
    write_square(880, TONE_MS, 7000);
    write_square(554, TONE_MS + 40, 7000);
    write_square(440, 40, 0);
}

static void play_error(void)
{
    write_square(220, 180, 5000);
    write_square(220, 40, 0);
}

static void audio_task(void *arg)
{
    (void)arg;
    tone_id_t tone;
    while (xQueueReceive(s_q, &tone, portMAX_DELAY) == pdTRUE) {
        if (!s_ok) {
            continue;
        }
        if (tone == TONE_UNDO) {
            play_undo();
        } else if (tone == TONE_ERROR) {
            play_error();
        }
    }
}

void audio_init(void)
{
    s_q = xQueueCreate(4, sizeof(tone_id_t));
    const i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed: %s", esp_err_to_name(err));
        return;
    }

    const i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_I2S_BCLK,
            .ws = PIN_I2S_WS,
            .dout = PIN_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    err = i2s_channel_init_std_mode(s_tx, &std_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s std init failed: %s", esp_err_to_name(err));
        return;
    }
    err = i2s_channel_enable(s_tx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s enable failed: %s", esp_err_to_name(err));
        return;
    }
    s_ok = true;
    xTaskCreate(audio_task, "audio", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "MAX98357A I2S BCLK=%d WS=%d DIN=%d", PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT);
}

static void enqueue(tone_id_t tone)
{
    if (!s_q) {
        return;
    }
    xQueueSend(s_q, &tone, 0);
}

void audio_play_undo(void)
{
    enqueue(TONE_UNDO);
}

void audio_play_error(void)
{
    enqueue(TONE_ERROR);
}
