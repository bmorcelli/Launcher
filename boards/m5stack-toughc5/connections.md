# M5Stack ToughC5

The ToughC5 (K162) uses an ESP32-C5HR8 with 16 MB flash and 8 MB quad
PSRAM. It is a different target from the original ESP32-based Tough.
Build with `pio run -e m5stack-toughc5`.

## PSRAM startup

With the pinned Arduino 4.0.0 / ESP-IDF 6.1.1 stack and PSRAM boot
initialization disabled, IDF attempts to allocate the C5 MSPI memory
barrier before Arduino adds PSRAM to the heap. This prints
`Failed to allocate dummy cacheline for PSRAM memory barrier!` during
early startup even when the PSRAM hardware initializes correctly.

For that exact version/configuration, the board calls IDF's existing
`esp_psram_mspi_mb_init()` once after the external heap becomes available
and before display initialization. This retains the C5 workaround; it
does not suppress the earlier log or disable the barrier. Startup logs
report flash/PSRAM heap sizes and the free heap before/after the retry.
The IDF function returns `ESP_OK` even if allocation fails, so that
return value alone is not evidence of a successful allocation. Revisit
this version guard when updating the framework.

## Display and shared SPI bus

| Signal | ESP32-C5 GPIO |
| --- | --- |
| LCD / microSD MOSI | 7 |
| LCD / microSD MISO | 8 |
| LCD / microSD SCK | 9 |
| LCD CS | 25 |
| LCD DC | 26 |
| microSD CS | 10 |

The display is a 320 x 240 ILI9342C. M5GFX drives it on SPI2, initializes
the global Arduino `SPI` object with these pins, and handles shared-bus
transactions. Launcher uses that same object for `SD.begin(10)`. Do not
initialize a second SPI host on these pins or replace them with the
generic ESP32-C5 variant's defaults.

M5IOE1 at I2C address 0x4F controls LCD reset (GPIO4), LCD power (GPIO5),
microSD power (GPIO6), backlight (GPIO10), and card detection (GPIO14,
active low). `M5.begin()` initializes these devices and enables the SD
rail. SD CS is held high before display initialization.

The pinned M5GFX 0.3.2 includes the ToughC5 cold-start fix that waits for
the expander before writing panel power with a fixed board selection.
`BOARD_ID=33` selects `board_M5ToughC5`. Rotation defaults to landscape
0; M5GFX rotates both display and touch coordinates. The board passes
Launcher brightness percentages to the full 0..255 backlight range.

## Touch and I2C

| Device | Address | SDA | SCL |
| --- | --- | --- | --- |
| CHSC6540 touch | 0x2E | GPIO2 | GPIO3 |
| M5IOE1 I/O expander | 0x4F | GPIO2 | GPIO3 |
| M5PM1 power management | 0x6E | GPIO2 | GPIO3 |

Touch reset and interrupt connect to M5PM1 GPIO2 and GPIO0 respectively;
they are not direct ESP32 GPIOs. M5Unified handles the controller and
polls it through `M5.update()`. Launcher uses the shared touch footer,
corner escape button, and screen wake behavior. Touch bounds follow the
current display rotation, and movement remains available to sliders.

## Power and other peripherals

M5Unified controls M5PM1 and M5IOE1 power sequencing, battery voltage
estimation, charging status, and shutdown. The optional external 3.7 V
battery is separate from the RTC coin cell. A missing or unavailable
battery reading is left unavailable instead of reporting a full battery.
External output power is disabled during Launcher startup.

The power button retains its hardware behavior: a single click powers on
or resets the unit, and a double click powers it off. Launcher navigation
uses touch; the power button is not assigned to menu actions.

The RX8130CE RTC is initialized by M5Unified. The passive buzzer is driven
through M5PM1 GPIO4/PWM1; Launcher currently has no buzzer UI. RS485 uses
GPIO23 (RX) and GPIO24 (TX). Port A shares GPIO2/3 with the internal I2C
bus, Port B exposes GPIO6/1, and Port C exposes GPIO12/11. These expansion
interfaces are not required by Launcher.

## Hardware validation

Tested on a USB-powered ToughC5 with ESP32-C5HR8 revision 1.0:

- Cold startup after disconnecting USB, display, touch navigation, and
  the brightness slider.
- Wi-Fi scanning and connection. Individual 2.4 GHz and 5 GHz bands have
  not been separately verified.
- Serial console identity, partition reporting, and installation and
  launch of a small ESP32-C5 test application.
- Returning from that application after a USB power cycle by holding
  the center of the Launcher boot screen. A touch outside the center
  can select an installed application instead.
- 16 MB flash and 8 MB PSRAM reported at runtime. The guarded barrier
  retry consumes external heap as expected after the early SDK warning.

No microSD card was available. Card mounting, browsing, writes, and SD
firmware installation remain unverified. Also pending: all four display
rotations, menu shutdown, and optional battery/charging behavior.

## References

- [M5Stack ToughC5 specifications, pin map, and power-button behavior](https://docs.m5stack.com/en/core/ToughC5)
- [Official microSD example](https://docs.m5stack.com/en/arduino/toughc5/microsd)
- [M5Unified 0.3.2 power implementation](https://github.com/m5stack/M5Unified/blob/0.3.2/src/utility/Power_Class.inl)
- [M5GFX 0.3.2 release notes](https://github.com/m5stack/M5GFX/releases/tag/0.3.2)
- [ESP-IDF 6.1.1 PSRAM startup](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_psram/system_layer/esp_psram.c)
- [ESP-IDF 6.1.1 PSRAM MSPI barrier](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_psram/system_layer/esp_psram_mspi.c)
