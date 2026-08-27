#pragma once

#include <stdbool.h>

typedef enum {
    PHASE_WAIT_DEAL = 0,
    PHASE_ACTING,
} game_phase_t;

typedef struct {
    game_phase_t phase;
    const char *street;
    const char *position;
    int actor_seat_1based;
    int hand_id;
    int clock_sec;
    bool facing_bet;
    bool can_undo;
    bool fold_enabled;
    const char *hint_passive;
    const char *hint_aggr;
    const char *last_line;
} game_view_t;

void game_init(void);
const game_view_t *game_view(void);

void game_start_hand(void);
bool game_apply_passive(void);
bool game_apply_fold(void);
bool game_apply_aggressive(void);
bool game_undo(void);
void game_clock_tick(void);
