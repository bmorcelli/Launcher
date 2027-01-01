#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <M5Unified.h>
#include <interface.h>

constexpr uint32_t kBtnLongPressMs = 500;
volatile bool stopwatchBootScreen = false;

void _setup_gpio() {
    _fp = 2;
    _fm = 3;
    _fg = 4;
    M5.begin();
    M5.BtnA.setDebounceThresh(8);
    M5.BtnB.setDebounceThresh(8);
    M5.BtnA.setHoldThresh(kBtnLongPressMs);
    M5.BtnB.setHoldThresh(kBtnLongPressMs);
}

int getBattery() {
    int percent = M5.Power.getBatteryLevel();
    return (percent < 0) ? 0 : (percent >= 100) ? 100 : percent;
}

bool isCharging() { return M5.Power.isCharging() == m5::Power_Class::is_charging; }

void _setBrightness(uint8_t brightval) { M5.Display.setBrightness(brightval); }

void InputHandler(void) {
    static bool btnALongPressFired = false;
    static bool btnBLongPressFired = false;

    M5.update();
    // Taps and swipes for the round screens (see hal/inputs/touch_gesture.h).
    auto touch = M5.Touch.getDetail();
    hal_touch_gesture(touch.isPressed() || touch.isHolding(), touch.x, touch.y);

    bool emitNext = false;
    bool emitSel = false;
    bool emitPrev = false;
    bool emitEsc = false;

    bool btnAActive = M5.BtnA.isPressed() || M5.BtnA.isHolding();
    bool btnBActive = M5.BtnB.isPressed() || M5.BtnB.isHolding();

    if (M5.BtnA.wasPressed()) btnALongPressFired = false;
    if (btnAActive && !btnALongPressFired && M5.BtnA.pressedFor(kBtnLongPressMs)) {
        btnALongPressFired = true;
        emitSel = true;
    }
    if (M5.BtnA.wasReleased() && !btnALongPressFired) emitNext = true;

    if (M5.BtnB.wasPressed()) btnBLongPressFired = false;
    if (btnBActive && !btnBLongPressFired && M5.BtnB.pressedFor(kBtnLongPressMs)) {
        btnBLongPressFired = true;
        emitEsc = true;
    }
    if (M5.BtnB.wasReleased() && !btnBLongPressFired) emitPrev = true;

    // OR in: the touch gesture above may already have published a tap or swipe.
    const bool btnAny = btnAActive || btnBActive || emitNext || emitSel || emitPrev || emitEsc;
    if (!btnAny) return;
    if ((btnAActive || btnBActive) && wakeUpScreen()) return;

    // A held yellow button must get to Select before the generic app shortcut runs.
    if (stopwatchBootScreen && btnAActive && !emitSel && !btnBActive) return;
    AnyKeyPress = true;

    if (emitNext) NextPress = true;
    if (emitSel) SelPress = true;
    if (emitPrev) PrevPress = true;
    if (emitEsc) EscPress = true;
}

void powerOff() { M5.Power.powerOff(); }
