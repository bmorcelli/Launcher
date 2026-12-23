#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <M5Unified.h>
#include <interface.h>

void _setup_gpio() { M5.begin(); }

int getBattery() {
    int percent = M5.Power.getBatteryLevel();
    return (percent < 0) ? 0 : (percent >= 100) ? 100 : percent;
}

bool isCharging() { return M5.Power.isCharging() == m5::Power_Class::is_charging; }

void _setBrightness(uint8_t brightval) { M5.Display.setBrightness((255 * brightval) / 100); }

// BtnA = G1 (OK), BtnB = G4 (Prev), BtnC = G5 (Next); Prev + Next = Esc.
void InputHandler(void) {
    M5.update();
    static unsigned long tm = 0;
    if (launcherMillis() - tm < 200 && !LongPress) return;

    bool okPressed = M5.BtnA.isPressed();
    bool prevPressed = M5.BtnB.isPressed();
    bool nextPressed = M5.BtnC.isPressed();

    bool anyPressed = okPressed || prevPressed || nextPressed;
    if (anyPressed) tm = launcherMillis();
    if (anyPressed && wakeUpScreen()) return;

    AnyKeyPress = anyPressed;
    EscPress = prevPressed && nextPressed;
    if (EscPress) return;
    PrevPress = prevPressed;
    NextPress = nextPressed;
    SelPress = okPressed;
}

void powerOff() { M5.Power.powerOff(); }
