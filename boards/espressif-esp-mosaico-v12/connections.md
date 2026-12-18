# ESP-Mosaico CoreBoard v1.2 Launcher candidate

This target is for the ESP32-S31NRV16 CoreBoard v1.2 (and the v1.1 eFuse
mapping), with 16 MB NOR and 16 MB PSRAM. It checks eFuse USER_DATA before
driving the display pins. v1.0 has different LCD and I2C wiring and is refused.
The mapping below comes from Espressif's
[ESP-Mosaico BSP](https://github.com/esp-mosaico/esp-mosaico-bsp), revision
`72705d960806c6c0890d465ce2e617ac9ea5beba`.

| Function | GPIO |
| --- | --- |
| CO5300 QSPI CS, clock, data 0/1/2/3, reset | 50, 42, 36/51/35/9, 44 |
| CST9220 touch I2C SDA/SCL, interrupt | 56/3, 6 |
| AI button | 7, active low |
| BOOT button | 61, active low |
| 3.3 V peripheral rail | 60, active low |
| Power switch request | 57, open drain low to shut down |
| BQ27220 fuel gauge | I2C 0x55 |
| SPI NAND | SPI2 on GPIO 20–25 |

The board has no SD slot. This candidate hides SD and USB mass storage; direct
OTA installation and WebUI remain available through Launcher's existing NOR
partition manager. It does not initialize, format, or back up SPI NAND. Do not
install firmware from the online catalog just because it is for ESP32-S31:
the image must also target the Mosaico peripherals.

## Controls and recovery

Tap **OTA**, **WUI**, **PMan** or **CFG** once to open it. For **OFF**
and installed apps, tap to highlight first, then tap again or press **SEL**.
Use the bottom arrows to move the selection and **SEL** to confirm.
Tap **[ESC]** in the upper right to return. In **CFG**, tap **Brightness**,
tap the desired position on the bar, then press **SEL** to save. The default
idle timeout is 60 seconds. The first tap after dimming wakes the panel.

After startup, either AI or BOOT works if touch is unavailable.
A single click moves forward and a double click moves back one item.
Release on the green edge indicator to select (550 ms) or hold until
the edge turns red to go back (1200 ms).

The board reads the CST9220 project ID to choose the touch report protocol.
Project 0x542F needs normal mode and no report acknowledgement. Other
supported projects use an acknowledgement after each full report.

For USB-C download mode, face the QR code toward you with USB-C at the
bottom. POWER is on the left and BOOT is on the right. With the board
off and the cable connected, hold BOOT, press POWER once, then release
BOOT after two seconds. See the [button diagram](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html#back).

Launcher uses TinyUSB CDC on the onboard USB-C connector. The USB
Serial/JTAG interface is routed to the expansion header. For navigation
over the Launcher serial console, send `nav next`, `nav prev`, `nav sel`
or `nav esc`, followed by a newline.

The mechanical POWER switch and the software shutdown request share a
line. Preload the GPIO57 output latch high before enabling open drain.
Keep it released through startup and normal operation. For recovery
while powered, the rear RST pad connects to CHIP_PU. The [BaseBoard
schematic](https://dl.espressif.com/AE/Mosaico/SCH_SCH_ESP-Mosaico_BaseBoard_A_V1_2_1_2026-09-24.pdf)
shows the H5 pad assignments.

## First physical check

1. Confirm the printed CoreBoard revision is v1.2 and identify the board's
   ROM USB serial port using a data cable. Read chip identity and security
   state before writing. If flash encryption or read protection prevents a
   restorable backup, establish a vendor recovery route first.
2. Read all 16 MB of factory NOR twice and compare SHA-256 hashes. Save the
   matching backup outside this checkout. Record the factory partition table.
   Leave the separate NAND untouched.
3. Confirm the candidate build is for `esp32s31`; use its own bootloader at
   `0x2000`, partition table at `0x8000`, and app at `0x10000` as described by
   its generated flash arguments. Do not erase the entire chip.
4. Boot with BOOT released. Check panel, brightness, touch at all four corners,
   AI button navigation, battery percentage, Wi-Fi, WebUI, and a direct OTA
   install of a **Mosaico-specific** test image. Verify return to Launcher.
5. If boot fails, enter ROM download mode and restore the verified factory
   NOR backup. Confirm the original firmware boots before another attempt.

The current project build and [Espressif board guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html)
are the source of truth for flash addresses and ROM entry. Do not use an S3
binary or a generic S3 flasher on this S31 board.
