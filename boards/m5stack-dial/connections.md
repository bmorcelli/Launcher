# M5Stack Dial (v1.0 and v1.1)

One env covers both revisions: every GPIO below is the same on them. v1.1 swaps
the StampS3 for a StampS3A (better antenna, lower consumption, RGB LED power
switched by G38). The launcher does not use the RGB LED.

- <https://docs.m5stack.com/en/core/Dial>
- <https://docs.m5stack.com/en/core/Dial_v1.1>

## MCU and memory

| Item | Value |
| --- | --- |
| SoC | ESP32-S3FN8 |
| Flash | 8 MB |
| PSRAM | none |
| USB | Type-C native USB |

## Display (GC9A01, 240x240 round, SPI)

| Function | ESP32-S3 pin |
| --- | --- |
| DC (RS) | G4 |
| MOSI | G5 |
| SCK | G6 |
| CS | G7 |
| Reset | G8 (shared with the RFID reset) |
| Backlight | G9 (PWM, active high) |

## Touch (FT3267, I2C 0x38)

| Function | ESP32-S3 pin |
| --- | --- |
| SDA | G11 |
| SCL | G12 |
| INT | G14 |

The bus is shared with the RTC (BM8563, 0x51) and the RFID reader (WS1850S,
0x28, IRQ G10). Neither is used by the launcher.

## Inputs

| Input | ESP32-S3 pin | Launcher action |
| --- | --- | --- |
| Encoder A / B | G41 / G40 | Previous / Next |
| Front button (WAKE) | G42, active low | Select |
| Touch | see above | Tap: select; swipe: Next/Previous; swipe right from the left edge: Escape |

## Power

- **HOLD = G46.** On battery, the front button powers the board only while it is
  pressed. The firmware must drive G46 high early in boot to stay on, and low to
  power off.
- On USB or the 6-36 V input, G46 low does not cut the power. `powerOff()` then
  deep-sleeps; touch the screen or press RST to wake. G42 is not an RTC GPIO and
  cannot wake the chip from deep sleep.
- No battery voltage pin or fuel gauge is documented, so there is no battery
  percentage.

## microSD (optional, external)

The Dial has no card slot. An SPI microSD module can be wired to the two Grove
ports, with the same pins as the DinMeter:

| SD | ESP32-S3 pin | Grove |
| --- | --- | --- |
| CS | G13 | PORT.A yellow |
| SCK | G15 | PORT.A white |
| MISO | G2 | PORT.B yellow |
| MOSI | G1 | PORT.B white |

The Grove red wire is 5 V: use a module that accepts 5 V and has 3.3 V logic.

## Other pins

| Function | ESP32-S3 pin |
| --- | --- |
| Buzzer | G3 (unused) |
| RGB LED | G21 (unused) |

## Flashing

Hold G0 on the Stamp module while plugging in USB, then release it.
Bootloader at 0x0, partitions at 0x8000, firmware at 0x10000.
