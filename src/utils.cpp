#include "utils.h"
#include "display.h"
#include "idf/idf_wifi.h"
#include "mykeyboard.h"
#include "settings.h"
#include <SD.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <globals.h>
#if defined(BOARD_SDMMC_POWER_CHANNEL)
#include <esp32-hal-ldo.h>
#endif
/*********************************************************************
** Function: touchHeatMap
** Touchscreen Mapping, include this function after reading the touchPoint
**********************************************************************/
/*
                    Touch area Map
            ________________________________ 0
            |______________________|_Esc__| Top right corner: one text line, 6 characters
            |_____________________________|
            |_____________________________|
            |_____________________________|
            |_____________________________| tftHeight
            |__Prev___|___Sel___|__Next___| the TouchFooter (TOUCH_FOOTER_HEIGHT)
            0         L third_x |         |
                                Lthird_x*2|
                                          Lthird_x*3
*/
bool touchHeatMap(struct LTouchPoint t) {
    const int third_x = tftWidth / 3;
#if !defined(HAS_TOUCH_NO_BORDER)
    // Only the drawn footer is a navigation key: the rows above it belong to the screen.
    if (t.y >= tftHeight) {
        if (t.x < third_x) PrevPress = true;
        else if (t.x < 2 * third_x) SelPress = true;
        else NextPress = true;
        return true;
    }
#endif
#if !defined(LAUNCHER_ROUND_DISPLAY) // round screens: top band / edge swipe is Back
    // The [ESC] label drawTouchEsc() and borderless lists put in the top-right corner.
    if (t.x > tftWidth - RES - LW * _fm * 6 && t.y < LH * _fm + 8) EscPress = true;
#endif
    return false;
}

// Prefer PSRAM (isolates ArduinoJson churn from the internal heap), fall back
// to internal RAM on boards without PSRAM (e.g. m5stack-cardputer).
class LauncherJsonAllocator : public ArduinoJson::Allocator {
public:
    void *allocate(size_t size) override {
        void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        return p;
    }

    void deallocate(void *ptr) override { heap_caps_free(ptr); }

    void *reallocate(void *ptr, size_t new_size) override {
        // heap_caps_realloc leaves the original block untouched when it returns
        // NULL, so retrying with a different capability is safe.
        void *p = heap_caps_realloc(ptr, new_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_realloc(ptr, new_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        return p;
    }
};

ArduinoJson::Allocator *launcherJsonAllocator() {
    static LauncherJsonAllocator instance;
    return &instance;
}

void buildFirmwareListFilter(JsonDocument &filter) {
    filter["total"] = true;
    filter["page"] = true;
    filter["page_size"] = true;
    // The first element of a filter array is the template applied to every
    // element of the input array.
    JsonObject item = filter["items"].add<JsonObject>();
    item["fid"] = true;
    item["file"] = true;
    item["name"] = true;
    item["version"] = true;
    item["author"] = true;
    item["star"] = true;
}

bool releaseHeapObjectsAndReboot(void) {
    static volatile bool rebootInProgress = false;
    if (rebootInProgress) {
        reboot();
        ESP.restart(); // just in case
        return true;
    }
    rebootInProgress = true;

    if (xHandle != nullptr) {
        // Not in the middle of a poll: it could hold the I2C lock reboot() needs on some boards.
        launcherInputLock();
        vTaskSuspend(xHandle);
        launcherInputUnlock();
    }
    launcherWifiStop();

    doc.clear();
    doc.shrinkToFit();

    JsonArray favorites = settings["favorite"].as<JsonArray>();
    if (!favorites.isNull()) favorites.clear();
    favorite = JsonArray();

    settings.clear();
    settings.shrinkToFit();

    SDM.end();
#if defined(BOARD_SDMMC_POWER_CHANNEL)
    // SD_MMC.end() leaves the LDO feeding the SD pins off, and no reset turns it back on.
    // Firmware using the card over SPI does not know about it, so hand the pins over powered.
    ldo_channel_handle_t sdIoLdo = nullptr;
    ldoAcquireChannel(BOARD_SDMMC_POWER_CHANNEL, 3300, false, &sdIoLdo);
#endif
    options.clear();

    fileToCopy = "";
    ssid = "";
    pwd = "";
    wui_usr = "";
    wui_pwd = "";
    dwn_path = "";
    lastInstalledApp = "";
    tft->fillScreen(NATIVE_BGCOLOR);
    tft->display(true);
    FREE_TFT
    reboot();
    ESP.restart(); // just in case
    return true;
}
