#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <XPowersLib.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <interface.h>

// Rocker: Up / OK (press) / Down, active low with pull-ups. BOOT (GPIO0) works as Back; the PWR
// key, as seen by the ESP32, raises the same GPIO0 level.
#define BTN_UP 4
#define BTN_OK 5
#define BTN_DOWN 6
#define BTN_BOOT 0

// AXP2101 on the sensor I2C bus.
#define PMIC_SDA 41
#define PMIC_SCL 42

static XPowersAXP2101 axp;
static bool axpReady = false;

// Pin setup only (pull-ups); InputHandler() reads the keys itself.
static DeviceButtons buttonsCfg() { return DeviceButtons{BTN_UP, BTN_DOWN, BTN_OK}; }

/***************************************************************************************
** Function name: _setup_gpio()
** Description:   Releases held pins and sets the AXP2101 rails before the display starts.
***************************************************************************************/
void _setup_gpio() {
    // Firmwares launched from here (CrossPoint's freeink-sdk, for one) hold the panel reset and
    // other lines through deep sleep; release them, as on the reTerminal Sticky (PR #490).
    const int heldPins[] = {
        TFT_SCLK,
        TFT_MOSI,
        TFT_CS,
        TFT_DC,
        TFT_RST,
        TFT_BUSY,
        BTN_UP,
        BTN_OK,
        BTN_DOWN,
        PMIC_SDA,
        PMIC_SCL,
        PIN_SD_CLK,
        PIN_SD_CMD,
        PIN_SD_D0,
        PIN_SD_D1,
        PIN_SD_D2,
        PIN_SD_D3
    };
    for (int pin : heldPins) gpio_hold_dis((gpio_num_t)pin);
    gpio_deep_sleep_hold_dis();

    // The PMIC state survives from whatever firmware ran before, so set every rail again:
    // DC1 and ALDO1..3 at 3.3 V, as the vendor examples do (they do not say which rail feeds
    // the panel, the SD card or the codec, so all of them are set).
    Wire.begin(PMIC_SDA, PMIC_SCL);
    axpReady = axp.init(Wire, PMIC_SDA, PMIC_SCL);
    if (axpReady) {
        axp.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_4V36);
        axp.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_900MA);
        axp.setSysPowerDownVoltage(2800);
        axp.setDC1Voltage(3300);
        axp.enableDC1();
        axp.setALDO1Voltage(3300);
        axp.enableALDO1();
        axp.setALDO2Voltage(3300);
        axp.enableALDO2();
        axp.setALDO3Voltage(3300);
        axp.enableALDO3();

        axp.disableTSPinMeasure(); // no NTC on this board; otherwise charging is blocked
        axp.enableBattDetection();
        axp.enableBattVoltageMeasure();
        axp.enableVbusVoltageMeasure();
        axp.enableSystemVoltageMeasure();
        axp.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);
        // The battery is user-supplied: charge at the vendor firmware's 200 mA.
        axp.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_200MA);

        // PWR: a 1 s hold powers the board on. While it runs, the AXP2101 does not see
        // PWR (it only pulls GPIO0, like BOOT), so there is no hold-to-power-off to set up.
        axp.setPowerKeyPressOnTime(XPOWERS_POWERON_1S);
        axp.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
        axp.clearIrqStatus();
    } else {
        launcherConsolePrintln("AXP2101 init failed: e-paper rail may be off");
    }

    launcherGpioInputPullup(BTN_BOOT);
    hal_buttons_init(buttonsCfg(), 3);

    // Let the 3.3 V rails settle before the panel and the SD card start.
    launcherDelayMs(50);
}

/***************************************************************************************
** Function name: _post_setup_gpio()
** Description:   GxEPD2 clocks SPI at its 4 MHz default and the HAL never changes it;
**                each refresh moves 144 KB. The SSD1677 takes 20 MHz writes (Waveshare's
**                demo and CrossPoint run this board at 20 MHz).
***************************************************************************************/
void _post_setup_gpio() {
    if (GxEPD2_GFX *panel = tft->native()) {
        panel->epd2.selectSPI(SPI, SPISettings(20000000, MSBFIRST, SPI_MODE0));
    }
}

/***************************************************************************************
** Function name: getBattery()
** Description:   Battery percentage from the AXP2101 gauge (0 without a battery).
***************************************************************************************/
int getBattery() {
    if (!axpReady || !axp.isBatteryConnect()) return 0;
    const int percent = axp.getBatteryPercent();
    return percent < 0 ? 0 : (percent > 100 ? 100 : percent);
}

bool isCharging() { return axpReady && axp.isCharging(); }

// No frontlight.
void _setBrightness(uint8_t brightval) { (void)brightval; }

/***************************************************************************************
** Function name: InputHandler()
** Description:   Rocker as Prev/Next/Sel, BOOT as Esc, edge-triggered and latched.
**                hal_buttons_poll_3 rewrote every flag from the level each 200 ms, so a
**                tap made while the loop was blocked in a ~0.5-2 s e-paper refresh was
**                wiped on release. Here a press raises its flag once, on the edge, and
**                the flag stays set until the menu consumes it (taskInputHandler keeps
**                unread flags on e-paper). While LongPress is set the callers (hold to
**                exit, SD long press, keyboard) want the live level, as before.
***************************************************************************************/
void InputHandler(void) {
    struct Key {
        uint8_t pin;
        volatile bool *flag;
        bool down;
        unsigned long releasedAt;
    };
    static Key keys[] = {
        {BTN_UP,   &PrevPress, false, 0},
        {BTN_DOWN, &NextPress, false, 0},
        {BTN_OK,   &SelPress,  false, 0},
        {BTN_BOOT, &EscPress,  false, 0},
    };
    // The rocker has a direction. Rotations 1 and 2 turn the picture of 3 and 0 upside down, so
    // the rocker's ends swap places relative to it: swap Prev and Next there, so a push towards
    // the top of the picture still moves up. (The bootloader's boot key is still the GPIO.)
    // A rocker end held since reset is that boot key, and the boot screen reads it as the GPIO
    // it is (Up waits for OK, Down opens the app picker), so the swap waits until the rocker
    // has been let go once.
    static bool started = false;
    static bool heldSinceReset = false;
    const bool rockerDown = launcherGpioRead(BTN_UP) == 0 || launcherGpioRead(BTN_DOWN) == 0;
    if (!started) heldSinceReset = rockerDown;
    else if (!rockerDown) heldSinceReset = false;
    started = true;
    const bool flipped = (rotation == 1 || rotation == 2) && !heldSinceReset;
    keys[0].flag = flipped ? &NextPress : &PrevPress;
    keys[1].flag = flipped ? &PrevPress : &NextPress;
    const unsigned long now = launcherMillis();
    for (Key &k : keys) {
        const bool down = launcherGpioRead(k.pin) == 0;
        const bool edge = down && !k.down && now - k.releasedAt >= 30; // debounce
        if (!down && k.down) k.releasedAt = now;
        k.down = down;
        if (LongPress) {
            *k.flag = down;
            if (down) AnyKeyPress = true;
            continue;
        }
        if (!edge || wakeUpScreen()) continue;
        *k.flag = true;
        AnyKeyPress = true;
    }
}

/***************************************************************************************
** Function name: powerOff()
** Description:   Deep sleep until a rocker press (not an AXP2101 power-off, see below).
***************************************************************************************/
void powerOff() {
    while (launcherGpioRead(BTN_OK) == 0) launcherDelayMs(50);
    launcherDelayMs(100);

    tft->fillScreen(BGCOLOR);
    initDisplay(true);
    tft->setTextSize(FG);
    tft->setTextColor(FGCOLOR);
    tft->drawCentreString("Powered OFF", tftWidth / 2, tftHeight - 100, 1);
    tft->display();
    launcherDelayMs(1000);

    // No axp.shutdown(): it cuts the rails even on USB, and after that only PWR powers the board
    // on, but PWR also holds GPIO0 low while the ESP32 starts, so it boots into ROM download
    // mode and needs a computer to get out (seen on 2026-12-11). Deep sleep instead, woken by
    // BOOT or the rocker; GPIO0 low on a deep-sleep wake does not select download mode. Holding
    // BOOT also gets past apps that want their power key held on wake (CrossPoint sleeps
    // again otherwise), and holding Up opens Launcher when Up is its boot key. The pull-ups
    // live in the RTC domain, so keep it powered.
    const gpio_num_t wakePins[] = {
        (gpio_num_t)BTN_BOOT, (gpio_num_t)BTN_UP, (gpio_num_t)BTN_OK, (gpio_num_t)BTN_DOWN
    };
    uint64_t wakeMask = 0;
    for (gpio_num_t pin : wakePins) {
        rtc_gpio_pullup_en(pin);
        rtc_gpio_pulldown_dis(pin);
        wakeMask |= 1ULL << pin;
    }
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_sleep_enable_ext1_wakeup_io(wakeMask, ESP_EXT1_WAKEUP_ANY_LOW);
    launcherDelayMs(200);
    esp_deep_sleep_start();
}
