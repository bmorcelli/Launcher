Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3: ESP32-P4 rev v3.x (32MB PSRAM in
package, 32MB NOR flash) + ESP32-C6 over SDIO, 480x800 portrait ST7701 panel on
MIPI-DSI (2 lanes), GT911 touch, microSD.

**Bench-tested** on a rev v3.2 unit, see Notes. The pins and settings marked
"used" are the ones another firmware uses on the same unit; the rest comes from
Waveshare's board definition (component `waveshare/waveshare_boards` 0.3.9,
`esp32_p4_wifi6_touch_lcd_4_3`).

| Function | GPIO | Notes |
| --- | :---: | --- |
| LCD reset | 27 | used; low when not driven, so the panel stays off without it. Needs `TFT_DC` defined, see `platformio.ini` |
| Backlight PWM | 26 | used; active LOW, 5 kHz |
| Backlight boost enable | 33 | used; active HIGH, pulled up on the board |
| I2C SDA / SCL | 7 / 8 | used; shared by touch and the audio codecs |
| Touch reset | 23 | used |
| Touch INT | - | not wired (R35 not fitted) |
| SD CLK / CMD / D0-D3 | 43 / 44 / 39-42 | used; SDMMC slot 0, IO on LDO channel 4 |
| SD supply switch | 45 | used; LOW = card powered |
| C6 SDIO CLK / CMD / D0-D3 | 18 / 19 / 14-17 | used; SDMMC slot 1 |
| C6 enable | 54 | used |
| Speaker amplifier enable | 53 | only parked LOW when the board is off |
| Battery ADC | 20 | not used by this port (divider ratio 3) |
| BOOT key | 35 | held at reset = USB download mode, so it cannot be a "force Launcher" key |

- **Panel**: 30 MHz pixel clock, 500 Mbit/s per lane, H pulse/back/front
  12/42/42, V 8/2/60. The init table is Waveshare's own; the one in Arduino_GFX
  has other power and gamma values.
- **Frame buffer format**: with Arduino core 4, Arduino_GFX does not pass a pixel
  format and ESP-IDF 6.1 defaults to RGB888. `interface.cpp` wraps
  `esp_lcd_new_panel_dpi()` (`-Wl,--wrap`) to ask for RGB565.
- **Rotation**: `ROTATION=3`, UI (x, y) = panel (y, 799 - x). Touch follows with
  the usual swap/mirror table.
- **Touch address**: the GT911 takes 0x5D or 0x14 at random at each reset, and an
  init can fail; it is tried up to 5 times.
- **SD**: 4-bit, 40 MHz, 3.3 V. The P4 driver's pad strength (3) corrupts some
  4-bit writes on this board: `BOARD_SDMMC_DRIVE_CAP` sets 2 after each mount.
  The card's supply is cycled before each mount and before a reboot.
- **Wi-Fi**: `LAUNCHER_LATE_WIFI` starts the C6 at the first Wi-Fi use, after the
  SD card. That first use takes a few seconds. The `sdio set` console command
  has no effect on this board.

## Notes

- **USB**: the card reader (USB mass storage) is on connector H2, wired to the
  P4's high-speed USB port. H1 is a CH343 serial chip: flashing and console
  only, it cannot be a reader. H2 does not supply 5 V, so `ENABLE_OTG_READER`
  is not set.
- **C6 firmware**: the ESP-Hosted slave the board ships with works as it is. It
  is an old one that reports its version as `0.0.0`.
- **Differences from `waveshare-esp32-p4-wifi6-touch-lcd-5`**: P4 rev v3.x
  (`board = esp32p4`, not `esp32p4_es`), 480x800 ST7701 panel instead of the
  720x1280 HX8394, a supply switch for the SD card on GPIO45, a lower SD pad
  strength, and Wi-Fi started at its first use instead of at boot.
- **Tested** on a rev v3.2 unit with `custom_32Mb.csv` (`app0` as test): display,
  touch, SD mount, Wi-Fi scan, installing an
  app from SD and starting it, RESET back to Launcher, power off from the menu, USB
  mass storage on H2.
