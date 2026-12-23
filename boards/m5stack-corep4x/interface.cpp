#include "hal/inputs/touch.h"
#include "idf/launcher_platform.h"
#include "p4x_network.h"
#include <M5Unified.h>
#include <interface.h>

static_assert(BOARD_ID == static_cast<int>(m5::board_t::board_M5CoreP4X), "Check M5GFX board ID");

void _setup_gpio() {
    _fp = 2;
    _fm = 3;
    _fg = 4;

    // M5Unified powers the shared Ethernet/TF rail and sets up the ST7102 and CST3530.
    // Keep the external 5 V outputs and unused audio hardware off.
    auto cfg = M5.config();
    cfg.fallback_board = m5::board_t::board_M5CoreP4X;
    cfg.external_display_value = 0;
    cfg.output_power = false;
    cfg.internal_mic = false;
    cfg.internal_spk = false;
    cfg.internal_imu = false;
    M5.begin(cfg);

    // CST3530 already reports 0..479 on both axes. An exact identity avoids
    // a one-pixel rounding error in the fitted matrix. M5GFX still rotates XY.
    if (M5.Touch.isEnabled()) {
        float identity[6] = {1, 0, 0, 0, 1, 0};
        M5.Display.panel()->setCalibrateAffine(identity);
    }

    launcherConsolePrintf(
        "CoreP4X: display %dx%d, touch %s\n",
        M5.Display.width(),
        M5.Display.height(),
        M5.Touch.isEnabled() ? "enabled" : "unavailable"
    );
    p4xNetworkSetup();
}

void _setBrightness(uint8_t percent) {
    // Launcher stores a percentage. M5GFX expects the full 8-bit PWM range.
    M5.Display.setBrightness(percent >= 100 ? 255 : (percent * 255 + 50) / 100);
}

int getBattery() { return M5.Power.getBatteryLevel(); }

bool isCharging() { return M5.Power.isCharging() == m5::Power_Class::is_charging; }

void InputHandler() {
    M5.update();
    if (!M5.Touch.getCount()) return;
    const auto &t = M5.Touch.getDetail();
    // Emit one event per tap unless Launcher explicitly polls a hold.
    if (!t.wasPressed() && !(LongPress && t.isPressed())) return;
    if (t.x < 0 || t.x >= TFT_WIDTH || t.y < 0 || t.y >= TFT_HEIGHT) return;
    LTouchPoint point;
    point.x = t.x;
    point.y = t.y;
    hal_touch_apply(point);
}

void powerOff() { M5.Power.powerOff(); }
