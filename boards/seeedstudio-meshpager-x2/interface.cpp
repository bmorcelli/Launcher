#include "hal/bright/bright.h"
#include "hal/inputs/buttons.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <interface.h>

#define I2C_SDA 17 // expander + RTC bus; sensors/audio sit on 47/48, unused here
#define I2C_SCL 18
#define BTN_RETURN 0 // active low, external pull-up
#define BTN_POWER 9  // active high
#define EXP_INT 2    // TCA6424A INT, open drain, low while an input changed
#define LORA_CS 6    // LR2021, unused here -- held high so it stays off the bus

// TCA6424A: 3 ports, pin n = port n/8, bit n%8. Registers per port at
// INPUT 0x00, OUTPUT 0x04, CONFIG 0x0C (1 = input); bit 7 of the command
// auto-increments across the three ports.
#define EXP_ADDR 0x22
#define EXP_REG_INPUT 0x00
#define EXP_REG_OUTPUT 0x04
#define EXP_REG_CONFIG 0x0C
#define EXP_AI 0x80

// Port 0
#define EXP_UP 0
#define EXP_DOWN 1
#define EXP_LEFT 2
#define EXP_RIGHT 3
#define EXP_CONFIRM 4
#define EXP_RETURN 5   // first revision only, unconnected since Return moved to GPIO0
#define EXP_CHG_STAT 6 // charger STAT, low while charging
// Port 1
#define EXP_SD_EN 5
#define EXP_LCD_EN 6
// Port 2
#define EXP_BAT_ADC_EN 1
#define EXP_PWR_HOLD 4
#define EXP_LCD_RST 5
#define EXP_LORA_RST 6

static uint8_t expOut[3];
static uint8_t expPort0 = 0xFF; // last read of port 0 (keys + charger), active low
static bool expanderReady = false;
void launcherInputLock();

static bool expWrite(uint8_t reg, const uint8_t *val) {
    Wire.beginTransmission(EXP_ADDR);
    Wire.write(reg | EXP_AI);
    Wire.write(val, 3);
    return Wire.endTransmission() == 0;
}

static void expReadPort0() {
    Wire.beginTransmission(EXP_ADDR);
    Wire.write(EXP_REG_INPUT);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(EXP_ADDR, 1) == 1) expPort0 = Wire.read();
}

/***************************************************************************************
** Function:    _setup_gpio()
** Location:    main.cpp
** Description: initial setup for the device
***************************************************************************************/
void _setup_gpio() {
    launcherGpioOutput(LORA_CS);
    launcherGpioWrite(LORA_CS, HIGH);
    launcherGpioInput(BTN_RETURN);
    launcherGpioInput(BTN_POWER);
    launcherGpioInputPullup(EXP_INT);

    Wire.begin(I2C_SDA, I2C_SCL);

    // Outputs first, then direction, so PWR_HOLD never glitches low. The
    // expander keeps its registers across a CPU reset; everything is
    // rewritten here. GNSS, audio amp and the sensor rail stay off, P05 is
    // driven low so it doesn't float on boards where it is unconnected.
    expOut[0] = 0;
    expOut[1] = 0;
    expOut[2] = bit(EXP_PWR_HOLD) | bit(EXP_BAT_ADC_EN) | bit(EXP_LORA_RST);
    // 1 = input: port 0 keys/STAT/SD detect, P12 IMU INT, P13 test point, P23 USB_IN
    const uint8_t config[3] = {(uint8_t)~bit(EXP_RETURN), 0x0C, 0x08};
    expanderReady = expWrite(EXP_REG_OUTPUT, expOut) && expWrite(EXP_REG_CONFIG, config);
    if (!expanderReady) {
        launcherConsolePrintln("TCA6424A NOT found @ 0x22 -- display/SD stay unpowered");
        return;
    }

    // Rails one at a time, as the vendor BSP does, then the ST7789P3 reset.
    launcherDelayMs(10);
    expOut[1] |= bit(EXP_SD_EN);
    expWrite(EXP_REG_OUTPUT, expOut);
    launcherDelayMs(100);
    expOut[1] |= bit(EXP_LCD_EN);
    expWrite(EXP_REG_OUTPUT, expOut);
    launcherDelayMs(20);
    expOut[2] |= bit(EXP_LCD_RST);
    expWrite(EXP_REG_OUTPUT, expOut);
    launcherDelayMs(120);

    expReadPort0();
}

/***************************************************************************************
** Function:    _post_setup_gpio()
** Location:    main.cpp
** Description: second stage gpio setup, run after TFT and before SD card initialization
***************************************************************************************/
void _post_setup_gpio() { hal_bright_attach(TFT_BL); }

/***************************************************************************************
** Function name: isCharging()
** location: display.cpp
** Description:   true while charging: draws a bolt on the battery icon.
***************************************************************************************/
bool isCharging() { return expanderReady && !(expPort0 & bit(EXP_CHG_STAT)); }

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
    // INT only drops when an input changes, so the bus is idle while nothing
    // is touched; the cached value covers held keys.
    if (expanderReady && !launcherGpioRead(EXP_INT)) expReadPort0();
    const uint8_t k = expanderReady ? ~expPort0 : 0;
    hal_buttons_apply_6(
        k & bit(EXP_LEFT),
        k & bit(EXP_RIGHT),
        k & bit(EXP_UP),
        k & bit(EXP_DOWN),
        k & bit(EXP_CONFIRM),
        !launcherGpioRead(BTN_RETURN) || launcherGpioRead(BTN_POWER)
    );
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
        // Reset low before the rails go, then drop PWR_HOLD: on battery the
        // board dies here.
        expOut[1] = 0;
        expOut[2] = 0;
        expWrite(EXP_REG_OUTPUT, expOut);
        launcherDelayMs(50);
    }
    // Still running: USB holds the rails up. Sleep until the power key.
    while (launcherGpioRead(BTN_POWER)) launcherDelayMs(10);
    esp_sleep_enable_ext1_wakeup(1ULL << BTN_POWER, ESP_EXT1_WAKEUP_ANY_HIGH);
    esp_deep_sleep_start();
}
