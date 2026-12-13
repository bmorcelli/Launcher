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
| 3.3 V peripheral rail | 60, active low |
| Power switch request | 57, open drain low to shut down |
| BQ27220 fuel gauge | I2C 0x55 |
| SPI NAND | SPI2 on GPIO 20–25 |

The board has no SD slot. This candidate hides SD and USB mass storage; direct
OTA installation and WebUI remain available through Launcher's existing NOR
partition manager. It does not initialize, format, or back up SPI NAND. Do not
install firmware from the online catalog just because it is for ESP32-S31:
the image must also target the Mosaico peripherals.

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
   These checks have not yet been done on hardware.
5. If boot fails, enter ROM download mode and restore the verified factory
   NOR backup. Confirm the original firmware boots before another attempt.

The current project build and [Espressif board guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html)
are the source of truth for flash addresses and ROM entry. Do not use an S3
binary or a generic S3 flasher on this S31 board.
