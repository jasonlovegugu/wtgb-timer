# WTGB Timer 架构

本文是大版本固件的实现约定。桌面原型（盲注倒计时 + 单键开始/暂停）只证明硬件链路；下面的状态机才是产品。

## 1. 角色划分

```
云端赛事系统          本仓库（边缘终端）         以后的触摸 UI
座位 / 名单 / 盲注  →  拉取快照                 买入、淘汰、挪位
赛果与档案主库      ←  行动日志 JSONL            人数从 9 变到 6
                      一手状态机
                      思考钟 + 语音点名
                      三颗行动键
```

终端可以离线打完一场**模拟局**。一旦接入真实门店赛事，座位与盲注以云端为准，终端不得私自改级别或改名单后当成权威。

## 2. 三键语义

GPIO 规划见 [HARDWARE.md](HARDWARE.md)。

| 键 | 显示 | 规则 |
| --- | --- | --- |
| 被动 | Check / Call | `to_call == 0` → 记录 `check`；否则记录 `call` |
| 放弃 | Fold | `to_call == 0` 时禁用（或允许但发牌员不应使用） |
| 进攻 | Raise / All-in | `to_call == 0` → `bet`；否则 `raise`。P1 不采集筹码量；长按进攻键可记 `allin=true` |

发牌完成、尚未开钟：

- 状态 `WAITING_DEAL`
- **任意短按** → 进入 `PREFLOP`，当前行动位 = 枪口（UTG），启动思考钟，播报「枪口位，请说话」
- **不写行动记录**

一手结束（只剩一人未弃，或河牌行动关闭进入摊牌）→ 回到 `WAITING_DEAL`，庄位右移一位（P2 才转庄；P1 可先固定座 1 为庄以便调试）。

## 3. 必须用状态机，不能「9 人各按一次」

同一条街里，加注会让行动**绕圈**。过牌再加注（check-raise）要求同一玩家在同一条街出现两次。P1 即使先简化 UI，内部也要维护：

- `street`: preflop / flop / turn / river / showdown
- `button_seat`
- `actor_seat`
- 每位：`folded` / `allin` / `in_hand` / `chips_in_street`
- `current_bet`、`last_aggressor`

P1 范围（先能采集）：

- 固定 9 人，全员有筹码、无人缺席
- 只打 **preflop 一轮到行动关闭** 也可以先落地（翻牌以后 P2 再开）
- 本地 JSONL + 屏上每位的 check / fold / raise 计数

推荐 P1 就包含「街内绕圈」，否则 check-raise 和 3-bet 的数据是错的。翻/转/河可以 P2 再做。

## 4. 德州情况与处理

| 情况 | 阶段 | 处理 |
| --- | --- | --- |
| Call 与 Check | P1 | 同一物理键，靠 `to_call` 分支 |
| Bet / Raise / All-in | P1 | 类型分开记；金额以后补 |
| 街内多次行动 | P1 | 行动指针绕圈 |
| check-raise | P1 | 自然出现 |
| 盲注与 UTG | P1 | Preflop 从 UTG 开钟，SB/BB 已「投入盲注」但不先行动 |
| 翻/转/河谁先动 | P2 | 庄左侧第一个仍在牌局中的人 |
| Heads-up | P2 | Preflop 由 SB（通常即庄）先动；不要播报 UTG |
| 全下后无决策 | P2 | 不再给该座开钟；若无人可行动则发公共牌到摊牌 |
| 思考超时 | P2 | 记录 `timeout_fold`，推进下一座 |
| 发牌员按错 | P1 | 长按 Fold = 撤销上一条行动并重开该座的钟；喇叭两声提示 |
| Walk（全弃到 BB） | P1 | 行动关闭且只剩一人 → 结束该手，不发翻牌 |
| Straddle / 缺席 / 死盲 | P5 | 触摸桌面 |
| 买入、淘汰、换座、9→6 | P5 | 触摸桌面；键只负责当前行动 |

## 5. 固件模块

不要把状态机继续堆进单个 `main.c`。P1 起按文件切开：

| 模块 | 职责 |
| --- | --- |
| `hal_input` | 去抖、短按/长按、键位 |
| `hal_display` | ILI9488 绘制 |
| `hal_audio` | I2S → MAX98357A |
| `game_table` | 座位数、座位→player_id、庄 |
| `game_hand` | 一手状态机、合法动作、推进 `actor_seat` |
| `shot_clock` | 当前行动位倒计时 |
| `voice` | 预录 wav：「UTG / UTG+1 / … / BB」+「请行动」 |
| `ui` | 位置名、剩余秒、合法键高亮、本场计数 |
| `action_log` | 追加 JSONL 到 NVS 或 SPIFFS |
| `sync` | P1 为假数据；P4 实现 HTTP/WebSocket |

`app_main` 只做组装：初始化外设，把按键事件喂给 `game_hand`，再驱动 UI / 钟 / 语音 / 日志。

## 6. 行动日志（P1）

一行一个事件，UTF-8 JSONL。字段保持稳定，方便以后上传。

```json
{
  "ts_ms": 0,
  "hand_id": 1,
  "street": "preflop",
  "seat": 3,
  "position": "UTG+1",
  "player_id": "local-seat-3",
  "action": "fold",
  "allin": false,
  "to_call": 200,
  "source": "button"
}
```

`action` 枚举：`check` | `call` | `bet` | `raise` | `fold` | `timeout_fold` | `hand_start` | `hand_end`。

设备侧可按 `player_id` 聚合：hands / check / call / fold / bet / raise / allin。P1 的 `player_id` 用 `local-seat-N`；P4 换成云端选手 id。

## 7. 语音（P3）

不用云端 TTS（延迟和断网）。把中文词条预录成 16-bit PCM，放在 SPIFFS：

- 位置：枪口、UTG+1、MP、LJ、HJ、CO、按钮、小盲、大盲
- 后缀：「请说话」「请行动」
- 系统：「时间到」「摊牌」「发牌」

P1 可以先在串口打出将要播报的文本，喇叭稍后接。

## 8. 与云端的接口形状

配网、扫码、拉正在进行的赛事：见 [CONNECTIVITY.md](CONNECTIVITY.md)。

终端只依赖三件事（主机名与密钥不进仓库）：

1. 配网：BLE 收下发的 SSID/密码（第一次）；已上网后不再走 BLE。
2. `GET` 本桌 snapshot → 座位、player_id、昵称、盲注级、思考时限、时间轴锚点。
3. `POST` 本桌 actions → JSONL 批次，带幂等键。

电视是只读大屏；本设备是一机一桌的采集器。不要复用 display-only 的 `screen_token` 来写行动。

## 9. 明确不做（本仓库）

- 支付、买入收银、奖池结算
- 在固件里编辑完整盲注结构（那是赛事后台的事）
- 同时主控多桌（一机一桌）
- 把生产数据库凭证提交到 GitHub
