#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <M5Unified.h>
#include <esp_sleep.h>
#include <interface.h>

#define BTN_PIN 41
#define IR_LED_PIN 47

void _setup_gpio() {
    M5.begin(); // auto-detects the panel and the LP5562 backlight
    launcherGpioOutput(IR_LED_PIN);
    launcherGpioWrite(IR_LED_PIN, LOW); // IR LED off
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
