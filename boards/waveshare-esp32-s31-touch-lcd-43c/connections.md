# Waveshare ESP32-S31-Touch-LCD-4.3C

This board uses the ESP32-S31-WROOM-3-N16R16 with 16 MB flash and 16 MB PSRAM. Build the `waveshare-esp32-s31-touch-lcd-43c` environment. Use images built for the S31 variant of the 4.3C.

| Peripheral | Wiring |
| --- | --- |
| RGB565 panel | 800 × 480 in landscape, 26 MHz falling-edge pixel clock on GPIO40. DE 43, HSYNC 44, VSYNC 45. Both syncs use a 4-clock pulse and 8-clock front and back porches. |
| RGB data, least significant bit first | Blue 8–12, green 13–18, red 19 and 33–36. |
| Backlight | GPIO47, active-low PWM. |
| Shared I²C bus | SDA 0, SCL 1. GT911 interrupt 2 and reset 46. The touch HAL holds INT low across reset to select address 0x5D. The BQ27220 gauge is at 0x55. Launcher reads the gauge using its existing capacity configuration. |
| microSD | SDMMC slot 0 in four-bit mode. CLK 24, CMD 25, D0–D3 20–23. GPIO56 low enables card power. |
| Speaker amplifier | GPIO57 low keeps the amplifier off while Launcher is running. |
| Buttons | BOOT on GPIO61, active low. RESET drives EN. BOOT also connects to the RS485 direction signal. |
| USB | The Type-C port connects to UART0 through a CH343P. The separate J3 connector supplies VBUS for USB host peripherals. |

Tap the center of the startup screen to enter Launcher. The BOOT button also supports one-button navigation. Tap once for next, twice for previous, hold until the green border for select, or hold until the red border for back. After choosing **OFF**, press RESET to wake the board.

Flash the merged Launcher image at `0x0` through the Type-C port. To enter the ROM downloader manually, hold BOOT, press and release RESET, then release BOOT. If the screen stays dark after flashing and the serial console shows `waiting for download`, power-cycle the board with both buttons released.

Hardware references are the [Waveshare board definition](https://github.com/waveshareteam/waveshare_boards/tree/main/boards/esp32_s31_touch_lcd_4_3c) and the [Waveshare product documentation](https://docs.waveshare.com/ESP32-S31-Touch-LCD-4.3C).
