# Waveshare ESP32-S3-ePaper-3.97

ESP32-S3R8 (16 MB flash, 8 MB octal PSRAM), 3.97" 800x480 e-paper (SSD1677), AXP2101 PMIC,
microSD on native 4-bit SDIO, ES8311 codec, PCF85063 RTC, QMI8658 IMU, SHTC3. No touch, no
frontlight.

- Product: https://docs.waveshare.com/ESP32-S3-ePaper-3.97
- Examples: https://github.com/waveshareteam/ESP32-S3-ePaper-3.97

## E-paper (SPI)

| Signal | GPIO |
| --- | --- |
| SCLK | 11 |
| MOSI | 12 |
| CS | 10 |
| DC | 9 |
| RST | 46 |
| BUSY | 3 |

The panel has the SPI bus to itself (no MISO, nothing else on it), so `_post_setup_gpio()` runs it
at 20 MHz like the vendor's ESP-IDF demo. Same glass and init sequence as the reTerminal Sticky and
the M5Stack Paper Mono (`GxEPD2_426_SEEED_GDEQ0426T82`).

BUSY (GPIO3) and RST (GPIO46) are strapping pins: nothing may drive them at reset. Firmwares that
hold pins through deep sleep (CrossPoint, for one) leave RST held, so `_setup_gpio()` releases
every pin the board uses before the display starts.

## microSD (SDIO, 4-bit)

| Signal | GPIO |
| --- | --- |
| CLK | 16 |
| CMD | 17 |
| D0 | 15 |
| D1 | 7 |
| D2 | 8 |
| D3 | 18 |

## I2C (PMIC and sensors)

| Signal | GPIO |
| --- | --- |
| SDA | 41 |
| SCL | 42 |

| Device | Address | Used by Launcher |
| --- | --- | --- |
| AXP2101 PMIC | 0x34 | Rails, battery, charging, power off |
| ES8311 codec | 0x18 | No |
| PCF85063 RTC | 0x51 | No |
| QMI8658 IMU | 0x6B (0x6A) | No |
| SHTC3 | 0x70 | No |

The AXP2101 keeps its state across resets and from one firmware to the next, so `_setup_gpio()`
sets everything again on every boot: DC1 and ALDO1..3 at 3.3 V (as the vendor examples do; they
do not say which rail feeds which peripheral), VBUS limits, 2.8 V system power-down, battery and
voltage measurement, charging to 4.2 V at 200 mA, the PWR key timing, and every PMIC interrupt
off. The PMIC interrupt line is GPIO38; Launcher does not use it.

## Buttons

| Button | GPIO | Launcher |
| --- | --- | --- |
| Rocker up | 4 | Prev (Next in rotations 1 and 2) |
| Rocker down | 6 | Next (Prev in rotations 1 and 2) |
| Rocker press | 5 | Sel |
| BOOT | 0 | Esc |
| PWR | 0 (AXP2101 PWRON while off) | Esc, like BOOT (see below for power on) |

All are active low with pull-ups. As seen by the ESP32, PWR raises the same GPIO0 level as BOOT,
so it also works as Esc. While the board is on, the AXP2101 does not see PWR at all: no interrupt,
and no power-off however long it is held, on battery or on USB, although its factory setting is a
6 s hold that powers off (REG22 = 0x06, REG27 = 0x06). This was checked with a test firmware that
logged every PMIC interrupt and the power-off source register. To switch off, use OFF in the main
menu or Turn-off in the settings (see below).

The rocker has a direction, so Up and Down swap in rotations 1 and 2 (the pictures of 3 and 0
turned upside down): a push towards the top of the picture always moves up. Checked with the board
in hand in all four rotations. The boot key below is the GPIO, whatever the rotation, and while it
is still held from reset the boot screen reads it unswapped too (Up waits for OK, Down opens the
app picker); the swap starts once the rocker has been let go.

GPIO0 cannot be the Launcher boot key (holding it at reset enters ROM download mode); use Up, OK
or Down.

`InputHandler()` reads the keys itself instead of `hal_buttons_poll_3()`: a press raises its flag
on the edge and the flag stays set until the menu reads it, so a tap made during a 0.5-2 s panel
refresh is not lost, and BOOT can be Esc.

## Battery and power off

1S LiPo on an MX1.25 connector, charged over USB-C by the AXP2101; its gauge gives the battery
percentage.

`powerOff()` does not ask the AXP2101 to cut power. Its power-off drops every rail, also on USB,
and from there only two things turn the board on: plugging USB in, which boots normally, or a
1 s PWR hold, which leaves GPIO0 low while the ESP32 starts, so it lands in ROM download mode
and needs a computer to get out. Instead, `powerOff()` deep-sleeps with the rails on, woken by
BOOT or the rocker (a deep-sleep wake does not sample GPIO0 as a strap). The wake then boots as
Launcher's settings say: holding its boot key opens Launcher, otherwise the last app starts.
Apps may want their own key held on wake (CrossPoint goes back to sleep unless BOOT is held
3-4 s), so holding BOOT is the way to turn the board on.

## Not used by Launcher

| Function | GPIO |
| --- | --- |
| I2S MCLK / BCLK / WS / DOUT / DIN | 13 / 14 / 47 / 48 / 21 |
| Speaker amplifier enable (NS4150B) | 39 |
| PMIC interrupt | 38 |
| RTC interrupt | 45 (strapping pin) |
| IMU interrupt 2 | 40 |
