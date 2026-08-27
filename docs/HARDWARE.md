# Prototype hardware

Board: **YD-ESP32-S3 2022-V1.3**, module **ESP32-S3-N16R8**.

Use the **COM** USB-C port for serial and flashing. Do not use the USB port for `idf.py monitor`.

Power the prototype from USB. Do not attach a battery pack until the power board is identified.

## LCD (ILI9488 SPI, 320×480)

| LCD | ESP32-S3 |
| --- | --- |
| VDD, BL | 3.3 V (share the rail; both `3V3` header pins are the same net) |
| GND | GND |
| CS | GPIO 10 |
| RST | GPIO 8 |
| D/C | GPIO 9 |
| SOI | GPIO 11 |
| SCK | GPIO 12 |

Leave touch pins (TCK / TCS / TD1 / TD0 / PEN) disconnected in v1.

Never use GPIO 43 / 44 (COM UART) or the USB D+/D− pins.

## Buttons (3.3 V modules, `GND / VCC / OUT`)

Idle high, pressed low. Enable the internal pull-up as a backup.

| Function | GPIO |
| --- | --- |
| Check / Call (passive) | 4 |
| Fold | 5 |
| Bet / Raise (aggressive) | 6 |

Tap `3V3` and `GND` from the breadboard rails, not from extra header pins. One ESP32 `3V3` pin can feed the LCD, backlight, and all three modules.

## Audio (MAX98357A)

Speaker wires go only to the amp `+/-` terminals. Never to ESP32 GPIO.

| MAX98357A | ESP32-S3 |
| --- | --- |
| VIN | 3.3 V or 5 V as marked on the module |
| GND | GND |
| BCLK | GPIO 13 |
| LRC | GPIO 14 |
| DIN | GPIO 21 |
| GAIN | leave as module default |

A two-tone beep plays on **undo** (long-press Fold). Position voice comes later.
