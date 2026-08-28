#include "table_snap.h"
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "table";

static table_snap_t s_snap;
static SemaphoreHandle_t s_mu;
static volatile bool s_dirty;

static void copy_utf8(char *dst, size_t dst_sz, const char *src)
{
    if (dst_sz == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_sz) {
        n = dst_sz - 1;
        while (n > 0 && (src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void table_snap_init(void)
{
    if (s_mu == NULL) {
        s_mu = xSemaphoreCreateMutex();
    }
    memset(&s_snap, 0, sizeof(s_snap));
}

bool table_snap_apply_json(const char *json, size_t len)
{
    if (json == NULL || len == 0) {
        return false;
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        ESP_LOGE(TAG, "json parse failed");
        return false;
    }

    table_snap_t next;
    memset(&next, 0, sizeof(next));
    next.valid = true;
    next.table = 1;
    next.button_seat = 1;
    next.shot_clock_sec = SHOT_CLOCK_SEC;

    const cJSON *event_id = cJSON_GetObjectItem(root, "event_id");
    const cJSON *event_name = cJSON_GetObjectItem(root, "event_name");
    const cJSON *table = cJSON_GetObjectItem(root, "table");
    const cJSON *player_count = cJSON_GetObjectItem(root, "player_count");
    const cJSON *button_seat = cJSON_GetObjectItem(root, "button_seat");
    const cJSON *shot = cJSON_GetObjectItem(root, "shot_clock_sec");
    const cJSON *seats = cJSON_GetObjectItem(root, "seats");

    if (cJSON_IsString(event_id)) {
        copy_utf8(next.event_id, sizeof(next.event_id), event_id->valuestring);
    }
    if (cJSON_IsString(event_name)) {
        copy_utf8(next.event_name, sizeof(next.event_name), event_name->valuestring);
    }
    if (cJSON_IsNumber(table)) {
        next.table = table->valueint;
        if (next.table < 1) {
            next.table = 1;
        }
    }
    if (cJSON_IsNumber(button_seat) && button_seat->valueint >= 1 &&
        button_seat->valueint <= SEAT_COUNT) {
        next.button_seat = button_seat->valueint;
    }
    if (cJSON_IsNumber(shot) && shot->valueint > 0) {
        next.shot_clock_sec = shot->valueint;
    }

    if (cJSON_IsArray(seats)) {
        const cJSON *item = NULL;
        cJSON_ArrayForEach(item, seats) {
            const cJSON *seat = cJSON_GetObjectItem(item, "seat");
            const cJSON *name = cJSON_GetObjectItem(item, "name");
            const cJSON *status = cJSON_GetObjectItem(item, "status");
            if (!cJSON_IsNumber(seat)) {
                continue;
            }
            const int idx = seat->valueint - 1;
            if (idx < 0 || idx >= SEAT_COUNT) {
                continue;
            }
            const char *st = cJSON_IsString(status) ? status->valuestring : "seated";
            next.seats[idx].occupied = (strcmp(st, "empty") != 0 && strcmp(st, "bust") != 0);
            if (cJSON_IsString(name)) {
                copy_utf8(next.seats[idx].name, sizeof(next.seats[idx].name), name->valuestring);
            }
            if (next.seats[idx].occupied && next.seats[idx].name[0] == '\0') {
                snprintf(next.seats[idx].name, sizeof(next.seats[idx].name), "S%d", idx + 1);
            }
        }
    }

    if (cJSON_IsNumber(player_count) && player_count->valueint >= 0) {
        next.player_count = player_count->valueint;
    } else {
        for (int i = 0; i < SEAT_COUNT; i++) {
            if (next.seats[i].occupied) {
                next.player_count++;
            }
        }
    }

    cJSON_Delete(root);

    if (s_mu) {
        xSemaphoreTake(s_mu, portMAX_DELAY);
    }
    s_snap = next;
    s_dirty = true;
    if (s_mu) {
        xSemaphoreGive(s_mu);
    }

    ESP_LOGI(TAG, "snap %s table %d players %d",
             next.event_name[0] ? next.event_name : "(no name)",
             next.table, next.player_count);
    return true;
}

const table_snap_t *table_snap_get(void)
{
    return &s_snap;
}

table_snap_t table_snap_copy(void)
{
    table_snap_t copy;
    if (s_mu) {
        xSemaphoreTake(s_mu, portMAX_DELAY);
    }
    copy = s_snap;
    if (s_mu) {
        xSemaphoreGive(s_mu);
    }
    return copy;
}

bool table_snap_take_dirty(void)
{
    const bool dirty = s_dirty;
    s_dirty = false;
    return dirty;
}
