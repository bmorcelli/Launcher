#include "hal/bright/bright.h"
#include "hal/inputs/buttons.h"
#include "hal/inputs/touch.h"
#include "hal/power/gauge.h"
#include "idf/launcher_platform.h"
#include <SD_MMC.h>
#include <Wire.h>
#include <esp_sleep.h>
#include <interface.h>

static constexpr gpio_num_t sdPower = GPIO_NUM_56;
static constexpr gpio_num_t speakerEnable = GPIO_NUM_57;
static constexpr DeviceButtons buttons = {.btn1 = 61}; // BOOT also connects to RS485 DE
// Pulse reset during address selection only. SensorLib would otherwise pulse it after every touch read.
static void resetTouch(bool level) {
    launcherGpioOutput(46);
    launcherGpioWrite(46, level);
}
static constexpr DeviceTouch touch = {
    .pin_irq = 2,
    .MirrorX = {false, false, true,  true },
    .MirrorY = {false, true,  true,  false},
    .SwapXY = {false, true,  false, true },
    .gt911_int_sync = true,
    .reset_cb = resetTouch,
};
static constexpr HalBrightCurve backlight = {0, 255, 2.2f, true};
static bool touchReady = false;

void _setup_gpio() {
    // Release the rail holds left by powerOff() before initializing the panel and card.
    gpio_hold_dis(static_cast<gpio_num_t>(TFT_BL));
    gpio_hold_dis(sdPower);
    launcherGpioOutput(TFT_BL);
    launcherGpioWrite(TFT_BL, HIGH);
    launcherGpioOutput(speakerEnable);
    launcherGpioWrite(speakerEnable, LOW);
    launcherGpioOutput(sdPower);
    launcherGpioWrite(sdPower, LOW);
    hal_buttons_init(buttons, 1);
    Wire.begin(SDA, SCL, 400000);
}

void _post_setup_gpio() {
    hal_bright_attach(TFT_BL);
    touchReady = hal_touch_init(touch, 0x5D);
    launcherConsolePrintln(touchReady ? "GT911 ready" : "GT911 unavailable");
}

void _setBrightness(uint8_t percent) { hal_bright_set(TFT_BL, percent, backlight); }

int getBattery() { return hal_gauge_get_percent(); }

bool isCharging() { return hal_gauge_is_charging(); }

void InputHandler() {
    hal_buttons_poll_1(buttons);
    if (!touchReady) return;

    // Drain reports even when a held finger should not type another key.
    static bool held = false;
    static uint32_t lastContact = 0;
    LTouchPoint point;
    const uint32_t now = launcherMillis();
    if (hal_touch_read(touch, point)) {
        if (!held || LongPress) hal_touch_apply(point);
        held = true;
        lastContact = now;
    } else if (now - lastContact >= 75) {
        held = false;
    }
}

void powerOff() {
    SD_MMC.end();
    launcherGpioWrite(sdPower, HIGH);
    gpio_hold_en(sdPower);
    ledcDetach(TFT_BL);
    launcherGpioOutput(TFT_BL);
    launcherGpioWrite(TFT_BL, HIGH);
    gpio_hold_en(static_cast<gpio_num_t>(TFT_BL));
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start(); // RESET wakes the board.
}
