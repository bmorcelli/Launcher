#include "hal/bright/bright.h"
#include "hal/device.h"
#include "hal/inputs/encoder.h"
#include "hal/inputs/touch.h"
#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <interface.h>

#define ENCODER_INA 41
#define ENCODER_INB 40
#define ENCODER_KEY 42 // front button, also the WAKE button
#define POWER_HOLD_PIN 46
#define TOUCH_SDA 11 // bus shared with the RTC (0x51) and the RFID reader (0x28)
#define TOUCH_SCL 12
#define TOUCH_INT 14
#define TOUCH_ADDR 0x38

static DeviceEncoder encoderCfg() {
    DeviceEncoder cfg;
    cfg.pin_a = ENCODER_INA;
    cfg.pin_b = ENCODER_INB;
    cfg.pin_sel = ENCODER_KEY;
    return cfg;
}

static DeviceTouch touchCfg() {
    DeviceTouch cfg;
    cfg.pin_sda = TOUCH_SDA;
    cfg.pin_scl = TOUCH_SCL;
    cfg.pin_irq = TOUCH_INT;
    // Raw points are panel-native (rotation 0); each step turns clockwise.
    //                 rotation: 0      1      2      3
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

static bool touchReady = false;

void _setup_gpio() {
    // On battery the board only stays on while HOLD is high: latch it first.
    launcherGpioOutput(POWER_HOLD_PIN);
    launcherGpioWrite(POWER_HOLD_PIN, HIGH);

    hal_encoder_init(encoderCfg());
    touchReady = hal_touch_init(touchCfg(), TOUCH_ADDR);
    if (!touchReady) launcherConsolePrintln("Touch (FT3267 @ 0x38) NOT started");
}

void _post_setup_gpio() {
    hal_bright_attach(TFT_BL);
    hal_bright_set(TFT_BL, bright);
}

void _setBrightness(uint8_t brightval) { hal_bright_set(TFT_BL, brightval); }

void InputHandler(void) {
    hal_encoder_poll(encoderCfg());

    if (!touchReady) return;
    LTouchPoint t;
    const bool touchDown = hal_touch_read(touchCfg(), t);
    hal_touch_gesture(touchDown, t.x, t.y);
}

void powerOff() {
    hal_bright_set(TFT_BL, 0);
    // The button powers the board by itself while held, and a finger still on
    // the glass would wake it right back: wait (up to 5 s) for both releases.
    for (int i = 0; i < 500; i++) {
        if (launcherGpioRead(ENCODER_KEY) != LOW && launcherGpioRead(TOUCH_INT) != LOW) break;
        launcherDelayMs(10);
    }
    launcherDelayMs(50);
    launcherGpioWrite(POWER_HOLD_PIN, LOW); // on battery, power is cut here

    // Still running: USB or the DC input holds it up. The button (G42) is not
    // an RTC pin, so sleep until the screen is touched (or RST).
    rtc_gpio_pullup_en((gpio_num_t)TOUCH_INT);
    esp_sleep_enable_ext0_wakeup((gpio_num_t)TOUCH_INT, LOW);
    esp_deep_sleep_start();
}
