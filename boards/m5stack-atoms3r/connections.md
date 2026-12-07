M5Stack AtomS3R — ESP32-S3-PICO-1-N8R8 (8MB flash, 8MB octal PSRAM), 0.85"
128x128 IPS, one front button, USB-C powered (no battery, no PMIC).
Docs: https://docs.m5stack.com/en/core/AtomS3R

## Variants (one binary)
The same build also runs on the original AtomS3 (ESP32-S3FN8, no PSRAM; LCD on
other pins, PWM backlight on G16). M5Unified finds the panel on either one.
`_setup_gpio()` tells them apart by PSRAM:
| Variant | PSRAM | OTA_TAG   | IR LED |
| ---     | :---: | :---:     | :---:  |
| AtomS3R | 8MB   | atoms3r   | G47    |
| AtomS3  | none  | atom-s3   | G4     |
Button G41, Grove G2/G1 and the bottom header are the same on both.

## Display (SPI, 3-wire — no MISO)
| Device  | SCK   | MOSI  | CS    | DC    | RST   | BL           |
| ---     | :---: | :---: | :---: | :---: | :---: | :---:        |
| LCD     | 15    | 21    | 14    | 42    | 48    | LP5562 W     |

Panel and backlight are brought up by M5Unified/M5GFX (`M5.begin()`), which
detects the controller and drives the LP5562 backlight itself.

## Internal I2C (owned by M5Unified)
- SDA: 45, SCL: 0
- LP5562 LED driver @ 0x30 — W channel is the LCD backlight (reg 0x0E = PWM)
- BMI270 IMU @ 0x68 (BMM150 behind its aux bus) — unused

## Grove port (Wire) — CardKB2
- G2 (yellow) = SDA, G1 (white) = SCL, 5V straight from USB

## Atom TFCard base (SD over SPI)
| Device  | SCK   | MISO  | MOSI  | CS    |
| ---     | :---: | :---: | :---: | :---: |
| SDCard  | 7     | 8     | 6     | -1    |

The base is wired for the original Atom (G23/G33/G19); on the AtomS3R header
those positions are G7/G8/G6. Its CS is not on a GPIO — M5's own example
starts it with `SD.begin(-1, ...)`.

## Other
- Button: G41 (active LOW) — single-button navigation (`HAS_1_BUTTON`).
- IR LED: G47 (G4 on the AtomS3), held LOW at boot.
- Bottom header free GPIOs: G5, G38, G39 (G6/G7/G8 taken by the TFCard).
- Power off is deep sleep with the backlight off; G41 is not an RTC GPIO, so
  wake with the reset button.
