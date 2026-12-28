#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include <M5Unified.h>
#include <interface.h>

void _setup_gpio() {
    M5.begin();
    // StackChan: CoreS3 + ST25R3916 NFC (I2C 0x50) on the internal bus.
    if (M5.In_I2C.scanID(0x50)) {
        ota_tag = "stackchan";
        device_name = "M5Stack StackChan";
        launcherConsolePrintln("Detected StackChan NFC module.");
    } else {
        launcherConsolePrintln("M5Stack CoreS3 detected.");
    }
}

int getBattery() {
    int percent;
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
