#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "hal/inputs/touch.h"
#include "hal/power/gauge.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <display/Arduino_CO5300.h>
#include <esp_efuse.h>
#include <esp_efuse_table.h>
#include <esp_system.h>
#include <interface.h>

namespace {
constexpr int kAiButton = 7;
constexpr int kTouchIrq = 6;
constexpr int kRailEnable = 60; // active low
constexpr int kPowerRequest = 57; // open drain, low requests shutdown
constexpr uint8_t kTouchAddress = 0x5A;
bool touchReady = false;
const DeviceButtons buttonCfg{kAiButton};

DeviceTouch touchCfg() {
    DeviceTouch cfg;
    cfg.pin_irq = kTouchIrq;
    cfg.cst8xx_model = 2; // CST9220, skip probing other CST families
    // Match the vendor BSP's square-panel rotation map. Corner alignment
    // still needs physical validation.
    cfg.SwapXY[0] = false; cfg.MirrorX[0] = false; cfg.MirrorY[0] = false;
    cfg.SwapXY[1] = true;  cfg.MirrorX[1] = true;  cfg.MirrorY[1] = false;
    cfg.SwapXY[2] = false; cfg.MirrorX[2] = true;  cfg.MirrorY[2] = true;
    cfg.SwapXY[3] = true;  cfg.MirrorX[3] = false; cfg.MirrorY[3] = true;
    return cfg;
}
} // namespace

void _setup_gpio() {
    // v1.0 swaps LCD reset/clock and I2C pins. Refuse unknown or v1.0
    // eFuses before energizing the panel with the v1.2 pin map.
    uint16_t revision = 0;
    esp_err_t err = esp_efuse_read_field_blob(ESP_EFUSE_USER_DATA, &revision, 16);
    if (err != ESP_OK || (revision != 0x0101 && revision != 0x0102)) {
        launcherConsolePrintf("Unsupported Mosaico revision: read=%d value=0x%04X\n", err, revision);
        abort();
    }
    launcherConsolePrintf("Mosaico CoreBoard revision %u.%u\n", revision >> 8, revision & 0xFF);

    // Match the vendor BSP's v1.2 rail and shutdown states.
    digitalWrite(kPowerRequest, HIGH);
    pinMode(kPowerRequest, OUTPUT_OPEN_DRAIN);
    pinMode(kRailEnable, OUTPUT);
    digitalWrite(kRailEnable, LOW);
    launcherDelayMs(10);

    Wire.begin(56, 3);
    hal_gauge_init(DeviceGauge{});
    hal_buttons_init(buttonCfg, 1);
}

void _post_setup_gpio() {
    touchReady = hal_touch_init(touchCfg(), kTouchAddress);
    launcherConsolePrintf("Mosaico touch: %s\n", touchReady ? "ready" : "unavailable");
}

void _setBrightness(uint8_t percent) {
    auto *panel = static_cast<Arduino_CO5300 *>(tft->outputDriver());
    if (panel) panel->setBrightness((static_cast<unsigned>(percent) * 255) / 100);
}

int getBattery() { return hal_gauge_get_percent(); }
bool isCharging() { return hal_gauge_is_charging(); }

void InputHandler() {
    hal_buttons_poll_1(buttonCfg);
    if (touchReady) {
        // A held contact spans multiple polls. Deliver it once so a tap
        // cannot select a tile, open it and activate the row underneath.
        // The animated boot screen requests repeated input with LongPress.
        static bool contact = false;
        LTouchPoint point;
        const bool down = hal_touch_read(touchCfg(), point);
        if (down && (!contact || LongPress)) hal_touch_apply(point);
        contact = down;
    }
}

void powerOff() {
    digitalWrite(kPowerRequest, LOW);
    for (;;) launcherDelayMs(1000);
}

void reboot() { ESP.restart(); }
