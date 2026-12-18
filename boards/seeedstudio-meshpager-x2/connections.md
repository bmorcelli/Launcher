Seeed Studio SenseCAP MeshPager X2: ESP32-S3R8 (8MB octal PSRAM), 2.0" IPS
240x320, D-pad, LR2021 LoRa, AG3335 GNSS, ES8311 audio, microSD, 3400mAh
battery.

Pinout from the Seeed wiki (V1.0 schematic) and Meshtastic's
`variants/esp32s3/seeed_mesh_pager_x2` (`variant.h`, `variant.cpp`,
`ChargeMode.cpp`, `platformio.ini`).
Wiki: https://wiki.seeedstudio.com/meshpager_x2_intro/

Flash: the wiki lists a 32MB part (PY25Q256HB), Meshtastic's board JSON
16MB. The env uses the 16MB layout, which works on either.

## Display -- ST7789P3 on SPI (FSPI)
| Signal | GPIO |
| ---    | :---: |
| CS     | 10 |
| MOSI   | 11 |
| SCLK   | 12 |
| DC     | 13 |
| BL     | 46 (PWM, active high) |
| RST    | expander P25 |
| Power  | expander P16 (TFT + backlight rail) |

- Arduino_GFX `Arduino_ST7789` with `TFT_IPS=1` (Meshtastic runs it with
  inverted colors, `LGFX_INVERT_COLOR=true`).
- Native 240x320 portrait, `ROTATION=1` for landscape (Meshtastic's
  `LGFX_ROTATION=1`).

## IO expander -- TCA6424A @ 0x22 on I2C (SDA 17 / SCL 18), INT on GPIO2
| Pin | Function | Launcher |
| --- | --- | --- |
| P00-P03 | Up, Down, Left, Right (active low) | input |
| P04 | Confirm (active low) | input |
| P05 | Return on the first revision, unconnected later | output low |
| P06 | Charger STAT (low = charging) | input, `isCharging()` |
| P07 | SD card detect | input |
| P10 / P11 | GNSS RTC_INT / SLEEP_INT | output low |
| P12 | IMU INT1 | input |
| P14 | VCC_SEN_EN (sensors + audio codecs) | off |
| P15 | VCC_SD_EN | on |
| P16 | VCC_TFT_EN | on |
| P17 / P20 | GNSS VRTC / main power | off |
| P21 | VBAT_ADC_EN | on |
| P22 | AUDIO_PA_EN | off |
| P23 | USB_IN | input |
| P24 | PWR_HOLD (main power latch) | on; released by `powerOff()` |
| P25 | TFT reset | pulsed before `tft->begin()` |
| P26 | LoRa reset | high |
| P27 | GNSS reset | low |

The expander keeps its registers across a CPU reset; `_setup_gpio()`
rewrites all of them (outputs before directions so PWR_HOLD never drops).
Keys are re-read only when INT goes low.

## Buttons
| Key | Source | Launcher |
| --- | --- | --- |
| Left / Right | P02 / P03 | Prev / Next |
| Up / Down | P00 / P01 | Up / Down |
| Confirm | P04 | Sel |
| Return | GPIO0 (BOOT, external pull-up, active low) | Esc |
| Power | GPIO9 (active high) | Esc; wakes from deep sleep |

`HAS_5_BUTTONS` layout. Return was on P05 on the first board revision;
there the power key still works as Esc.

## microSD -- SDMMC 1-bit
| Signal | GPIO |
| ---    | :---: |
| CLK  | 15 |
| CMD  | 14 |
| D0   | 16 |
| Power | expander P15 |
| Detect | expander P07 |

## Battery
- GPIO1 through a 1:2 divider, enabled by expander P21.
  `ANALOG_BAT_MULTIPLIER=2.09` (2 x 1.045, Meshtastic's calibration).
- The cell charges to 4.4V; the shared percentage curve tops out at 4.15V.
- `powerOff()` cuts the rails and releases PWR_HOLD. On battery the board
  dies there; on USB the rails stay up, so it deep-sleeps until GPIO9 goes
  high.

## Not used by the Launcher
- LoRa LR2021 (own SPI bus): SCK 3, MOSI 4, MISO 5, NSS 6 (held high),
  DIO8/IRQ 7, BUSY 8, reset P26.
- GNSS AG3335: TX 43, RX 44, PPS 21.
- Audio, I2S: MCLK 38, SCLK 39, LRCK 40, DOUT 41, DIN 42. ES8311 @ 0x18,
  ES7243E @ 0x14 on I2C1 (SDA 47 / SCL 48).
- Sensors on I2C1: LSM6DSO 0x6A, BMM350 0x15, SPA06-003 0x77.
- RTC YSN8900E @ 0x32 on I2C0, interrupt on GPIO45.
- USB: native, D- 19, D+ 20.
