#include "identity.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_random.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "id";
static const char *NS = "wtgb";

static char s_uuid[37];
static char s_pop[33];
static char s_mark[9];
static char s_uri[160];

static void uuid_from_bytes(const uint8_t b[16], char out[37])
{
    snprintf(out, 37,
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
             b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

static void make_uuid_v4(char out[37])
{
    uint8_t b[16];
    esp_fill_random(b, sizeof(b));
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40);
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);
    uuid_from_bytes(b, out);
}

static void make_pop(char out[33])
{
    uint8_t b[16];
    esp_fill_random(b, sizeof(b));
    for (int i = 0; i < 16; i++) {
        snprintf(out + i * 2, 3, "%02x", b[i]);
    }
}

static void refresh_derived(void)
{
    int n = 0;
    for (int i = 0; s_uuid[i] && n < 8; i++) {
        if (s_uuid[i] == '-') {
            continue;
        }
        char c = s_uuid[i];
        if (c >= 'a' && c <= 'f') {
            c = (char)(c - 'a' + 'A');
        }
        s_mark[n++] = c;
    }
    s_mark[8] = '\0';
    snprintf(s_uri, sizeof(s_uri),
             "wtgb-timer://setup?v=1&device=%s&pop=%s", s_uuid, s_pop);
}

void identity_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    nvs_handle_t nv;
    ESP_ERROR_CHECK(nvs_open(NS, NVS_READWRITE, &nv));

    size_t uuid_len = sizeof(s_uuid);
    size_t pop_len = sizeof(s_pop);
    const bool have_uuid = nvs_get_str(nv, "dev_id", s_uuid, &uuid_len) == ESP_OK &&
                           strlen(s_uuid) == 36;
    const bool have_pop = nvs_get_str(nv, "pop", s_pop, &pop_len) == ESP_OK &&
                          strlen(s_pop) == 32;

    if (!have_uuid) {
        make_uuid_v4(s_uuid);
        ESP_ERROR_CHECK(nvs_set_str(nv, "dev_id", s_uuid));
    }
    if (!have_pop) {
        make_pop(s_pop);
        ESP_ERROR_CHECK(nvs_set_str(nv, "pop", s_pop));
    }
    if (!have_uuid || !have_pop) {
        ESP_ERROR_CHECK(nvs_commit(nv));
    }
    nvs_close(nv);

    refresh_derived();
    ESP_LOGI(TAG, "device %s mark %s", s_uuid, s_mark);
    ESP_LOGI(TAG, "setup URI %s", s_uri);
}

const char *identity_device_id(void)
{
    return s_uuid;
}

const char *identity_pop(void)
{
    return s_pop;
}

const char *identity_mark(void)
{
    return s_mark;
}

const char *identity_setup_uri(void)
{
    return s_uri;
}
