#include "hal/device.h"
#include "hal/inputs/touch.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <esp_sleep.h>
#include <interface.h>

// GT1151 address (Espressif BSP). RST/INT aren't routed to the S31; the HAL
// also tries 0x5D if this one doesn't answer.
#define TOUCH_ADDR 0x14

// PLAY/SET/VOL-/VOL+ share one resistor ladder on KORVO_BTN_ADC. Measured
// with analogReadMilliVolts (11dB): VOL+ 349mV, VOL- 755mV, PLAY 1229mV,
// SET 1720mV, idle ~2000mV (the BSP's 0dB centers sit ~10% higher). Band
// edges are the midpoints between neighbours.
enum KorvoBtn { BTN_NONE = -1, BTN_VOLUP, BTN_VOLDOWN, BTN_PLAY, BTN_SET };

static int ladderButton(uint32_t mv) {
    if (mv < 150) return BTN_NONE; // floating/shorted, not a key
    if (mv < 550) return BTN_VOLUP;
    if (mv < 990) return BTN_VOLDOWN;
    if (mv < 1475) return BTN_PLAY;
    if (mv < 1860) return BTN_SET;
    return BTN_NONE;
}

static bool touchReady = false;

static DeviceTouch touchCfg() {
    DeviceTouch cfg;
    // Raw points are panel-native landscape (x 0-800, y 0-480). Measured on
    // hardware: rotation 1 (portrait) is x = raw_y, y = 800 - raw_x, and
    // rotation 0 is raw as-is; 2 and 3 are 180 degrees from 0 and 1.
    // rotation:        0      1      2      3
    bool swapXY[4] = {false, true, false, true};
    bool mirrorX[4] = {false, false, true, true};
    bool mirrorY[4] = {false, true, true, false};
    for (int i = 0; i < 4; i++) {
        cfg.SwapXY[i] = swapXY[i];
        cfg.MirrorX[i] = mirrorX[i];
        cfg.MirrorY[i] = mirrorY[i];
    }
    return cfg;
}

void _setup_gpio() {
    // Keep the speaker amplifiers off; nothing here plays audio.
    launcherGpioOutput(KORVO_PA_CTRL);
    launcherGpioWrite(KORVO_PA_CTRL, LOW);

    // microSD power switch, active low. Powered before SD_MMC.begin().
    launcherGpioOutput(KORVO_SD_PWR);
    launcherGpioWrite(KORVO_SD_PWR, LOW);

    analogSetPinAttenuation(KORVO_BTN_ADC, ADC_11db);

    Wire.begin(KORVO_I2C_SDA, KORVO_I2C_SCL);
}

void _post_setup_gpio() {
    touchReady = hal_touch_init(touchCfg(), TOUCH_ADDR);
    launcherConsolePrintf("Touch IC %s\n", touchReady ? "Started" : "not Started");
}

// Backlight is hard-wired on the SUB3 panel.
void _setBrightness(uint8_t brightval) { (void)brightval; }

// USB powered only, no gauge.
int getBattery() { return 0; }

// No power latch: the weak default would arm an ext0 wakeup on GPIO0, which
// is I2C SDA here. Sleep with no wake source; Reset brings it back.
void powerOff() {
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();
}

void InputHandler(void) {
    static int lastRaw = BTN_NONE;
    static int lastEvent = BTN_NONE;
    static uint32_t repeatAt = 0;
    constexpr uint32_t REPEAT_START_MS = 400;
    constexpr uint32_t REPEAT_MS = 200;

    const uint32_t now = launcherMillis();
    const int btn = ladderButton(analogReadMilliVolts(KORVO_BTN_ADC));

    // Two equal samples in a row: releasing a low key sweeps the node up
    // through the other bands on its way back to idle.
    const bool stable = btn == lastRaw;
    lastRaw = btn;
    if (stable && btn == BTN_NONE) lastEvent = BTN_NONE;

    if (stable && btn != BTN_NONE) {
        const bool isNew = btn != lastEvent;
        // Only Prev/Next auto-repeat; a repeated Sel/Esc lands in whatever
        // screen the first press opened.
        const bool canRepeat = btn == BTN_VOLUP || btn == BTN_VOLDOWN;
        if (isNew) repeatAt = now + REPEAT_START_MS;
        if (isNew || LongPress || (canRepeat && now >= repeatAt)) {
            if (!isNew) repeatAt = now + REPEAT_MS;
            lastEvent = btn;
            if (wakeUpScreen()) return;
            AnyKeyPress = true;
            switch (btn) {
                case BTN_VOLUP: PrevPress = true; break;
                case BTN_VOLDOWN: NextPress = true; break;
                case BTN_SET: SelPress = true; break;
                case BTN_PLAY: EscPress = true; break;
            }
            return;
        }
    }

    // Read the GT1151 every cycle, even inside the 250ms window: it republishes
    // the last frame of a tap once more after the buffer is released, and that
    // leftover has to be drained here instead of becoming a second tap later.
    static uint32_t touchAt = 0;
    LTouchPoint t;
    if (touchReady && hal_touch_read(touchCfg(), t) && (now - touchAt > 250 || LongPress)) {
        touchAt = now;
        hal_touch_apply(t);
    }
}
