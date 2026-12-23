# M5Stack Chain Captain

Docs: https://docs.m5stack.com/en/chain/Chain_Captain

## MCU and memory

| Item | Value |
| --- | --- |
| SoC | ESP32-S3R8 |
| Flash | 16 MB |
| PSRAM | 8 MB octal |
| USB | Type-C native USB |

## Display

| Function | Pin |
| --- | --- |
| LCD | 1.54" 240x240 JD9853A (SPI) |
| SCK | G15 |
| MOSI | G16 |
| CS | G45 |
| DC (RS) | G46 |
| Reset | M5IOE1 PYG1 |
| Backlight | M5IOE1 PYG11 (PWM) |
| LCD power | M5IOE1 PYG12 |

The launcher uses M5Unified/M5GFX (`board_M5ChainCaptain`) for board
detection, panel, backlight and power rails.

## Buttons

| Button | Pin | Launcher action |
| --- | --- | --- |
| KEYA (OK) | G1 | Select |
| KEYB (PREV) | G4 | Previous |
| KEYC (NEXT) | G5 | Next |
| KEYB + KEYC | | Escape |
| Power | M5PM1 | Click: on, double click: off |

Download mode: connect USB-C and hold the power button until the green LED
blinks.

## Internal I2C (SDA G3, SCL G2)

| Device | Address |
| --- | --- |
| M5PM1 (PMIC) | 0x6E |
| M5IOE1 (IO expander) | 0x4F |
| ES8311 (codec) | 0x18 |
| BMI270 (IMU) | 0x68 |
| RX8130CE (RTC) | 0x32 |

## Ports

| Port | Pins |
| --- | --- |
| Grove | G6 (yellow), G7 (white) -- used for CardKB (SCL G6, SDA G7) |
| Chain | G18 (TX), G17 (RX) |
| IR | RX G47, TX G48 |

## SD card

None. SD card support is disabled (`DISABLE_SDCARD_ICON`); install
firmware through OTA or the WebUI.
