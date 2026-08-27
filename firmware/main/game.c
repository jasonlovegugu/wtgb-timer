#include "game.h"
#include "pins.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "game";

typedef enum {
    STREET_PREFLOP = 0,
    STREET_FLOP,
    STREET_TURN,
    STREET_RIVER,
} street_t;

typedef struct {
    bool folded;
    bool acted;
} seat_t;

typedef struct {
    game_phase_t phase;
    street_t street;
    int button_seat;
    int actor_seat;
    int last_aggressor;
    bool facing_bet;
    int hand_id;
    int clock_sec;
    seat_t seats[SEAT_COUNT];
    char last_line[48];
} game_t;

static game_t s_g;
static game_t s_undo[UNDO_STACK];
static int s_undo_n;
static game_view_t s_view;

static const char *STREET_EN[] = {"preflop", "flop", "turn", "river"};
static const char *STREET_ZH[] = {"翻牌前", "翻牌", "转牌", "河牌"};

static const char *POS_EN[] = {
    "button", "small_blind", "big_blind", "under_the_gun", "utg_plus_one",
    "middle", "lojack", "hijack", "cutoff",
};
static const char *POS_ZH[] = {
    "按钮位", "小盲注", "大盲注", "枪口位", "枪口加一",
    "中间位", "低劫持", "劫持位", "关煞位",
};

static int seat_rel(int seat)
{
    return (seat - s_g.button_seat + SEAT_COUNT) % SEAT_COUNT;
}

static const char *position_en(int seat)
{
    return POS_EN[seat_rel(seat)];
}

static const char *position_zh(int seat)
{
    return POS_ZH[seat_rel(seat)];
}

static int pot_count(void)
{
    int n = 0;
    for (int i = 0; i < SEAT_COUNT; i++) {
        if (!s_g.seats[i].folded) {
            n++;
        }
    }
    return n;
}

static int next_actor(int from)
{
    for (int k = 1; k <= SEAT_COUNT; k++) {
        const int s = (from + k) % SEAT_COUNT;
        if (!s_g.seats[s].folded) {
            return s;
        }
    }
    return from;
}

static int first_postflop_actor(void)
{
    return next_actor(s_g.button_seat);
}

static bool all_checked(void)
{
    if (s_g.facing_bet) {
        return false;
    }
    for (int i = 0; i < SEAT_COUNT; i++) {
        if (!s_g.seats[i].folded && !s_g.seats[i].acted) {
            return false;
        }
    }
    return true;
}

static void reset_street_flags(void)
{
    s_g.facing_bet = false;
    s_g.last_aggressor = -1;
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].acted = false;
    }
}

static void reset_clock(void)
{
    s_g.clock_sec = SHOT_CLOCK_SEC;
}

static void push_undo(void)
{
    if (s_undo_n == UNDO_STACK) {
        memmove(&s_undo[0], &s_undo[1], sizeof(game_t) * (UNDO_STACK - 1));
        s_undo_n--;
    }
    s_undo[s_undo_n++] = s_g;
}

static void log_action(int seat, const char *action)
{
    ESP_LOGI(TAG, "{\"hand\":%d,\"street\":\"%s\",\"seat\":%d,\"pos\":\"%s\",\"action\":\"%s\"}",
             s_g.hand_id, STREET_EN[s_g.street], seat + 1, position_en(seat), action);
}

static void end_hand(const char *why)
{
    snprintf(s_g.last_line, sizeof(s_g.last_line), "一手结束 %s", why);
    ESP_LOGI(TAG, "hand %d end: %s", s_g.hand_id, why);
    s_g.phase = PHASE_WAIT_DEAL;
    s_g.button_seat = (s_g.button_seat + 1) % SEAT_COUNT;
    s_g.clock_sec = 0;
}

static void close_street(void)
{
    if (pot_count() <= 1) {
        end_hand("获胜");
        return;
    }
    if (s_g.street == STREET_RIVER) {
        end_hand("摊牌");
        return;
    }
    s_g.street++;
    reset_street_flags();
    s_g.actor_seat = first_postflop_actor();
    reset_clock();
    snprintf(s_g.last_line, sizeof(s_g.last_line), "%s", STREET_ZH[s_g.street]);
    ESP_LOGI(TAG, "street -> %s actor %s", STREET_EN[s_g.street], position_en(s_g.actor_seat));
}

static void after_passive_or_fold(void)
{
    if (pot_count() <= 1) {
        end_hand("获胜");
        return;
    }
    if (!s_g.facing_bet && all_checked()) {
        close_street();
        return;
    }
    const int nxt = next_actor(s_g.actor_seat);
    if (s_g.facing_bet && nxt == s_g.last_aggressor) {
        close_street();
        return;
    }
    s_g.actor_seat = nxt;
    reset_clock();
}

void game_init(void)
{
    memset(&s_g, 0, sizeof(s_g));
    s_g.phase = PHASE_WAIT_DEAL;
    s_g.last_aggressor = -1;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "等待发牌");
}

void game_start_hand(void)
{
    if (s_g.phase != PHASE_WAIT_DEAL) {
        return;
    }
    push_undo();
    s_g.hand_id++;
    s_g.phase = PHASE_ACTING;
    s_g.street = STREET_PREFLOP;
    reset_street_flags();
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].folded = false;
    }
    s_g.actor_seat = (s_g.button_seat + 3) % SEAT_COUNT; /* 枪口位 */
    reset_clock();
    snprintf(s_g.last_line, sizeof(s_g.last_line), "%s开始", position_zh(s_g.actor_seat));
    log_action(s_g.actor_seat, "hand_start");
}

bool game_apply_passive(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return false;
    }
    push_undo();
    const int seat = s_g.actor_seat;
    const char *act = s_g.facing_bet ? "call" : "check";
    s_g.seats[seat].acted = true;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "座位%d %s", seat + 1,
             s_g.facing_bet ? "跟注" : "过牌");
    log_action(seat, act);
    after_passive_or_fold();
    return true;
}

bool game_apply_fold(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return false;
    }
    if (!s_g.facing_bet) {
        return false;
    }
    push_undo();
    const int seat = s_g.actor_seat;
    s_g.seats[seat].folded = true;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "座位%d 弃牌", seat + 1);
    log_action(seat, "fold");
    after_passive_or_fold();
    return true;
}

bool game_apply_aggressive(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return false;
    }
    push_undo();
    const int seat = s_g.actor_seat;
    const char *act = s_g.facing_bet ? "raise" : "bet";
    s_g.facing_bet = true;
    s_g.last_aggressor = seat;
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].acted = false;
    }
    s_g.seats[seat].acted = true;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "座位%d %s", seat + 1,
             strcmp(act, "bet") == 0 ? "下注" : "加注");
    log_action(seat, act);
    s_g.actor_seat = next_actor(seat);
    reset_clock();
    return true;
}

bool game_undo(void)
{
    if (s_undo_n <= 0) {
        return false;
    }
    s_g = s_undo[--s_undo_n];
    snprintf(s_g.last_line, sizeof(s_g.last_line), "撤销");
    ESP_LOGW(TAG, "undo -> hand %d %s actor %s", s_g.hand_id,
             s_g.phase == PHASE_WAIT_DEAL ? "wait" : STREET_EN[s_g.street],
             s_g.phase == PHASE_ACTING ? position_en(s_g.actor_seat) : "-");
    return true;
}

void game_clock_tick(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return;
    }
    if (s_g.clock_sec > 0) {
        s_g.clock_sec--;
    }
}

const game_view_t *game_view(void)
{
    s_view.phase = s_g.phase;
    s_view.street = STREET_ZH[s_g.street];
    s_view.position = s_g.phase == PHASE_ACTING ? position_zh(s_g.actor_seat) : "等待发牌";
    s_view.actor_seat_1based = s_g.actor_seat + 1;
    s_view.hand_id = s_g.hand_id;
    s_view.clock_sec = s_g.clock_sec;
    s_view.facing_bet = s_g.facing_bet;
    s_view.can_undo = s_undo_n > 0;
    s_view.fold_enabled = s_g.phase == PHASE_ACTING && s_g.facing_bet;
    s_view.hint_passive = s_g.facing_bet ? "跟注" : "过牌";
    s_view.hint_aggr = s_g.facing_bet ? "加注" : "下注";
    s_view.last_line = s_g.last_line;
    return &s_view;
}
