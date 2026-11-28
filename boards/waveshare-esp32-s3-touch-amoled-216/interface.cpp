#include "display/Arduino_CO5300.h"
#include "hal/device.h"
#include "hal/inputs/buttons.h"
#include "hal/inputs/touch.h"

#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <XPowersLib.h>
#include <interface.h>

// Board I2C bus (GPIO14 SCL / GPIO15 SDA), shared by the AXP2101, the
// CST9220 touch controller, the QMI8658 IMU, the PCF85063 RTC and the
// ES8311/ES7210 audio codec. Only the PMIC and the touch panel are used
// here; the rest are left untouched.
#define BOARD_I2C_SDA 15
#define BOARD_I2C_SCL 14
#define BOARD_TOUCH_INT 11
#define BOARD_TOUCH_RST 40
#define BOARD_TOUCH_ADDRESS 0x5A // CST9220 (CST92xx family)
#define BTN1 18                  // KEY3 -- the right-hand button on the top edge (Next/Sel)
#define BTN2 0                   // BOOT -- the left-hand one (Prev/Esc). GPIO0 is the
                                 // boot-strap pin: hold it while resetting for download mode

XPowersAXP2101 axp2101;

static bool touch_OK = false;

static DeviceTouch touchCfg() {
    DeviceTouch cfg;
    cfg.pin_rst = BOARD_TOUCH_RST;
    cfg.pin_irq = BOARD_TOUCH_INT;
    // Known chip on a known address: skip the shared CST8XX driver's
    // CST226 -> CST8XX -> CST92XX probe order, which would pulse this
    // controller's reset and poke other register maps first (see device.h).
    cfg.cst8xx_model = 2; // TouchDrv_CST92XX
    // Sensor frame vs panel frame: on this unit the CST9220's axes are 180
    // degrees from the panel frame at MADCTL 0x00, i.e. both mirrored -- hence
    // the two mirrors on entry [0]. Waveshare's own BSP runs MADCTL 0xA0
    // (= rotation 3 here) with swap_xy=1, mirror_x=0, mirror_y=1, which on this
    // glass lands 180 degrees off (their LVGL rotation isn't 0), so entry [3] is
    // that setting with both mirrors flipped. Entries [1] and [2] follow by
    // applying each rotation's MADCTL transform to the [0] reference, so touch
    // stays aligned if the rotation is changed in Settings. Square panel, 480
    // everywhere, so only these eight combinations exist (see connections.md).
    cfg.SwapXY[0] = false;
    cfg.MirrorX[0] = true;
    cfg.MirrorY[0] = true;
    cfg.SwapXY[1] = true;
    cfg.MirrorX[1] = false;
    cfg.MirrorY[1] = true;
    cfg.SwapXY[2] = false;
    cfg.MirrorX[2] = false;
    cfg.MirrorY[2] = false;
    cfg.SwapXY[3] = true; // the orientation this board ships in (ROTATION=3, MADCTL 0xA0)
    cfg.MirrorX[3] = true;
    cfg.MirrorY[3] = false;
    return cfg;
}

void _setup_gpio() {
    Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL);
    axp2101.init(Wire, BOARD_I2C_SDA, BOARD_I2C_SCL);

    axp2101.clearIrqStatus();

    axp2101.enableVbusVoltageMeasure();
    axp2101.enableBattVoltageMeasure();
    axp2101.enableSystemVoltageMeasure();
    axp2101.enableTemperatureMeasure();

    // It is necessary to disable the detection function of the TS pin on the board
    // without the battery temperature detection function, otherwise it will cause abnormal charging
    axp2101.disableTSPinMeasure();

    // Disable all interrupts
    axp2101.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    // Clear all interrupt flags
    axp2101.clearIrqStatus();
    // Enable the required interrupt function
    axp2101.enableIRQ(
        XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ |    // BATTERY
        XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |  // VBUS
        XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |     // POWER KEY
        XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ // CHARGE
    );

    hal_buttons_init_2(DeviceButtons{BTN1, BTN2}, 600);

    touch_OK = hal_touch_init(touchCfg(), BOARD_TOUCH_ADDRESS);
}

int getBattery() { return axp2101.getBatteryPercent(); }

bool isCharging() { return axp2101.isCharging(); }

void _setBrightness(uint8_t brightval) {
    // AMOLED: no backlight rail, brightness is a CO5300 register.
    auto *panel = static_cast<Arduino_CO5300 *>(tft->outputDriver());
    if (panel) panel->setBrightness((brightval * 255) / 100);
}

void InputHandler(void) {
    if (touch_OK) {
        static unsigned long tm = 0;
        LTouchPoint t;
        bool touched = hal_touch_read(touchCfg(), t);
        vTaskDelay(pdMS_TO_TICKS(50));
        if ((launcherMillis() - tm) > 200 || LongPress) { // one reading each 200ms
            if (touched) {
                tm = launcherMillis();
                if (!hal_touch_apply(t)) return;
            }
        }
    }

    hal_buttons_poll_2();
    return;
}

void powerOff() { axp2101.shutdown(); }

void reboot() { ESP.restart(); }
