#include "game.h"
#include "table_snap.h"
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
    bool allin;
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
    bool occupied[SEAT_COUNT];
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

static int live_count(void)
{
    int n = 0;
    for (int i = 0; i < SEAT_COUNT; i++) {
        if (s_g.occupied[i]) {
            n++;
        }
    }
    return n;
}

static int next_occupied(int from)
{
    for (int k = 1; k <= SEAT_COUNT; k++) {
        const int s = (from + k) % SEAT_COUNT;
        if (s_g.occupied[s]) {
            return s;
        }
    }
    return from;
}

static void snap_button_to_occupied(void)
{
    if (live_count() <= 0) {
        return;
    }
    if (!s_g.occupied[s_g.button_seat]) {
        s_g.button_seat = next_occupied(s_g.button_seat);
    }
}

static int live_index(int seat)
{
    int idx = 0;
    int s = s_g.button_seat;
    for (int i = 0; i < SEAT_COUNT; i++) {
        if (s_g.occupied[s]) {
            if (s == seat) {
                return idx;
            }
            idx++;
        }
        s = (s + 1) % SEAT_COUNT;
    }
    return 0;
}

static int bb_seat(void)
{
    if (live_count() <= 2) {
        return next_occupied(s_g.button_seat);
    }
    return next_occupied(next_occupied(s_g.button_seat));
}

static int first_preflop_actor(void)
{
    if (live_count() <= 2) {
        return s_g.button_seat;
    }
    return next_occupied(bb_seat());
}

static const char *seat_name(int seat)
{
    const table_snap_t *snap = table_snap_get();
    if (snap->valid && snap->seats[seat].name[0]) {
        return snap->seats[seat].name;
    }
    return NULL;
}

static int seat_rel(int seat)
{
    return live_index(seat);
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
        if (!s_g.seats[s].folded && !s_g.seats[s].allin) {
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
        if (!s_g.seats[i].folded && !s_g.seats[i].allin && !s_g.seats[i].acted) {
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
        s_g.seats[i].acted = s_g.seats[i].allin;
    }
}

static void reset_clock(void)
{
    const table_snap_t *snap = table_snap_get();
    s_g.clock_sec = (snap->valid && snap->shot_clock_sec > 0)
                        ? snap->shot_clock_sec
                        : SHOT_CLOCK_SEC;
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
    s_g.clock_sec = 0;
    const table_snap_t *snap = table_snap_get();
    if (snap->valid) {
        for (int i = 0; i < SEAT_COUNT; i++) {
            s_g.occupied[i] = snap->seats[i].occupied;
        }
    }
    snap_button_to_occupied();
    s_g.button_seat = next_occupied(s_g.button_seat);
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].folded = !s_g.occupied[i];
        s_g.seats[i].acted = false;
        s_g.seats[i].allin = false;
    }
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

static void after_action(void)
{
    if (pot_count() <= 1) {
        end_hand("获胜");
        return;
    }
    int can_act = 0;
    for (int i = 0; i < SEAT_COUNT; i++) {
        if (!s_g.seats[i].folded && !s_g.seats[i].allin) {
            can_act++;
        }
    }
    if (can_act <= 0) {
        end_hand("全下");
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
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.occupied[i] = true;
    }
    snprintf(s_g.last_line, sizeof(s_g.last_line), "等待发牌");
}

void game_note_table_update(void)
{
    const table_snap_t *snap = table_snap_get();
    if (!snap->valid) {
        return;
    }
    if (s_g.phase != PHASE_WAIT_DEAL) {
        ESP_LOGI(TAG, "snap queued for next deal players %d", snap->player_count);
        return;
    }
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.occupied[i] = snap->seats[i].occupied;
        s_g.seats[i].folded = !s_g.occupied[i];
        s_g.seats[i].acted = false;
        s_g.seats[i].allin = false;
    }
    if (s_g.hand_id == 0) {
        s_g.button_seat = (snap->button_seat - 1 + SEAT_COUNT) % SEAT_COUNT;
    }
    snap_button_to_occupied();
    snprintf(s_g.last_line, sizeof(s_g.last_line), "等待发牌");
    ESP_LOGI(TAG, "table %d players %d button %d",
             snap->table, snap->player_count, s_g.button_seat + 1);
}

bool game_seat_occupied(int seat0)
{
    if (seat0 < 0 || seat0 >= SEAT_COUNT) {
        return false;
    }
    return s_g.occupied[seat0];
}

bool game_seat_folded(int seat0)
{
    if (seat0 < 0 || seat0 >= SEAT_COUNT) {
        return true;
    }
    return s_g.seats[seat0].folded;
}

bool game_seat_allin(int seat0)
{
    if (seat0 < 0 || seat0 >= SEAT_COUNT) {
        return false;
    }
    return s_g.seats[seat0].allin;
}

const char *game_seat_position(int seat0)
{
    if (seat0 < 0 || seat0 >= SEAT_COUNT || !s_g.occupied[seat0]) {
        return "";
    }
    return position_zh(seat0);
}

int game_button_seat_1based(void)
{
    return s_g.button_seat + 1;
}

void game_start_hand(void)
{
    if (s_g.phase != PHASE_WAIT_DEAL) {
        return;
    }
    const table_snap_t *snap = table_snap_get();
    if (snap->valid) {
        for (int i = 0; i < SEAT_COUNT; i++) {
            s_g.occupied[i] = snap->seats[i].occupied;
        }
        if (s_g.hand_id == 0) {
            s_g.button_seat = (snap->button_seat - 1 + SEAT_COUNT) % SEAT_COUNT;
        }
    }
    snap_button_to_occupied();
    const int live = live_count();
    if (live < 2) {
        snprintf(s_g.last_line, sizeof(s_g.last_line), "人数少");
        return;
    }
    push_undo();
    s_g.hand_id++;
    s_g.phase = PHASE_ACTING;
    s_g.street = STREET_PREFLOP;
    reset_street_flags();
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].folded = !s_g.occupied[i];
        s_g.seats[i].allin = false;
        s_g.seats[i].acted = false;
    }
    s_g.actor_seat = first_preflop_actor();
    s_g.facing_bet = true;
    s_g.last_aggressor = bb_seat();
    reset_clock();
    const char *name = seat_name(s_g.actor_seat);
    if (name) {
        snprintf(s_g.last_line, sizeof(s_g.last_line), "%s %s", name, position_zh(s_g.actor_seat));
    } else {
        snprintf(s_g.last_line, sizeof(s_g.last_line), "%s开始", position_zh(s_g.actor_seat));
    }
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
    after_action();
    return true;
}

bool game_apply_fold(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return false;
    }
    push_undo();
    const int seat = s_g.actor_seat;
    s_g.seats[seat].folded = true;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "座位%d 弃牌", seat + 1);
    log_action(seat, "fold");
    after_action();
    return true;
}

bool game_apply_allin(void)
{
    if (s_g.phase != PHASE_ACTING) {
        return false;
    }
    push_undo();
    const int seat = s_g.actor_seat;
    s_g.facing_bet = true;
    s_g.last_aggressor = seat;
    for (int i = 0; i < SEAT_COUNT; i++) {
        s_g.seats[i].acted = s_g.seats[i].allin;
    }
    s_g.seats[seat].allin = true;
    s_g.seats[seat].acted = true;
    snprintf(s_g.last_line, sizeof(s_g.last_line), "座位%d 全下", seat + 1);
    log_action(seat, "allin");
    after_action();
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
    s_view.actor_name = s_g.phase == PHASE_ACTING ? seat_name(s_g.actor_seat) : NULL;
    if (s_view.actor_name == NULL) {
        s_view.actor_name = "";
    }
    s_view.actor_seat_1based = s_g.actor_seat + 1;
    s_view.hand_id = s_g.hand_id;
    s_view.clock_sec = s_g.clock_sec;
    s_view.facing_bet = s_g.facing_bet;
    s_view.can_undo = s_undo_n > 0;
    s_view.fold_enabled = s_g.phase == PHASE_ACTING;
    s_view.hint_passive = s_g.facing_bet ? "跟注" : "过牌";
    s_view.hint_allin = "全下";
    s_view.last_line = s_g.last_line;
    return &s_view;
}
