#pragma once

#include <stdbool.h>

typedef enum {
    BTN_PASSIVE = 0,
    BTN_FOLD,
    BTN_AGGRESSIVE,
    BTN_COUNT
} btn_id_t;

typedef enum {
    INPUT_NONE = 0,
    INPUT_SHORT,
    INPUT_LONG
} input_kind_t;

typedef struct {
    btn_id_t btn;
    input_kind_t kind;
} input_event_t;

void input_init(void);
bool input_poll(input_event_t *out);
