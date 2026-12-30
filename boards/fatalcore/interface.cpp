#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <globals.h>
#include <interface.h>

#include <Wire.h>

// Buttons
#define SEL_BTN 0
#define UP_BTN 41
#define DW_BTN 40
#define R_BTN 38
#define L_BTN 39
#define ESC_BTN 21
#define BTN_ACT LOW

// I2C bus: INA219 power monitor
#define GROVE_SDA 47
#define GROVE_SCL 48
#define INA219_ADDR 0x40

// Radios and NFC: chip selects held inactive so the shared SPI bus stays quiet
#define CC1101_CS_PIN 9
#define CC1101_GDO0_PIN 42
#define NRF24_CSN_PIN 13
#define NRF24_CE_PIN 14
#define ST25R3916_CS_PIN 11

static DeviceButtons buttonsCfg() { return DeviceButtons{L_BTN, R_BTN, UP_BTN, DW_BTN, SEL_BTN, ESC_BTN}; }

void _setup_gpio() {
    hal_buttons_init(buttonsCfg(), 6);

    pinMode(TFT_CS, OUTPUT);
    digitalWrite(TFT_CS, HIGH);
    pinMode(SDCARD_CS, OUTPUT);
    digitalWrite(SDCARD_CS, HIGH);
    pinMode(CC1101_CS_PIN, OUTPUT);
    digitalWrite(CC1101_CS_PIN, HIGH);
    pinMode(NRF24_CSN_PIN, OUTPUT);
    digitalWrite(NRF24_CSN_PIN, HIGH);
    pinMode(NRF24_CE_PIN, OUTPUT);
    digitalWrite(NRF24_CE_PIN, LOW);
    pinMode(ST25R3916_CS_PIN, OUTPUT);
    digitalWrite(ST25R3916_CS_PIN, HIGH);

    Wire.begin(GROVE_SDA, GROVE_SCL);
}

// INA219 bus voltage register (0x02): 4 mV per LSB, value starts at bit 3
static int readBusMv() {
    Wire.beginTransmission(INA219_ADDR);
    Wire.write(0x02);
    if (Wire.endTransmission() != 0) return -1;
    if (Wire.requestFrom((int)INA219_ADDR, 2) != 2) return -1;
    uint8_t hi = Wire.read();
    uint8_t lo = Wire.read();
    return (((hi << 8) | lo) >> 3) * 4;
}

// Single Li-ion cell: 3.0 V = 0 %, 4.2 V = 100 %
int getBattery() {
    int mv = readBusMv();
    if (mv < 0) return 0;
    return constrain((mv - 3000) * 100 / 1200, 0, 100);
}

void InputHandler(void) { hal_buttons_poll_6(buttonsCfg()); }

void powerOff() {
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, LOW);
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_deep_sleep_start();
}

void checkReboot() {
    int countDown;
    /* Long press power off */
    if (digitalRead(ESC_BTN) == BTN_ACT) {
        uint32_t time_count = millis();
        while (digitalRead(ESC_BTN) == BTN_ACT) {
            // Display poweroff bar only if holding button
            if (millis() - time_count > 500) {
                tft->setTextSize(1);
                tft->setTextColor(FGCOLOR, BGCOLOR);
                countDown = (millis() - time_count) / 1000 + 1;
                if (countDown < 3)
                    tft->drawCentreString("PWR OFF IN " + String(countDown) + "/2", tftWidth / 2, 12, 1);
                else {
                    tft->fillScreen(BGCOLOR);
                    while (digitalRead(ESC_BTN) == BTN_ACT);
                    delay(200);
                    powerOff();
                }
                delay(10);
            }
        }

        // Clear text after releasing the button
        delay(30);
        tft->fillRect(60, 12, tftWidth - 60, LH, BGCOLOR);
    }
}
