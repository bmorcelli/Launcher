#ifndef _PRE_COMPILER
#define _PRE_COMPILER
// clang-format off
#ifdef HAS_2_BUTTONS
    #define HAS_1_BUTTON 1
#endif

#ifdef HAS_6_BUTTONS
    #define HAS_5_BUTTONS 1
#endif

#ifndef LAUNCHER_DEFAULT_SPIFFS_THRESHOLD
#define LAUNCHER_DEFAULT_SPIFFS_THRESHOLD 0xC00000 // 12Mb
#endif

#ifndef ROTATION
    #define ROTATION 3
#endif

// Mounting-family offset, added to ROTATION and to every rotation the settings
// menu offers. Arduino_GFX has eight rotations: 0-3 are the four 90 degree
// steps based at MADCTL=0, and 4-7 the same four steps based at MADCTL=MX --
// two mirrored families, of which only one matches how a given glass is
// bonded. A board whose panel needs the second family sets ROT_OFFSET=4 and
// keeps ROTATION as the 0-3 index inside the family, so the menu offers 4-7
// instead of the mirrored 0-3 (see gsetRotation() in settings.cpp).
#ifndef ROT_OFFSET
    #define ROT_OFFSET 0
#endif

#if CONFIG_ESP_HOSTED_ENABLED
    #if !defined(SDIO2_CLK) || !defined(SDIO2_CMD) || !defined(SDIO2_D0) || !defined(SDIO2_D1) || !defined(SDIO2_D2) || \
        !defined(SDIO2_D3) || !defined(SDIO2_RST)
        #error "For ESP-Hosted (ESP32-P4), you must define SDIO2_CLK, SDIO2_CMD, SDIO2_D0, SDIO2_D1, SDIO2_D2, SDIO2_D3 and SDIO2_RST in boards/{board}/platformio.ini"
    #endif
#endif

#ifndef TFT_BRIGHT_CHANNEL
#define TFT_BRIGHT_CHANNEL 0
#endif

#ifndef TFT_BRIGHT_Bits
#define TFT_BRIGHT_Bits 8
#endif

#ifndef TFT_BRIGHT_FREQ
#define TFT_BRIGHT_FREQ 5000
#endif

#ifndef TFT_WIDTH
    #define TFT_WIDTH 135
#endif
#ifndef TFT_HEIGHT
    #define TFT_HEIGHT 240
#endif

#ifndef FP
    #define FP 1
#endif
#ifndef FM
    #define FM 2
#endif
#ifndef FG
    #define FG 3
#endif

#ifndef SDCARD_MOSI
    #define SDCARD_MOSI -1
#endif
#ifndef SDCARD_MISO
    #define SDCARD_MISO -1
#endif
#ifndef SDCARD_CS
    #define SDCARD_CS -1
#endif
#ifndef SDCARD_SCK
    #define SDCARD_SCK -1
#endif
#ifndef LH
    #define LH 8
#endif
#ifndef LW
    #define LW 6
#endif
#ifndef TFT_MISO
    #define TFT_MISO -1
#endif

// Feed CYD envs with some sort of information to easily program.
#if !defined(TFT_DC) && !defined(TFT_IPS) && !defined(TFT_COL_OFS1) && !defined(TFT_COL_OFS2) &&             \
    !defined(TFT_MOSI)
    #define TFT_DC -1
    #define TFT_CS 15
    #define TFT_SCLK 14
    #define TFT_MOSI 13
    #define TFT_RST -1
    #define TFT_IPS 0
    #define TFT_COL_OFS1 0
    #define TFT_ROW_OFS1 0
    #define TFT_COL_OFS2 0
    #define TFT_ROW_OFS2 0
#endif

#ifndef OTA_TAG
    #define OTA_TAG "third party"
#endif

#ifndef DEVICE_NAME
    #define DEVICE_NAME "Unknown device"
    #warning "You probably forgot to name your device on boards/<env>/platformio.ini"
#endif

// Round panels have no strip to spare for the touch footer: their screens
// take taps and swipes instead (src/display_round.cpp, hal/inputs/touch_gesture).
#if defined(LAUNCHER_ROUND_DISPLAY) && defined(HAS_TOUCH) && !defined(HAS_TOUCH_NO_BORDER)
    #define HAS_TOUCH_NO_BORDER 1
#endif

#ifndef ROUND_EDGE_SIZE
    #define ROUND_EDGE_SIZE 0
#endif
#define RES ROUND_EDGE_SIZE
#endif // _PRE_COMPILER
// clang-format on
