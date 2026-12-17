# M5Stack StopWatch

## MCU and memory

| Item | Value |
| --- | --- |
| SoC | ESP32-S3R8 |
| Flash | 16 MB |
| PSRAM | 8 MB octal |
| USB | Type-C native USB |

## Display

| Function | ESP32-S3 pin |
| --- | --- |
| AMOLED | CO5300 over 4-line QSPI |
| CS | G39 |
| SCK | G38 |
| D0 | G41 |
| D1 | G42 |
| D2 | G46 |
| D3 | G45 |
| Reset | M5IOE1 PYG5 / PYB_OLED_RST |

The launcher uses M5Unified/M5GFX for board detection and the CO5300 panel.
The native panel content size is 466x466.

## Touch

| Function | ESP32-S3 pin |
| --- | --- |
| I2C SDA | G47 |
| I2C SCL | G48 |
| Interrupt | G13 |
| Reset | M5IOE1 PYG4 / PYB_TP_RST |

M5Unified supports StopWatch units with CST820 or CST9217.

## Buttons

| Button | ESP32-S3 pin | Launcher action |
| --- | --- | --- |
| KEYA yellow | G2 | Short: Next; hold: Select |
| KEYB blue | G1 | Short: Previous; hold: Escape |

The power button remains owned by the M5PM1 power system.

## Power and I/O

| Function | Bus/address |
| --- | --- |
| M5PM1 | I2C G48/G47 |
| M5IOE1 | I2C 0x4F, G48/G47 |
| Battery | 450 mAh |

M5Unified owns M5PM1 and M5IOE1 initialization, display/audio rail control,
battery reporting, charging status, and power-off.
