# WTGB Timer

Open-source firmware for a **dealer-operated Texas Hold'em action clock**.

It sits at the table, next to the dealer: physical buttons capture each action, a shot clock runs on the player to act, and a speaker calls the position out loud. It is meant to replace a generic blinds timer on the felt — and to leave behind a complete action log for every seat.

> Chinese overview: [README.zh-CN.md](README.zh-CN.md)

**Status:** desktop prototype on ESP32-S3. One button and a 3.5" ILI9488 panel already run a blinds countdown. The next slice is three action keys on a fixed 9-max table, fully offline.

## Why this exists

A blinds display only answers “what level are we on?”. A dealer console also answers:

- whose turn is it;
- how long they have;
- what they just did (check / call / fold / bet / raise / all-in);
- how many hands each player saw, and how they played them.

Tournament seating and the blind structure still live in a cloud events system. This device **does not become a second source of truth**. It pulls a table snapshot, logs actions, and pushes the log back.

## Hardware (prototype)

| Piece | Notes |
| --- | --- |
| YD-ESP32-S3 (ESP32-S3-N16R8) | 16 MB flash, 8 MB PSRAM. Flash and serial on the **COM** USB-C port. |
| 3.5" ILI9488 SPI TFT | 320×480. Touch left unused in v1. |
| 3× arcade-style buttons | Check/Call, Fold, Bet/Raise. 3.3 V modules only. |
| MAX98357A + 4 Ω speaker | Position callouts. Speaker wires go to the amp `+/-` only. |

See [docs/HARDWARE.md](docs/HARDWARE.md) for pin maps.

## Three buttons are enough — if they are contextual

Texas Hold'em decisions collapse to three legal classes. The missing action is **call**, not a fourth key.

| Button | Dealer label | Logged action |
| --- | --- | --- |
| Passive | Check / Call | `check` with no bet out; `call` when facing a bet |
| Fold | Fold | `fold` (disabled when a check is free) |
| Aggressive | Raise / All-in | `bet` / `raise`; all-in is the same class plus a flag |

Starting a hand after the deal does **not** need a fourth key: while the table is waiting for a deal, any short press starts the UTG clock and records no action.

A longer design note — including streets, heads-up, timeouts, and undo — is in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Firmware layout

```
firmware/          ESP-IDF v5/v6 project (target esp32s3)
docs/              Architecture, hardware, sync API shape
```

Provisioning and event attach are in [docs/CONNECTIVITY.md](docs/CONNECTIVITY.md): the screen shows a QR code; the Internal App scans it, joins Wi-Fi, and binds the device to a live tournament. The three action keys never type a password.

```bash
cd firmware
idf.py set-target esp32s3   # first clone only
idf.py build
idf.py app-flash -p /dev/cu.usbmodemXXXX
idf.py monitor -p /dev/cu.usbmodemXXXX
```

Do not `fullclean` for day-to-day work. Incremental `idf.py build` is the default.

## Roadmap

| Phase | Scope |
| --- | --- |
| P0 | Blinds countdown + one start/pause button (running on the desk) |
| P1 | 9-max, three keys, local JSONL action log, shot clock |
| P2 | Streets, legal-action mask, timeout fold, undo |
| P3 | Recorded position voice via I2S |
| P4 | Wi-Fi: pull seating / blinds, upload logs |
| P5 | Touch UI for buy-in, bust, seat change, table size |

## Open-source boundary

This repository is the **edge device**: firmware, table state machine, audio format, and the sync API *shape*.

It will not contain production database URLs, service-role keys, or real player profiles. Those stay in the private events stack.

## License

[MIT](LICENSE)
