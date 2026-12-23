#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "hal/inputs/touch.h"
#include "hal/power/gauge.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <atomic>
#include <display/Arduino_CO5300.h>
#include <driver/gpio.h>
#include <esp32-hal-i2c.h>
#include <esp_efuse.h>
#include <esp_efuse_table.h>
#include <esp_system.h>
#include <interface.h>

namespace {
constexpr int kAiButton = 7;
constexpr int kBootButton = 61;
constexpr int kTouchIrq = 6;
constexpr int kRailEnable = 60;                   // active low
constexpr gpio_num_t kPowerRequest = GPIO_NUM_57; // shares the active-low POWER switch
const DeviceButtons buttonCfg{kAiButton};
const DeviceButtons bootButtonCfg{kBootButton};

// Espressif's esp_lcd_touch_cst9220 uses the project ID to select the report
// page and ACK policy. The generic SensorLib D1FC signature check rejects
// controllers that publish their image information in D228 instead.
constexpr uint8_t kTouchAddress = 0x5A;
constexpr uint8_t kWireBus = 0;
constexpr uint32_t kTransferMs = 25;
std::atomic<bool> touchReady{false};
bool legacyTouch = false;
uint32_t lastProbe = 0;

// Use the same bus lock as Wire but a caller-owned receive buffer. The
// battery gauge can use Wire from the other task while a report is decoded.
bool touchWrite(uint16_t reg, bool ack = false) {
    const uint8_t cmd[] = {uint8_t(reg >> 8), uint8_t(reg), 0xAB};
    return i2cWrite(kWireBus, kTouchAddress, cmd, ack ? 3 : 2, kTransferMs) == ESP_OK;
}

bool touchRead(uint16_t reg, uint8_t *data, size_t len) {
    size_t count = 0;
    // The BSP writes the 16-bit address with STOP, then reads one burst.
    return touchWrite(reg) && i2cRead(kWireBus, kTouchAddress, data, len, kTransferMs, &count) == ESP_OK &&
           count == len;
}

bool startTouch() {
    lastProbe = launcherMillis();
    // No dedicated touch reset pin. Wake after a warm restart, then enter
    // the information page. A cold controller can ignore the wake command.
    touchWrite(0xD109);
    launcherDelayMs(10);
    if (!touchWrite(0xD101)) return false;
    launcherDelayMs(10);
    uint8_t id[4];
    if (!touchRead(0xD204, id, sizeof(id))) return false;
    const uint16_t chip = id[2] | (id[3] << 8);
    const uint16_t project = id[0] | (id[1] << 8);
    if (chip != 0x9220 && chip != 0x9217) return false;
    legacyTouch = project == 0x542F;
    if (legacyTouch) {
        if (!touchWrite(0xD109)) return false;
        launcherDelayMs(10);
    }
    launcherConsolePrintf("Mosaico touch CST%04X project %04X\n", chip, project);
    return true;
}

void pollTouch() {
    static bool held = false;
    static bool wakeOnly = false;
    static uint8_t errors = 0;
    if (!touchReady) {
        if (launcherMillis() - lastProbe < 500) return;
        touchReady = startTouch();
        if (!touchReady) return;
    }
    uint8_t frame[15];
    if (!touchRead(0xD000, frame, sizeof(frame)) || (!legacyTouch && !touchWrite(0xD000, true))) {
        if (++errors >= 4) {
            touchReady = false;
            lastProbe = launcherMillis();
            errors = 0;
        }
        return; // A bus error is not a finger release.
    }
    errors = 0;
    // An ACK-only response or an incomplete frame carries no new sample.
    if (frame[0] == 0xAB) return;
    if (frame[6] != 0xAB) {
        for (unsigned i = 0; i < 7; ++i)
            if (frame[i] != 0) return;
        held = false;
        return;
    }
    const uint8_t count = frame[5] & 0x7F;
    if (count > 2) return;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *p = frame + (i ? 7 : 0);
        // Releases can retain count, track ID and XY. Both 6 and 7 are down.
        if ((p[0] & 0x0E) != 6) continue;
        const uint16_t x = (p[1] << 4) | (p[3] >> 4);
        const uint16_t y = (p[2] << 4) | (p[3] & 15);
        if (x >= TFT_WIDTH || y >= TFT_HEIGHT || (held && (wakeOnly || !LongPress))) return;
        LTouchPoint point;
        switch (rotation & 3) {
            case 1:
                point.x = TFT_HEIGHT - 1 - y;
                point.y = x;
                break;
            case 2:
                point.x = TFT_WIDTH - 1 - x;
                point.y = TFT_HEIGHT - 1 - y;
                break;
            case 3:
                point.x = y;
                point.y = TFT_WIDTH - 1 - x;
                break;
            default:
                point.x = x;
                point.y = y;
                break;
        }
        held = true;
        wakeOnly = !hal_touch_apply(point);
        return;
    }
    held = false;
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

    // The power key and the open-drain shutdown signal share a line. Preload
    // the released level before enabling the output, as in the Espressif BSP.
    // Arduino digitalWrite ignores pins that have not yet been registered.
    gpio_config_t power{};
    power.pin_bit_mask = 1ULL << kPowerRequest;
    power.mode = GPIO_MODE_OUTPUT_OD;
    ESP_ERROR_CHECK(gpio_set_level(kPowerRequest, 1));
    ESP_ERROR_CHECK(gpio_config(&power));
    ESP_ERROR_CHECK(gpio_hold_dis(kPowerRequest));
    pinMode(kRailEnable, OUTPUT);
    digitalWrite(kRailEnable, LOW);
    launcherDelayMs(10);

    pinMode(kTouchIrq, INPUT);
    Wire.begin(56, 3, 400000);
    hal_gauge_init(DeviceGauge{});
    hal_buttons_init(buttonCfg, 1);
    hal_buttons_init(bootButtonCfg, 1);
}

void _post_setup_gpio() {
    touchReady = startTouch();
    if (!touchReady) launcherConsolePrintln("Mosaico touch unavailable, retrying");
}

void _setBrightness(uint8_t percent) {
    auto *panel = static_cast<Arduino_CO5300 *>(tft->outputDriver());
    if (panel) panel->setBrightness((static_cast<unsigned>(percent) * 255) / 100);
}

int getBattery() { return hal_gauge_get_percent(); }
bool isCharging() { return hal_gauge_is_charging(); }

void InputHandler() {
    // The ROM samples BOOT at reset. Once Launcher is running, either
    // button can operate the entire menu with the same single-key gestures.
    hal_buttons_poll_1(launcherGpioRead(kBootButton) == LOW ? bootButtonCfg : buttonCfg);
    // A short click becomes Next only after the double-click window.
    if (NextPress) AnyKeyPress = true;
    pollTouch();
}

void powerOff() {
    ESP_ERROR_CHECK(gpio_set_level(kPowerRequest, 0));
    for (;;) launcherDelayMs(1000);
}

void reboot() { ESP.restart(); }
