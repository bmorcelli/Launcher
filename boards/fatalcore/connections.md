# Fatalcore: connections

ESP32-S3, 320x170 ST7789 TFT, INA219 power monitor.

## Pinout

| GPIO | Function |
|---|---|
| 0 | OK / Select |
| 1 | IR RX |
| 2 | IR TX |
| 6 | TFT backlight |
| 7 | TFT CS |
| 8 | SPI MISO |
| 9 | CC1101 CS |
| 10 | iButton |
| 11 | ST25R3916 CS |
| 12 | ST25R3916 IRQ |
| 13 | nRF24 CSN |
| 14 | nRF24 CE |
| 15 | TFT DC |
| 16 | TFT RST |
| 17 | SPI SCK |
| 18 | SPI MOSI |
| 21 | Escape / Power |
| 38 | Right |
| 39 | Left |
| 40 | Down |
| 41 | Up |
| 42 | CC1101 GDO0 |
| 43 | microSD CS |
| 44 | RGB LED |
| 47 | I2C SDA (INA219) |
| 48 | I2C SCL (INA219) |

## Shared buses

- **SPI** (MISO 8, SCK 17, MOSI 18): TFT (CS 7), microSD (CS 43), CC1101 (CS 9),
  nRF24 (CSN 13), ST25R3916 (CS 11). Every CS is driven HIGH in `_setup_gpio()`
  so no device fights the others at boot. nRF24 CE is driven LOW.
- **I2C** (SDA 47, SCL 48): INA219 at address 0x40 (default, A0/A1 low).

## Bring-up notes

- `interface.cpp` reads the INA219 bus voltage register (0x02) for the battery
  percentage, mapping 3.0 V to 0 % and 4.2 V to 100 %. This assumes the INA219
  measures the battery voltage. If it sits behind a divider or on a different
  rail, adjust `readBusMv()`.
- No PMIC on this board, so `powerOff()` enters deep sleep (wake on GPIO0) and
  does not cut the battery rail.
- TFT offsets (`TFT_COL_OFS1/2=35`) are copied from the 170x320 ST7789 reference
  (`boards/reaper`). If the picture is shifted or clipped at the edges, adjust
  them.
- `ROTATION=1` gives the 320x170 landscape orientation. Use `ROTATION=3` if the
  image is upside down.
- Flash layout: `support_files/custom_16Mb.csv`. Change it if the module has a
  smaller flash.
