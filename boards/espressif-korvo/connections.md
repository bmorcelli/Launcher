# ESP32-S31-Korvo-1

Espressif ESP32-S31-Korvo-1 v1.1 with the ESP32-S3-LCD-EV-Board-SUB3 4.3"
panel. Module ESP32-S31-WROOM-3: 16MB QIO flash, 16MB octal PSRAM.
USB-powered only, no battery. Pins from Espressif's BSP
(`esp-dev-kits/examples/esp32-s31-korvo/examples/common_components/esp32_s31_korvo`).

Flash/console through the "UART" USB-C (USB-UART bridge, UART0 TX 58 / RX 59).
The second USB-C is power only; the Type-A port is S31 USB OTG in host mode,
so USB mass storage is disabled. Bootloader offset is 0x2000:

```
esptool --chip esp32s31 write-flash 0x2000 bootloader.bin 0x8000 partitions.bin 0x10000 firmware.bin
```

## Display: ST7262E43 RGB565, 800x480 (16-bit parallel)
| Signal | GPIO | Signal | GPIO | Signal | GPIO |
| ---    | :---:| ---    | :---:| ---    | :---:|
| B3 (B0)| 8    | G2 (G0)| 13   | R3 (R0)| 19   |
| B4 (B1)| 9    | G3 (G1)| 14   | R4 (R1)| 33   |
| B5 (B2)| 10   | G4 (G2)| 15   | R5 (R2)| 34   |
| B6 (B3)| 11   | G5 (G3)| 16   | R6 (R3)| 35   |
| B7 (B4)| 12   | G6 (G4)| 17   | R7 (R4)| 36   |
|        |      | G7 (G5)| 18   |        |      |

PCLK 40, DE 43, HSYNC 44, VSYNC 45. Timing (BSP): HSYNC pulse 1 / BP 40 /
FP 20, VSYNC pulse 1 / BP 10 / FP 5, PCLK active on falling edge.
LCD_CS 38, LCD_MOSI 60, LCD_SCK 61 are routed to the panel's 3-wire SPI but
the panel needs no init sequence. Backlight and reset are not connected to
the S31: the backlight is always on, so brightness control is a no-op.

## I2C bus (SDA 0, SCL 1)
| Device          | Address |
| ---             | :---:   |
| ES8389 codec    | 0x10    |
| GT1151 touch    | 0x14    |
| DVP camera SCCB | (when fitted) |

GT1151: RST and INT are not routed. SensorLib's GT911 driver rejects its
product ID ("1158"), so it uses `TOUCH_CTRL_GT1151` (self-contained in
`src/hal/inputs/touch.cpp`). Coordinates are panel-native landscape
(x 0-800, y 0-480), matching ROTATION=0 (landscape); in portrait
(rotation 1) the screen point is (raw_y, 800 - raw_x). Rotation is saved in
the Launcher settings, so ROTATION only applies on a fresh config.

## Buttons: one ADC ladder on GPIO42 (ADC1_CH0)
| Key  | Level   | Launcher |
| ---  | :---:   | ---      |
| VOL+ | 0.35 V  | Prev     |
| VOL- | 0.76 V  | Next     |
| PLAY | 1.23 V  | Esc      |
| SET  | 1.72 V  | Sel      |
| idle | ~2.00 V | -        |

The BOOT key is not readable from the firmware (GPIO strap only).

## microSD: 4-bit SDMMC, slot 0 (IOMUX)
CLK 24, CMD 25, D0 20, D1 21, D2 22, D3 23. GPIO20-25 are the S31 slot-0
IOMUX pins, so `BOARD_SDMMC_SLOT=0` is required (Arduino SD_MMC defaults to
slot 1 over the GPIO matrix, which times out here). GPIO39 (SD_CTRL) switches
card power, active low: driven LOW in `_setup_gpio()`. The same pins go to an
optional SPI NAND footprint (not fitted).

## Other
- GPIO7 PA_CTRL: NS4150B speaker amplifiers, held LOW (off).
- GPIO37: WS2812 RGB LED.
- I2S to ES8389: MCLK 2, SCLK 3, LRCK 4, DOUT 5, DIN 6.
- DVP camera: D0-D7 46-53, PCLK 54, XCLK 55, VSYNC 56, HSYNC 57.
- No power latch: `powerOff()` enters deep sleep with no wake source;
  the Reset key (or the power switch) restarts it.
