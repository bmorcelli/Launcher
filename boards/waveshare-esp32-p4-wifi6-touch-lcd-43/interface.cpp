#include "hal/bright/bright.h"
#include "hal/device.h"
#include "hal/inputs/touch.h"
#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Wire.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_rom_sys.h>
#include <esp_sleep.h>
#include <interface.h>

// ST7701 register sequence for this panel, copied from Waveshare's board
// definition (component waveshare/waveshare_boards 0.3.9,
// boards/esp32_p4_wifi6_touch_lcd_4_3/setup_device.c, Apache-2.0). Changed: the
// first three commands are what Espressif's esp_lcd_st7701 driver sends ahead of
// the table (command page 0, MADCTL = RGB, COLMOD = RGB565).
static const lcd_init_cmd_t waveshareSt7701InitOperations[] = {
    //  {cmd, { data }, data_size, delay_ms}
    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x00},                                                 5,  0  },
    {0x36, (uint8_t[]){0x00},                                                                         1,  0  },
    {0x3A, (uint8_t[]){0x55},                                                                         1,  0  },
    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x13},                                                 5,  0  },
    {0xEF, (uint8_t[]){0x08},                                                                         1,  0  },
    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x10},                                                 5,  0  },
    {0xC0, (uint8_t[]){0x63, 0x00},                                                                   2,  0  },
    {0xC1, (uint8_t[]){0x0D, 0x02},                                                                   2,  0  },
    {0xC2, (uint8_t[]){0x17, 0x08},                                                                   2,  0  },
    {0xCC, (uint8_t[]){0x10},                                                                         1,  0  },
    {0xB0,
     (uint8_t[]){
         0x40, 0xC9, 0x94, 0x0E, 0x10, 0x05, 0x0B, 0x09, 0x08, 0x26, 0x04, 0x52, 0x10, 0x69, 0x6B, 0x69
     },                                                                                               16,
     0                                                                                                       },

    {0xB1,
     (uint8_t[]){
         0x40, 0xD2, 0x98, 0x0C, 0x92, 0x07, 0x09, 0x08, 0x07, 0x25, 0x02, 0x0E, 0x0C, 0x6E, 0x78, 0x55
     },                                                                                               16,
     0                                                                                                       },

    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x11},                                                 5,  0  },
    {0xB0, (uint8_t[]){0x5D},                                                                         1,  0  },
    {0xB1, (uint8_t[]){0x4E},                                                                         1,  0  },
    {0xB2, (uint8_t[]){0x87},                                                                         1,  0  },
    {0xB3, (uint8_t[]){0x80},                                                                         1,  0  },
    {0xB5, (uint8_t[]){0x4E},                                                                         1,  0  },
    {0xB7, (uint8_t[]){0x85},                                                                         1,  0  },
    {0xB8, (uint8_t[]){0x21},                                                                         1,  0  },
    {0xB9, (uint8_t[]){0x10, 0x1F},                                                                   2,  0  },
    {0xBB, (uint8_t[]){0x03},                                                                         1,  0  },
    {0xBC, (uint8_t[]){0x00},                                                                         1,  0  },

    {0xC1, (uint8_t[]){0x78},                                                                         1,  0  },
    {0xC2, (uint8_t[]){0x78},                                                                         1,  0  },
    {0xD0, (uint8_t[]){0x88},                                                                         1,  0  },
    {0xE0, (uint8_t[]){0x00, 0x3A, 0x02},                                                             3,  0  },
    {0xE1, (uint8_t[]){0x04, 0xA0, 0x00, 0xA0, 0x05, 0xA0, 0x00, 0xA0, 0x00, 0x40, 0x40},             11, 0  },

    {0xE2, (uint8_t[]){0x30, 0x00, 0x40, 0x40, 0x32, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00}, 13, 0  },

    {0xE3, (uint8_t[]){0x00, 0x00, 0x33, 0x33},                                                       4,  0  },
    {0xE4, (uint8_t[]){0x44, 0x44},                                                                   2,  0  },
    {0xE5,
     (uint8_t[]){
         0x09, 0x2E, 0xA0, 0xA0, 0x0B, 0x30, 0xA0, 0xA0, 0x05, 0x2A, 0xA0, 0xA0, 0x07, 0x2C, 0xA0, 0xA0
     },                                                                                               16,
     0                                                                                                       },

    {0xE6, (uint8_t[]){0x00, 0x00, 0x33, 0x33},                                                       4,  0  },
    {0xE7, (uint8_t[]){0x44, 0x44},                                                                   2,  0  },
    {0xE8,
     (uint8_t[]){
         0x08, 0x2D, 0xA0, 0xA0, 0x0A, 0x2F, 0xA0, 0xA0, 0x04, 0x29, 0xA0, 0xA0, 0x06, 0x2B, 0xA0, 0xA0
     },                                                                                               16,
     0                                                                                                       },

    {0xEB, (uint8_t[]){0x00, 0x00, 0x4E, 0x4E, 0x00, 0x00, 0x00},                                     7,  0  },
    {0xEC, (uint8_t[]){0x08, 0x01},                                                                   2,  0  },

    {0xED,
     (uint8_t[]){
         0xB0, 0x2B, 0x98, 0xA4, 0x56, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF7, 0x65, 0x4A, 0x89, 0xB2, 0x0B
     },                                                                                               16,
     0                                                                                                       },

    {0xEF, (uint8_t[]){0x08, 0x08, 0x08, 0x45, 0x3F, 0x54},                                           6,  0  },
    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x00},                                                 5,  0  },
    {0x11, (uint8_t[]){0x00},                                                                         0,  120},
    {0x29, (uint8_t[]){0x00},                                                                         0,  0  },
};

// Backlight wired active LOW.
static HalBrightCurve backlightCurve() {
    HalBrightCurve curve;
    curve.invert = true;
    return curve;
}

// Pads parked while the board is off. A guest firmware may hold the same ones
// through its own deep sleep, so _setup_gpio() releases them.
static constexpr struct {
    gpio_num_t pin;
    int level;
} kSleepPads[] = {
    {GPIO_NUM_33, 0}, // backlight boost enable (pulled up on the board)
    {GPIO_NUM_26, 1}, // backlight PWM: HIGH is dark
    {GPIO_NUM_54, 0}, // ESP32-C6 enable
    {GPIO_NUM_53, 0}, // speaker amplifier enable
    {GPIO_NUM_45, 1}, // microSD supply switch: HIGH is off
    {GPIO_NUM_27, 0}, // LCD reset
};

// Arduino_GFX leaves the frame buffer format out when built for Arduino core 4,
// and ESP-IDF then assumes RGB888 while Arduino_GFX draws RGB565.
extern "C" esp_err_t __real_esp_lcd_new_panel_dpi(
    esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dpi_panel_config_t *config, esp_lcd_panel_handle_t *panel
);
extern "C" esp_err_t __wrap_esp_lcd_new_panel_dpi(
    esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dpi_panel_config_t *config, esp_lcd_panel_handle_t *panel
) {
    esp_lcd_dpi_panel_config_t rgb565 = *config;
    rgb565.in_color_format = LCD_COLOR_FMT_RGB565;
    rgb565.out_color_format = LCD_COLOR_FMT_RGB565;
    return __real_esp_lcd_new_panel_dpi(bus, &rgb565, panel);
}

static bool touchReady = false;

// RST goes through reset_cb, not pin_rst, or hal_touch_read() would reset the
// controller after every point (see waveshare-esp32-p4-wifi6-touch-lcd-5).
static void touchResetCb(bool level) {
    launcherGpioOutput(GT911_TOUCH_CONFIG_RST_GPIO_NUM);
    launcherGpioWrite(GT911_TOUCH_CONFIG_RST_GPIO_NUM, level);
}

static DeviceTouch touchCfg() {
    DeviceTouch cfg;
    cfg.reset_cb = touchResetCb;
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
    for (const auto &pad : kSleepPads) gpio_hold_dis(pad.pin);

    // Dark until the first frame is drawn and _post_setup_gpio() starts the PWM.
    launcherGpioWrite(TFT_BL, HIGH);
    pinMode(TFT_BL, OUTPUT);
    launcherGpioWrite(TFT_BL_EN, HIGH);
    pinMode(TFT_BL_EN, OUTPUT);

    Wire.begin(GT911_I2C_CONFIG_SDA_IO_NUM, GT911_I2C_CONFIG_SCL_IO_NUM);

    // Before tft->begin(), which sends the table.
    TFT_SET_DSI_INIT(waveshareSt7701InitOperations);
}

void _post_setup_gpio() {
    hal_bright_attach(TFT_BL);
    hal_bright_set(TFT_BL, bright, backlightCurve());

    // INT is not wired, so the GT911 takes 0x5D or 0x14 from a floating pin at
    // every reset (the driver tries both), and an attempt can fail.
    for (int attempt = 0; attempt < 5 && !touchReady; attempt++) touchReady = hal_touch_init(touchCfg());
    launcherConsolePrintln(touchReady ? "Touch IC Started" : "Touch IC not Started");
}

void _setBrightness(uint8_t brightval) { hal_bright_set(TFT_BL, brightval, backlightCurve()); }

void InputHandler(void) {
    if (!touchReady) return;
    static LTouchPoint t;
    static bool down = false;
    static uint32_t missingSince = 0; // 0 = the last poll had a sample

    // The GT911 has no new sample at some polls of a held finger: only a gap of
    // 60 ms is a release, or one press would be read as several taps.
    const uint32_t now = launcherMillis();
    if (hal_touch_read(touchCfg(), t)) {
        down = true;
        missingSince = 0;
    } else if (!missingSince) {
        missingSince = now;
    } else if (now - missingSince >= 60) {
        down = false;
    }
    hal_touch_tap_or_drag(down, t.x, t.y);
}

void powerOff() {
    for (const auto &pad : kSleepPads) {
        gpio_reset_pin(pad.pin); // detach the PWM and SDIO reset
        launcherGpioWrite(pad.pin, pad.level);
        launcherGpioOutput(pad.pin);
        gpio_hold_en(pad.pin);
    }
    esp_deep_sleep_start(); // only the RESET or POWER key wakes the board
}

void reboot() {
    _setBrightness(0);
    // Cut the card's supply, with its bus LOW so that it is not fed through the
    // pull-ups: the next firmware may use another bus mode.
    for (int pin : {PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0, PIN_SD_D1, PIN_SD_D2, PIN_SD_D3}) {
        gpio_reset_pin(static_cast<gpio_num_t>(pin));
        launcherGpioWrite(pin, LOW);
        launcherGpioOutput(pin);
    }
    launcherGpioWrite(BOARD_SDMMC_POWER_PIN, !BOARD_SDMMC_POWER_ON_LEVEL);
    pinMode(BOARD_SDMMC_POWER_PIN, OUTPUT);
    launcherDelayMs(100);
    // esp_restart() resets only the CPUs on the P4 and would leave the DSI
    // running (see m5stack-tab5). The bootloader treats both the same way.
    esp_rom_software_reset_system();
}
