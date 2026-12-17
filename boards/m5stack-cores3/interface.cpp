#include "idf/launcher_platform.h"
#include "powerSave.h"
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
    static long tm = launcherMillis();
    if (launcherMillis() - tm > 200 || LongPress) {
        M5.update();
        auto t = M5.Touch.getDetail();
        if (t.isPressed() || t.isHolding()) {
            tm = launcherMillis();

            if (!wakeUpScreen()) AnyKeyPress = true;
            else return;

            // Touch point global variable
            touchPoint.x = t.x;
            touchPoint.y = t.y;
            touchPoint.pressed = true;
            touchHeatMap(touchPoint);
        } else touchPoint.pressed = false;
    }
}

void powerOff() { M5.Power.powerOff(); }
