#pragma once

#define PIN_LCD_SCK        12
#define PIN_LCD_MOSI       11
#define PIN_LCD_CS         10
#define PIN_LCD_DC         9
#define PIN_LCD_RST        8

#define PIN_BTN_PASSIVE    4   /* Check / Call */
#define PIN_BTN_FOLD       5
#define PIN_BTN_AGGRESSIVE 6   /* Bet / Raise */

#define PIN_I2S_BCLK       13
#define PIN_I2S_WS         14  /* MAX98357A LRC */
#define PIN_I2S_DOUT       21  /* MAX98357A DIN */

#define LCD_HOST           SPI2_HOST
#define LCD_H_RES          480
#define LCD_V_RES          320
#define LCD_PCLK_HZ        (8 * 1000 * 1000)
#define LCD_STRIP_LINES    20

#define SEAT_COUNT         9
#define SHOT_CLOCK_SEC     20
#define UNDO_STACK         24
#define LONG_PRESS_MS      800
