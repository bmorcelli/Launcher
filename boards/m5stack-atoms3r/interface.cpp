#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <M5Unified.h>
#include <esp_psram.h>
#include <esp_sleep.h>
#include <interface.h>

#define BTN_PIN 41

void _setup_gpio() {
    M5.begin(); // auto-detects the panel and backlight of either variant
    // The original AtomS3 (ESP32-S3FN8) has no PSRAM; the AtomS3R (PICO-1-N8R8)
    // has 8MB. The build has PSRAM ignore-not-found, so it boots on both.
    uint8_t irPin = 47;
    if (!esp_psram_is_initialized()) {
        irPin = 4;
        ota_tag = "atom-s3";
        device_name = "M5Stack AtomS3";
        launcherConsolePrintln("AtomS3 detected\n");
    } else {
        launcherConsolePrintln("AtomSS3R detected\n");
    }
    launcherGpioOutput(irPin);
    launcherGpioWrite(irPin, LOW); // IR LED off
    // M5Unified owns BtnA too, but M5.update() is never called: the 1-button HAL reads the pin.
    hal_buttons_init(DeviceButtons{BTN_PIN}, 1);
}

void _setBrightness(uint8_t brightval) { M5.Display.setBrightness((255 * brightval) / 100); }

void InputHandler(void) { hal_buttons_poll_1(DeviceButtons{BTN_PIN}); }

// No battery and no power switch. G41 is not an RTC GPIO, so nothing on the
// board can wake the chip: the reset button does.
void powerOff() {
    M5.Display.setBrightness(0);
    esp_deep_sleep_start();
}
