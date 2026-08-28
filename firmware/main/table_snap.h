#pragma once

#include "pins.h"
#include <stdbool.h>
#include <stddef.h>

#define TABLE_EVENT_NAME_MAX  40
#define TABLE_SEAT_NAME_MAX   24

typedef struct {
    bool occupied;
    char name[TABLE_SEAT_NAME_MAX];
} table_seat_t;

typedef struct {
    bool valid;
    char event_id[40];
    char event_name[TABLE_EVENT_NAME_MAX];
    int table;
    int player_count;
    int button_seat; /* 1-based */
    int shot_clock_sec;
    table_seat_t seats[SEAT_COUNT];
} table_snap_t;

void table_snap_init(void);
bool table_snap_apply_json(const char *json, size_t len);
const table_snap_t *table_snap_get(void);
table_snap_t table_snap_copy(void);
bool table_snap_take_dirty(void);
