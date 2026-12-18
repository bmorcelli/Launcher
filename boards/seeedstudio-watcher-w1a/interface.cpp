#include "display.h"
#include "hal/bright/bright.h"
#include "hal/device.h"
#include "hal/inputs/encoder.h"
#include "hal/inputs/touch.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <interface.h>

#define I2C_SDA 47 // expander + RTC bus
#define I2C_SCL 48
#define TOUCH_SDA 39 // SPD2010 touch, own bus
#define TOUCH_SCL 38
#define EXP_INT 2 // PCA9535 INT, open drain, low while an input changed
#define KNOB_A 41
#define KNOB_B 42
#define AI_CS 21 // HX6538 on the SD card's SPI bus -- held high so it stays off it

// PCA9535 @ 0x21: INPUT 0x00/0x01, OUTPUT 0x02/0x03, CONFIG 0x06/0x07
// (1 = input); register pairs auto-increment. Pin map from Seeed's BSP.
#define EXP_ADDR 0x21
#define EXP_REG_INPUT 0x00
#define EXP_REG_OUTPUT 0x02
#define EXP_REG_CONFIG 0x06
// Port 0 (all inputs)
#define EXP_CHRG_DET 0 // high while charging (BSP: bsp_system_is_charging)
#define EXP_KNOB_BTN 3 // active low
// Port 1
#define EXP_PWR_SDCARD 0
#define EXP_PWR_LCD 1
#define EXP_PWR_SYSTEM 2 // main power latch
#define EXP_PWR_AI_CHIP 3
#define EXP_PWR_CODEC_PA 4
#define EXP_BAT_DET 5 // input
#define EXP_PWR_GROVE 6
#define EXP_PWR_BAT_ADC 7

static uint8_t expPort0 = 0xFF; // last read of port 0
static bool expanderReady = false;
void launcherInputLock();

static bool expWrite(uint8_t reg, uint8_t p0, uint8_t p1) {
    Wire.beginTransmission(EXP_ADDR);
    Wire.write(reg);
    Wire.write(p0);
    Wire.write(p1);
    return Wire.endTransmission() == 0;
}

static void expReadPort0() {
    Wire.beginTransmission(EXP_ADDR);
    Wire.write(EXP_REG_INPUT);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(EXP_ADDR, 1) == 1) expPort0 = Wire.read();
}

static DeviceEncoder encoderCfg() {
    DeviceEncoder cfg;
    cfg.pin_a = KNOB_A;
    cfg.pin_b = KNOB_B;
    cfg.pin_sel = -1; // the knob button is on the expander, read below
    cfg.pin_esc = -1;
    return cfg;
}

static DeviceTouch touchCfg() {
    DeviceTouch cfg;
    cfg.pin_sda = TOUCH_SDA;
    cfg.pin_scl = TOUCH_SCL;
    cfg.i2c_bus = &Wire1;
    // Raw points are panel-native; the canvas rotates clockwise per step.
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

/***************************************************************************************
** Function:    _setup_gpio()
** Location:    main.cpp
** Description: initial setup for the device
***************************************************************************************/

void _setup_gpio() {
    _fp = 2;
    _fm = 3;
    _fg = 4;
    launcherGpioOutput(AI_CS);
    launcherGpioWrite(AI_CS, HIGH);
    launcherGpioInputPullup(EXP_INT);
    hal_encoder_init(encoderCfg());

    // As the BSP does: park every SPD2010 line (QSPI, CS, backlight, touch
    // I2C) low before its rail cycles, or the chip is fed through its pins
    // and never sees a clean power-on reset -- it has no reset line.
    static const uint8_t panelPins[] = {
        TFT_SCLK, TFT_D0, TFT_D1, TFT_D2, TFT_D3, TFT_CS, TFT_BL, TOUCH_SDA, TOUCH_SCL
    };
    for (uint8_t p : panelPins) {
        pinMode(p, OUTPUT);
        launcherGpioWrite(p, LOW);
    }

    Wire.begin(I2C_SDA, I2C_SCL);

    // Same sequence as the BSP: every rail off, the system latch on, then the
    // peripheral rails. A warm reset therefore power-cycles the panel (its
    // only reset) and the SD card. The speaker amp stays off.
    expanderReady = expWrite(EXP_REG_OUTPUT, 0x00, bit(EXP_PWR_SYSTEM)) &&
                    expWrite(EXP_REG_CONFIG, 0xFF, bit(EXP_BAT_DET));
    if (!expanderReady) {
        launcherConsolePrintln("PCA9535 NOT found @ 0x21 -- display/SD stay unpowered");
        return;
    }
    launcherDelayMs(100);
    expanderReady = expWrite(
        EXP_REG_OUTPUT,
        0x00,
        bit(EXP_PWR_SYSTEM) | bit(EXP_PWR_SDCARD) | bit(EXP_PWR_LCD) | bit(EXP_PWR_AI_CHIP) |
            bit(EXP_PWR_GROVE) | bit(EXP_PWR_BAT_ADC)
    );
    if (!expanderReady) {
        launcherConsolePrintln("PCA9535 failed to enable LCD/SD power");
        return;
    }
    launcherDelayMs(50);
    expReadPort0();
}

/***************************************************************************************
** Function:    _post_setup_gpio()
** Location:    main.cpp
** Description: second stage gpio setup, run after TFT and before SD card initialization
***************************************************************************************/
void _post_setup_gpio() {
    hal_bright_attach(TFT_BL);
    if (!expanderReady) return;
    // Repeat DISPON after the driver's 120 ms sleep-out delay, as in Seeed's BSP.
    tft->dataBus()->sendCommand(0x29); // DISPON
    launcherDelayMs(50);
    if (!hal_touch_init(touchCfg())) launcherConsolePrintln("Touch (SPD2010 @ 0x53) NOT started");
}

/***************************************************************************************
** Function name: isCharging()
** location: display.cpp
** Description:   true while charging: draws a bolt on the battery icon.
***************************************************************************************/
bool isCharging() { return expanderReady && (expPort0 & bit(EXP_CHRG_DET)); }

/*********************************************************************
** Function: setBrightness
** location: settings.cpp
** set brightness value
**********************************************************************/
void _setBrightness(uint8_t brightval) { hal_bright_set(TFT_BL, brightval); }

/*********************************************************************
** Function: InputHandler
** Handles the variables PrevPress, NextPress, SelPress, AnyKeyPress and EscPress
**********************************************************************/
void InputHandler(void) {
    hal_encoder_poll(encoderCfg());

    // Knob button: released before 600ms = Sel, held 600ms = Esc (once per
    // press), held 5 s = power off.
    static uint32_t downAt = 0;
    static bool escFired = false;
    if (expanderReady && !launcherGpioRead(EXP_INT)) expReadPort0();
    const bool btn = expanderReady && !(expPort0 & bit(EXP_KNOB_BTN));
    const uint32_t now = launcherMillis();
    if (btn) {
        if (!downAt) downAt = now;
        // Held 5 s: power off (drops the latch; on USB it deep-sleeps instead).
        if (now - downAt >= 5000) powerOff();
        if (!escFired && now - downAt >= 600) {
            escFired = true;
            if (!wakeUpScreen()) {
                AnyKeyPress = true;
                EscPress = true;
            }
        }
    } else if (downAt) {
        if (!escFired && !wakeUpScreen()) {
            AnyKeyPress = true;
            SelPress = true;
        }
        downAt = 0;
        escFired = false;
    }

    // One applied touch when the finger lands, then hold-to-repeat every
    // 250ms after 500ms (same rules as boards/seeedstudio-wio-tracker-l2).
    static bool touchWasDown = false;
    static uint32_t touchDownAt = 0, touchAppliedAt = 0;
    LTouchPoint t;
    const bool touchDown = hal_touch_read(touchCfg(), t);
    const bool touchEdge = touchDown && !touchWasDown;
    touchWasDown = touchDown;
    if (!touchDown) return;
    if (touchEdge) touchDownAt = now;
    const bool repeat = now - touchDownAt > 500 && now - touchAppliedAt > 250;
    if (touchEdge || repeat || LongPress) {
        touchAppliedAt = now;
        hal_touch_apply(t);
    }
}

/*********************************************************************
** Function: powerOff
** location: mykeyboard.cpp
** Turns off the device (or try to)
**********************************************************************/
void powerOff() {
    launcherInputLock();
    isSleeping = true;
    hal_bright_set(TFT_BL, 0);
    if (expanderReady) {
        // Dropping the system latch powers the board off on battery.
        expWrite(EXP_REG_OUTPUT, 0x00, 0x00);
        launcherDelayMs(50);
        // Still running: USB holds it up. Sleep until any expander input
        // changes (knob press); reading the port releases INT first.
        while (!(expPort0 & bit(EXP_KNOB_BTN))) {
            expReadPort0();
            launcherDelayMs(10);
        }
        expReadPort0();
    }
    esp_sleep_enable_ext0_wakeup((gpio_num_t)EXP_INT, LOW);
    esp_deep_sleep_start();
}
