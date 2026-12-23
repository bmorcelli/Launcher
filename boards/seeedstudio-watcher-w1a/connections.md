Seeed Studio SenseCAP Watcher W1-A: ESP32-S3 (8MB octal PSRAM), 32MB QIO
flash, 1.45" round 412x412 touchscreen, knob, Himax HX6538 AI chip with
OV5647 camera, ES8311/ES7243 audio, RGB LED, microSD, 400mAh backup battery.

Pinout from Seeed's BSP, `SenseCAP-Watcher-Firmware/components/sensecap-watcher`
(`include/sensecap-watcher.h`, `sensecap-watcher.c`); touch protocol from
Espressif's `esp_lcd_touch_spd2010`.
Wiki: https://wiki.seeedstudio.com/watcher/
Schematic: https://github.com/Seeed-Studio/OSHW-SenseCAP-Watcher

## Display -- SPD2010 on QSPI
| Signal | GPIO |
| ---    | :---: |
| CS     | 45 |
| SCLK   | 7 |
| D0     | 9 |
| D1     | 1 |
| D2     | 14 |
| D3     | 13 |
| BL     | 8 (PWM, active high) |
| RST    | none -- the panel resets with its rail (expander P1.1) |

- Arduino_GFX `Arduino_SPD2010` (driver 45) on `Arduino_ESP32QSPI`, SPI mode
  3, 40MHz as the BSP.
- That driver has no MADCTL rotation, and the SPD2010 wants column windows
  aligned to 4 pixels, so `USE_CANVAS` draws into a full-frame PSRAM canvas
  that rotates in software and always flushes whole frames.
- Fully round glass: `ROUND_EDGE_SIZE=206` (the radius).

## Touch -- SPD2010 @ 0x53, own I2C bus (SDA 39 / SCL 38)
- `TOUCH_CTRL_SPD2010` in `src/hal/inputs/touch.cpp`, polled. INT is on
  expander P0.5 and unused. No reset line (shared with the panel rail).
- The SwapXY/MirrorX/MirrorY table in `interface.cpp` follows Arduino_GFX's
  clockwise rotations; only rotation 0 is the BSP's own orientation.

## IO expander -- PCA9535 @ 0x21 on I2C (SDA 47 / SCL 48), INT on GPIO2
| Pin | Function | Launcher |
| --- | --- | --- |
| P0.0 | Charger CHRG (high = charging, per the BSP) | `isCharging()` |
| P0.1 | Charger STDBY | input |
| P0.2 | VBUS detect | input |
| P0.3 | Knob button (active low) | Sel / Esc |
| P0.4 | SD card detect | input |
| P0.5 | Touch INT | input |
| P0.6 | HX6538 SPI sync | input |
| P0.7 | HX6538 reset | input |
| P1.0 | SD card power | on |
| P1.1 | LCD power | on |
| P1.2 | System power latch | on; released by `powerOff()` |
| P1.3 | AI chip power | on (keeps it from loading the SD bus) |
| P1.4 | Codec / speaker amp power | off |
| P1.5 | Battery present (low = present) | input |
| P1.6 | Grove power | on |
| P1.7 | Battery ADC divider | on |

`_setup_gpio()` follows the BSP: all rails off, system latch on, 100ms, then
the peripheral rails. A warm reset therefore power-cycles the panel and the
SD card.

## Knob
| Part | Source | Launcher |
| --- | --- | --- |
| Encoder A / B | GPIO41 / GPIO42 | Prev / Next (`HAS_ENCODER`) |
| Push | expander P0.3 | released < 600ms = Sel, held 600ms = Esc |

## microSD -- SPI
| Signal | GPIO |
| ---    | :---: |
| SCK  | 4 |
| MOSI | 5 |
| MISO | 6 |
| CS   | 46 |

The HX6538 shares SCK/MOSI/MISO with CS on GPIO21, held high.

## Battery
- GPIO3 through a 62k/20k divider: `ANALOG_BAT_MULTIPLIER=4.1`.
- `powerOff()` cuts every rail and the system latch. On battery the board
  dies there; on USB it deep-sleeps until the expander's INT drops (knob
  press).

## Not used by the Launcher
- HX6538: SPI CS 21, flasher UART TX 17 / RX 18.
- Audio, I2S: MCLK 10, SCLK 11, LRCK 12, DSIN 15, DOUT 16. ES8311 and
  ES7243(E) on the I2C bus at 47/48.
- RTC PCF8563 @ 0x51 on I2C (47/48).
- RGB LED (WS2812): GPIO40.
