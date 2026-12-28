#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include <M5Unified.h>
#include <interface.h>

void _setup_gpio() {
    M5.begin(); // Need to test if SDCard inits with the new setup
}

int getBattery() {
    int percent = 0;
    percent = M5.Power.getBatteryLevel();
    return (percent < 0) ? 0 : (percent >= 100) ? 100 : percent;
}

bool isCharging() { return M5.Power.isCharging() == m5::Power_Class::is_charging; }

void _setBrightness(uint8_t brightval) { M5.Display.setBrightness(brightval); }

void InputHandler(void) {
    M5.update();
    const auto &t = M5.Touch.getDetail();
    hal_touch_tap_or_drag(t.isPressed(), t.x, t.y);
}

void powerOff() { M5.Power.powerOff(); }
