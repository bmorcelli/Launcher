# M5Stack CoreP4X (C157)

This target uses the ESP32-P4NRW32X (revision 3.x), 16 MB flash and
32 MB PSRAM. Select `m5stack-corep4x` for the touchscreen CoreP4X.
The Unit PoE-P4X and StamP4X Hub have different wiring.

## Display and power

| Device | Connection |
| --- | --- |
| ST7102 LCD | 480 × 480, two MIPI DSI lanes. M5IOE1 G10 power, G11 reset, G9 backlight PWM |
| CST3530 touch | I²C 0x58, GPIO1 interrupt, M5IOE1 G8 reset |
| Internal I²C | SDA GPIO11, SCL GPIO9. Shared by touch, M5PM1, M5IOE1, RTC, IMU and audio |
| M5PM1 | 0x6E, IRQ GPIO0. Power button, battery voltage and shutdown |
| M5IOE1 | 0x4F, G6 active-low charging status, G12 enables the shared 3.3 V rail |
| USB Serial/JTAG | USB-C Data/PwrIn, D− GPIO26 and D+ GPIO27, factory USB PHY assignment |

M5Unified sets up the internal display and turns on G12 before network
and card initialization. Keep G12 high for both Ethernet and microSD.
The Grove and USB-A 5 V outputs are disabled at startup. The `OTG` menu
turns USB-A 5 V on while a USB drive is in use. Battery level
is estimated from voltage. A battery is optional.

M5GFX applies the mounting offsets to both panel and touch. Launcher
starts in logical rotation 0. Tap the screen center during startup to
enter Launcher. A tap selects a tile and a second tap opens it. Use the
bottom strip to navigate and the top right corner to go back.

## Storage and networking

| Interface | ESP32-P4 GPIO |
| --- | --- |
| microSD, SPI | CS 50, CLK 10, MOSI 7, MISO 8. Card detect is M5IOE1 G13 |
| IP101GRI Ethernet, RMII | REF_CLK input 32, CRS_DV 28, RXD0/1 29/30, TX_EN 33, TXD0/1 41/35 |
| PHY management | MDC 31, MDIO 36, active-low reset 52 |
| Optional A172 Stamp-AddOn C6 For P4 | SDIO CLK 43, CMD 44, D0–D3 45–48, reset 42, wake 40 |

The Ethernet PHY supplies the 50 MHz reference clock after reset is
released. The microSD slot uses SPI so the optional C6 can use SDIO.
Wi-Fi requires the A172 running compatible ESP-Hosted firmware.

## First hardware checks

Use the USB-C Data/PwrIn port for programming. Holding the power button
until the green LED flashes enters download mode. A single click powers
on or resets the board. A double click powers it off. Preserve the full
factory flash before installing Launcher.

1. Start with no C6 and no network cable. Check the display, touch in all
   four rotations, brightness, wake, a microSD file read and restart.
2. Connect Ethernet. Check DHCP, the WebUI and a cable disconnect and
   reconnect. Confirm microSD reads still work.
3. With power disconnected, fit the A172. Test Wi-Fi with Ethernet
   unplugged. Repeat the card read, then test both network links.

## References

- [M5Stack CoreP4X specifications and pin map](https://docs.m5stack.com/en/core/CoreP4X)
- [M5Stack factory firmware](https://github.com/m5stack/M5CoreP4X-UserDemo)
- [Display and touch wiring](https://docs.m5stack.com/en/arduino/corep4x/display)
- [Ethernet startup](https://docs.m5stack.com/en/arduino/corep4x/ethernet)
- [M5Unified CoreP4X power setup](https://github.com/m5stack/M5Unified/blob/0.3.1/src/utility/Power_Class.inl#L519-L542)
