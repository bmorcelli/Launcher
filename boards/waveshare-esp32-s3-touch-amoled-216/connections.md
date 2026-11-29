Waveshare ESP32-S3-Touch-AMOLED-2.16 -- ESP32-S3R8 (16MB NOR flash, 8MB
OPI PSRAM), 2.16" 480x480 QSPI AMOLED (CO5300), CST9220 I2C capacitive
touch, AXP2101 PMIC, QMI8658 IMU, PCF85063 RTC, ES8311/ES7210 audio codec,
microSD on the SDMMC 1-line pads, native USB-C (no UART bridge).

Sister board to `waveshare-esp32-s3-touch-amoled-206`: same controller
family (CO5300 + AXP2101), different glass (480x480 square instead of
502x410 rounded rectangle) and a different pinout. Pins below come from
Waveshare's [product docs](https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16),
their Arduino `pin_config.h` and the ESP-IDF BSP
(`waveshare/esp32_s3_touch_amoled_2_16`); every pin has been checked
against that BSP. **Not bench-tested yet** -- the env builds, but display
orientation, touch mapping and SD mode still need a run on real hardware
(see "Bring-up" at the end).

## Flash, PSRAM and partitions

- 16MB NOR flash, 8MB **octal (OPI)** PSRAM on the S3R8 -> generic
  `boards/_jsonfiles/esp32s3.json` (already `qio_opi`, 16MB) fits, the env
  only spells the values out.
- `support_files/custom_16Mb.csv`: `app0` subtype `test` 0x180000 @ 0x10000
  + coredump. Everything past 0x1A0000 is laid out at runtime by
  `partitioner.cpp` from the real flash size.

## Display -- CO5300 480x480 AMOLED, QSPI

| Signal   | GPIO | Notes |
| ---      | :--: | --- |
| QSPI_SIO0| 4    | `TFT_D0` |
| QSPI_SI1 | 5    | `TFT_D1` |
| QSPI_SI2 | 6    | `TFT_D2` |
| QSPI_SI3 | 7    | `TFT_D3` |
| QSPI_SCL | 38   | `TFT_SCLK` |
| LCD_CS   | 12   | `TFT_CS` |
| LCD_RESET| 39   | `TFT_RST` |
| Brightness | -  | CO5300 register (`Arduino_CO5300::setBrightness`), **no backlight pin** |

- 480x480, no column/row offsets (`TFT_COL_OFS*`/`TFT_ROW_OFS*` all 0) --
  same constructor shape Waveshare's own Arduino demo uses:
  `Arduino_CO5300(bus, LCD_RESET, 0, 480, 480, 0, 0, 0, 0)`.
- Driven by `TFT_DISPLAY_DRIVER_N=53` (`Arduino_CO5300_STD`, this project's
  `src/panels/`), **not** 41. Arduino_GFX's CO5300 (41) rotates by writing
  MADCTL 0x02 / 0x05 / 0x07 for rotations 1 / 3 / 2 -- not this controller's
  rotate bits, and never MV -- so a 90 degree step is impossible on it and
  `Settings > Rotation` only mirrors. 53 is the same class with the standard
  MY/MX/MV table, so all four rotations are real.
- The glass is square, so `ROTATION` only picks which edge is at the bottom.
  The vendor BSP boots the panel with `MADCTL 0xA0` (`MY|MV`), which is
  **rotation 3** of the standard table -- hence `-D ROTATION=3`. If the UI
  still comes up 90 degrees off, cycle `Settings > Rotation`: all four are
  now real steps, no rebuild needed. If the image is mirrored at *every*
  rotation, set `ROT_OFFSET=4` (see `include/pre_compiler.h` and
  `boards/seeedstudio-esp32s3-touch-147`).
- No `TFT_IPS` effect: the CO5300 constructor the driver factory builds does
  not take the inversion flag.
- `-D ROUND_EDGE_SIZE=30` insets header/footer/icons from the glass's
  rounded corners. Tune up if icons still clip, 0 to disable.

## Touch -- CST9220 on the shared I2C bus

| Signal | GPIO | Notes |
| ---    | :--: | --- |
| TP_SDA | 15   | shared board I2C SDA |
| TP_SCL | 14   | shared board I2C SCL |
| TP_INT | 11   | `BOARD_TOUCH_INT` (used as an IRQ hint only; the HAL polls) |
| TP_RST | 40   | `BOARD_TOUCH_RST` |
| Address| 0x5A | `CST92XX_SLAVE_ADDRESS` in SensorLib |

- `TOUCH_CTRL_CST8XX` + `cfg.cst8xx_model = 2` (`TouchDrv_CST92XX`): the
  shared SensorLib driver auto-probes CST226 -> CST8XX -> CST92XX in that
  order, and the failed probes would pulse this controller's reset and write
  another chip's register map into it first. Naming the model skips that.
- Vendor reference: the BSP runs the panel at `MADCTL 0xA0` and creates the
  touch with `swap_xy = 1, mirror_x = 0, mirror_y = 1`. `0xA0` is `MY|MV`,
  i.e. **rotation 3** of the standard MADCTL table, which is the Launcher's
  `ROTATION=3`.
- **Measured on hardware**: with those vendor flags the cursor lands on the
  diagonally opposite point (180 degrees off), so their LVGL rotation is not
  0. The sensor's axes are therefore 180 degrees from the panel frame at
  `MADCTL 0x00` (both mirrored), and the vendor's setting with both mirrors
  flipped is the working entry `[3]`. `touchCfg()` fills all four, each derived
  from that reference by applying its rotation's MADCTL transform, so touch
  keeps up if the rotation is changed in Settings (`[1]`/`[2]` derived, not
  yet exercised):

  | Rotation | MADCTL | SwapXY | MirrorX | MirrorY |
  | :------: | :----: | :----: | :-----: | :-----: |
  | 0        | 0x00   | false  | true    | true    |
  | 1        | 0x60   | true   | false   | true    |
  | 2        | 0xC0   | false  | false   | false   |
  | 3        | 0xA0   | true   | true    | false   |

- If touch doesn't line up with the UI, edit the arrays in `touchCfg()`
  (`interface.cpp`). The panel is square, so these are the only eight
  combinations worth trying:

  | Symptom                          | SwapXY | MirrorX | MirrorY |
  | ---                              | :----: | :-----: | :-----: |
  | correct                          | false  | false   | false   |
  | axes swapped (90 deg off)        | true   | false   | false   |
  | left/right reversed              | false  | true    | false   |
  | up/down reversed                 | false  | false   | true    |
  | 180 deg off                      | false  | true    | true    |
  | 90 deg off, other way            | true   | true    | false   |
  | 270 deg off                      | true   | false   | true    |

## Buttons

| Button | GPIO | Behaviour |
| ---    | :--: | --- |
| BOOT   | 0    | `BTN2` (left) -- short click Prev, long/double click Esc |
| KEY3   | 18   | `BTN1` (right) -- short click Next, long/double click Sel |
| PWR    | AXP2101 PKEY | power on/off through the PMIC, not a GPIO |

`HAS_2_BUTTONS` + `BUTTONS_IDF_COMPONENT=1`, 600ms long press. Left/right as
seen with the USB connector at the bottom; the HAL maps `BTN1` to Next and
`BTN2` to Prev, so the wiring above was established on hardware -- the first
build had them the other way round and the left button moved the menu right.
GPIO0 is the boot-strap pin: holding BOOT while resetting puts the chip in
download mode (this is the intended way to force flash mode if a bad app
won't boot).

## Power -- AXP2101

- I2C 0x34 on the shared bus, `XPowersAXP2101` from XPowersLib.
- Rails per the schematic: DCDC1 = VCC3V3 (SoC + panel 3V3, no switchable
  panel rail), ALDO1 = A3V3 (audio codec). The Launcher only needs VCC3V3,
  which the PMIC brings up at power-on -- `_setup_gpio()` therefore only
  configures measurements and IRQs (same as the 2.06 board) and never
  touches a rail.
- Battery percentage comes from the PMIC's own gauge
  (`getBatteryPercent()`); `isCharging()` maps to `axp2101.isCharging()`.
- `powerOff()` = `axp2101.shutdown()`; the PWR key is handled by the PMIC.
- USB-C is wired straight to GPIO19/20 (`ARDUINO_USB_MODE=1`,
  `CDC_ON_BOOT=1`), so the console is the USB CDC port, not UART0.

## microSD -- SDMMC 1-line

| Signal | GPIO | Notes |
| ---    | :--: | --- |
| SD_CMD | 1    | `PIN_SD_CMD` |
| SD_CLK | 2    | `PIN_SD_CLK` |
| SD_D0  | 3    | `PIN_SD_D0` |
| SDCS   | 41   | schematic only; **unused** in SD mode (SPI-mode CS) |

`USE_SD_MMC=1` + `SDM=SD_MMC` with the 3-pin `setPins(clk, cmd, d0)` path
in `sd_functions.cpp`, matching Waveshare's BSP. Drop to SPI mode
(`SDCARD_CS=41`, `SDCARD_SCK=2`, `SDCARD_MISO=3`, `SDCARD_MOSI=1`) only if
the card misbehaves in SD mode.

## Not used by this port

QMI8658 IMU (INT 17/21), PCF85063 RTC (INT 13), ES8311 speaker
(MCLK 42 / BCLK 9 / LRCK 45 / DSDIN 8 / PA_CTRL 46), ES7210 mics
(ASDOUT 10). They share the I2C bus and are left untouched, so none of their
drivers get linked in.

## Bring-up checklist

1. `pio run -e waveshare-esp32-s3-touch-amoled-216`
2. Flash over USB-C (native USB, appears as `USB JTAG/serial debug unit`).
   `ROTATION=3` corresponds to the vendor's `MADCTL 0xA0`.
3. Confirm the UI is upright with USB at the bottom. Every rotation is a real
   90 degree step now (driver 53), so cycle `Settings > Rotation` to find the
   upright one before touching code -- touch follows the same index.
4. Touch the four corners at that rotation: if the point doesn't follow the
   finger, apply the matching row from the eight-combination table above to
   that rotation's entry and rebuild.
5. Insert a card and check the SD icon / `Storage` screen; if the card
   isn't detected, try the SPI fallback above.
6. Check the battery icon shows a percentage (charger plugged/unplugged
   updates it within 3s) and that `Power Off` actually cuts VCC3V3.
7. Watch colours and maximum brightness: the vendor init table also writes
   page 0x20 registers 0x19 / 0x1C and sets brightness to 0xFF, which the
   Arduino_GFX init table used here does not. Only worth chasing (an
   init-ops path for QSPI panels, which `displayConfig.initOps` does not
   cover today) if the panel looks dim or washed out.
