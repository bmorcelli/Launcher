#include "hal/inputs/touch.h"
#include "hal/inputs/touch_gesture.h"
#include "idf/launcher_platform.h"
#include <M5Unified.h>
#include <esp_arduino_version.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <interface.h>

#if CONFIG_IDF_TARGET_ESP32C5 && ESP_ARDUINO_VERSION == ESP_ARDUINO_VERSION_VAL(4, 0, 0) &&                  \
    ESP_IDF_VERSION == ESP_IDF_VERSION_VAL(6, 1, 1) && !CONFIG_SPIRAM_BOOT_INIT
#include <esp_private/esp_psram_mspi.h>
#if ESP_PSRAM_MSPI_MB_WORKAROUND
#define TOUGHC5_LATE_PSRAM_BARRIER_INIT 1
#endif
#endif

static_assert(BOARD_ID == static_cast<int>(m5::board_t::board_M5ToughC5), "Check M5GFX board ID");

void _setup_gpio() {
#ifdef TOUGHC5_LATE_PSRAM_BARRIER_INIT
    // This SDK attempts the C5 barrier allocation before Arduino adds PSRAM
    // to the heap. Retry once now, before display/DMA use, using IDF's barrier.
    static bool barrierInitAttempted = false;
    if (!barrierInitAttempted && psramFound() && heap_caps_get_total_size(MALLOC_CAP_SPIRAM)) {
        barrierInitAttempted = true;
        const size_t before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        const esp_err_t err = esp_psram_mspi_mb_init();
        const size_t after = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        // IDF 6.1.1 returns ESP_OK even on allocation failure; report heap
        // observations as well instead of treating that result as success.
        launcherConsolePrintf(
            "ToughC5: PSRAM barrier init=%d, free=%u->%u bytes\n",
            static_cast<int>(err),
            static_cast<unsigned>(before),
            static_cast<unsigned>(after)
        );
    }
#endif
    launcherConsolePrintf(
        "ToughC5: flash=%u bytes, PSRAM heap=%u bytes\n",
        static_cast<unsigned>(ESP.getFlashChipSize()),
        static_cast<unsigned>(heap_caps_get_total_size(MALLOC_CAP_SPIRAM))
    );

    // Deselect the SD card before the LCD starts using their shared bus.
    launcherGpioWrite(SDCARD_CS, 1);
    launcherGpioOutput(SDCARD_CS);

    auto cfg = M5.config();
    cfg.fallback_board = m5::board_t::board_M5ToughC5;
    cfg.external_display_value = 0;
    cfg.output_power = false;
    cfg.internal_mic = false;
    cfg.internal_spk = false;
    cfg.internal_imu = false;
    M5.begin(cfg);

    // CHSC6540 already reports native pixels. Avoid rounding away the
    // right/bottom edge in the fitted calibration; M5GFX still rotates XY.
    if (M5.Touch.isEnabled()) {
        float identity[6] = {1, 0, 0, 0, 1, 0};
        M5.Display.panel()->setCalibrateAffine(identity);
    }

    // M5Unified powers the LCD and SD rails through M5IOE1. M5GFX owns
    // SPI2 and initializes global SPI with the pins shared by LCD and SD.
    launcherConsolePrintf(
        "ToughC5: display %dx%d, touch %s\n",
        M5.Display.width(),
        M5.Display.height(),
        M5.Touch.isEnabled() ? "enabled" : "unavailable"
    );
}

void _setBrightness(uint8_t percent) {
    M5.Display.setBrightness(percent >= 100 ? 255 : (percent * 255 + 50) / 100);
}

int getBattery() { return M5.Power.getBatteryLevel(); }

bool isCharging() { return M5.Power.isCharging(); }

void InputHandler() {
    static bool swallow = false;
    static bool drag = false;
    M5.update();
    if (!M5.Touch.getCount()) {
        swallow = false;
        return;
    }
    const auto &t = M5.Touch.getDetail();
    if (!t.isPressed()) {
        swallow = false;
        return;
    }
    if (swallow) return;
    if (t.wasPressed()) drag = touchDragMode;
    // A slider contact must not become another tap after leaving its dialog.
    if (drag && !touchDragMode) {
        swallow = true;
        return;
    }
    // Menus get one event per tap. Only sliders and LongPress readers
    // receive the live contact state until the finger lifts.
    if (!t.wasPressed() && !LongPress && !drag) return;
    if (t.x < 0 || t.x >= M5.Display.width() || t.y < 0 || t.y >= M5.Display.height()) return;
    LTouchPoint point;
    point.x = t.x;
    point.y = t.y;
    // Swallow the entire contact that woke the display, including any drag.
    swallow = !hal_touch_apply(point);
}

void powerOff() { M5.Power.powerOff(); }
