#include <globals.h>

#include "display.h"
#include "esp_ota_ops.h"
#include "idf/idf_wifi.h"
#include "idf/launcher_platform.h"
#include "interface.h"
#include "nvs_flash.h"
#if BOOT_LOGIC_ON_NVS
#include "nvs.h"
#include "nvs_helpers.h"
#endif
#include <SD.h>
#include <SPIFFS.h>

#include "powerSave.h"
#include "ram_profile.h"
#include "utils.h"
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#ifdef USE_CARDKB2
#include <cardkb2.h>
#endif

#if defined(SET_LOOP_TASK_STACK_SIZE)
SET_LOOP_TASK_STACK_SIZE(16384)
#endif

// Public Globals
#ifdef USE_M5GFX
uint16_t FGCOLOR = BLACK;
uint16_t ALCOLOR = BLACK;
uint16_t BGCOLOR = WHITE;
#elif defined(STICKY_MONOCHROME)
uint16_t FGCOLOR = BLACK;
uint16_t ALCOLOR = BLACK;
uint16_t BGCOLOR = WHITE;
#elif E_PAPER_DISPLAY
uint16_t FGCOLOR = BLACK;
uint16_t ALCOLOR = 0x8888;
uint16_t BGCOLOR = WHITE;
#else
uint16_t FGCOLOR = GREEN;
uint16_t ALCOLOR = RED;
uint16_t BGCOLOR = BLACK;
#endif
uint16_t odd_color = 0x30c5;
uint16_t even_color = 0x32e5;
int8_t _miso = SDCARD_MISO;
int8_t _mosi = SDCARD_MOSI;
int8_t _sck = SDCARD_SCK;
int8_t _cs = SDCARD_CS;
uint8_t _fp = FP;
uint8_t _fm = FM;
uint8_t _fg = FG;
// Navigation Variables
long LongPressTmp = 0;
volatile bool LongPress = false;
volatile bool NextPress = false;
volatile bool PrevPress = false;
volatile bool UpPress = false;
volatile bool DownPress = false;
volatile bool SelPress = false;
volatile bool EscPress = false;
volatile bool AnyKeyPress = false;
LTouchPoint touchPoint;
keyStroke KeyStroke;

#if defined(HAS_TOUCH) && !defined(HAS_TOUCH_NO_BORDER)
volatile uint16_t tftHeight = TFT_WIDTH - TOUCH_FOOTER_HEIGHT;
#else
volatile uint16_t tftHeight = TFT_WIDTH;
#endif
volatile uint16_t tftWidth = TFT_HEIGHT;
TaskHandle_t xHandle;
// Defined in mykeyboard.cpp; declared here because this task is compiled before that header
// is included below.
void launcherInputLockInit();
void launcherInputLock();
void launcherInputUnlock();

void __attribute__((weak)) taskInputHandler(void *parameter) {
    auto timer = launcherMillis();
#ifdef E_PAPER_DISPLAY
    unsigned long raisedAt = 0;
#endif
    while (true) {
        checkPowerSaveTime();
        // Hold an unread event for up to 220 ms so a tap or key survives a redraw;
        // poll again as soon as the UI consumes it. Not while LongPress is set: the
        // hold detectors (loopSD, loopOptions, launcherSelectHeld) seed SelPress and
        // need the live state every cycle to see the release in time.
        const bool pending =
            !LongPress && (touchPoint.pressed || NextPress || PrevPress || SelPress || EscPress);
#ifdef LAUNCHER_STOPWATCH
        // Keep startup input through a full AMOLED redraw, even with LongPress set.
        if (stopwatchBootScreen && (touchPoint.pressed || SelPress)) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
#endif
        if (!pending || launcherMillis() - timer > 220) {
            // Held across the whole update so _getKeyPress() can never observe (or copy) a
            // half-written KeyStroke. It replaces the old vTaskSuspend() scheme, which could
            // freeze this task inside the allocator and deadlock loopTask - see mykeyboard.h.
            launcherInputLock();
#ifdef E_PAPER_DISPLAY
            // Keep button flags the UI has not consumed yet instead of wiping them every
            // cycle, so a tap landing while loopTask is blocked in a panel refresh is still
            // there when it returns. Judged on the flags themselves, not AnyKeyPress: check()
            // drops AnyKeyPress on the first flag it consumes, and the rest must survive that.
            // Not while LongPress is set: display.cpp, mykeyboard.cpp and launcherSelectHeld()
            // poll the raw flags and need them to drop on release. Touch and keystrokes are
            // still cleared each cycle, their readers rely on it. Bounded at 1500 ms so an
            // event nobody reads cannot ghost into a later screen. E-paper only: that is where
            // a redraw outlasts the 75 ms poll.
            const bool pending = !LongPress &&
                                 (NextPress || PrevPress || UpPress || DownPress || SelPress || EscPress) &&
                                 launcherMillis() - raisedAt < 1500;
            if (pending) {
                touchPoint.Clear();
                KeyStroke.Clear();
            } else {
                resetGlobals();
            }
            const bool hadNext = NextPress, hadPrev = PrevPress, hadUp = UpPress, hadDown = DownPress,
                       hadSel = SelPress, hadEsc = EscPress;
#else
            resetGlobals();
#endif
            InputHandler();
#ifdef USE_CARDKB2
            cardkb2_poll();
#endif
#ifdef E_PAPER_DISPLAY
            if (pending) {
                // Only one unread event at a time. The flags carry no order, so a second press
                // stacked on an unread one would be applied in whatever order the UI polls them
                // (move-then-confirm when the user did confirm-then-move). Drop what this poll
                // newly raised, as every poll did before retention; a flag the handler cleared
                // stays cleared so a press check() consumed meanwhile is never put back.
                if (!hadNext) NextPress = false;
                if (!hadPrev) PrevPress = false;
                if (!hadUp) UpPress = false;
                if (!hadDown) DownPress = false;
                if (!hadSel) SelPress = false;
                if (!hadEsc) EscPress = false;
            } else if (NextPress || PrevPress || UpPress || DownPress || SelPress || EscPress) {
                raisedAt = launcherMillis();
            }
#endif
            launcherInputUnlock();
            timer = launcherMillis();
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// More 2nd grade global Variables
int dimmerSet = 20;
unsigned long previousMillis;
bool isSleeping;
bool isScreenOff;
bool dev_mode = false;
int bright = 100;
bool dimmer = false;
int prog_handler; // 0 - Flash, 1 - SPIFFS
int currentIndex;
int rotation = ROTATION + ROT_OFFSET;
bool sdcardMounted;
bool onlyBins;
bool bootToApp = true;
uint8_t bootTimer = 4;
bool DDLB = false;
int LauncherOnKey = -1;
bool LauncherKeyLvl = false;
bool noDotFiles;
bool ShrinkToFit = true; // long list labels drop to the small font (and scroll in it)
bool autoBackup = true;
bool returnToMenu;
bool update;
bool askSpiffs;
bool autoConnect = true;

// bool command;
size_t file_size;
String ota_tag = OTA_TAG;
String device_name = DEVICE_NAME;
String ssid;
String pwd;
String wui_usr = "admin";
String wui_pwd = "launcher";
String dwn_path = "/downloads/";
String lastInstalledApp = "";
uint16_t total_firmware = 0;
uint8_t current_page = 1;
uint8_t num_pages = 0;
JsonDocument doc(launcherJsonAllocator());
JsonArray favorite;
JsonDocument settings;
std::vector<Option> options;

#include "app_registry.h"
#include "massStorage.h"
#include "mykeyboard.h"
#include "onlineLauncher.h"
#include "partitioner.h"
#include "sd_functions.h"
#include "serial_console.h"
#include "settings.h"
#include "webInterface.h"

/*********************************************************************
**  Function: _setup_gpio()
**  Sets up a weak (empty) function to be replaced by /ports/* /interface.h
*********************************************************************/
void _setup_gpio() __attribute__((weak));
void _setup_gpio() {}

/*********************************************************************
**  Function: _post_setup_gpio()
**  Sets up a weak (empty) function to be replaced by /ports/* /interface.h
*********************************************************************/
void _post_setup_gpio() __attribute__((weak));
void _post_setup_gpio() {}

/*********************************************************************
**  Function: _late_setup_gpio()
**  Sets up a weak (empty) function to be replaced by /ports/* /interface.h
*********************************************************************/
void _late_setup_gpio() __attribute__((weak));
void _late_setup_gpio() {}

/*********************************************************************
**  Function: setup
**  Where the devices are started and variables set
*********************************************************************/
void setup() {
    Serial.setRxBufferSize(8192);
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);
#endif
    RAM_LOG("setup-start");
    nvs_flash_init();
    launcherPartitionInitDefaultSizes();
    ensureM5StackUiFlowNVSDefaults();
    RAM_LOG("after-nvs-partition-defaults");

#if BOOT_LOGIC_ON_NVS
    bool init = false;
    {
        lnvs::Handle nvsHandle("launcher", true);
        if (!lnvs::getBool(nvsHandle.raw(), "init", init)) {
            lnvs::setBool(nvsHandle.raw(), "init", false);
            nvsHandle.commit();
            init = false;
        }
        if (init) { // restart com eeprom em 1
            lnvs::setBool(nvsHandle.raw(), "init", false);
            nvsHandle.commit();
        } else {
            lnvs::setBool(nvsHandle.raw(), "init", true);
            nvsHandle.commit();
        }
    }
    if (init) ESP.restart();

#endif

// Setup GPIOs and stuff
#if defined(HEADLESS)
#if LED > 0
    launcherGpioOutput(LED);        // Set pin to recognize if launcher is starting or connecting
    launcherGpioWrite(LED, LED_ON); // keeps on until exit
#endif
#endif

    RAM_LOG("before-setup-gpio");
    _setup_gpio();
    RAM_LOG("after-setup-gpio");

    // Get Configuration from NVS partition
    getFromNVS();
    RAM_LOG("after-getFromNVS");

    // declare variables
    size_t currentIndex = 0;
    prog_handler = 0;
    sdcardMounted = false;
    String fileToCopy;

// Init Display
#if !defined(HEADLESS) || defined(HEADLESS_WITH_TFT)
    RAM_LOG("before-tft-begin");
    tft->begin();
    RAM_LOG("after-tft-begin");
#ifdef TFT_INVERSION_ON
    tft->invertDisplay(true);
#endif

#endif
    tft->setRotation(rotation);
    tft->setTextColor(FGCOLOR, BGCOLOR);

    if (rotation & 0b1) {
#if defined(HAS_TOUCH) && !defined(HAS_TOUCH_NO_BORDER)
        tftHeight = displayConfig.width - TOUCH_FOOTER_HEIGHT;
#else
        tftHeight = displayConfig.width;
#endif
        tftWidth = displayConfig.height;
    } else {
#if defined(HAS_TOUCH) && !defined(HAS_TOUCH_NO_BORDER)
        tftHeight = displayConfig.height - TOUCH_FOOTER_HEIGHT;
#else
        tftHeight = displayConfig.height;
#endif
        tftWidth = displayConfig.width;
    }
    tft->fillScreen(BGCOLOR);
    initDisplay(true);
    RAM_LOG("after-first-display");

    // Init post setup GPIO before SD Card initializes
    _post_setup_gpio();

    // Set Brightness to the value stored in NVS, or default if not set
    _setBrightness(bright);

    // Performs the verification when Launcher is installed through OTA
    partitionCrawler();
    RAM_LOG("after-partitionCrawler");

#if defined(HAS_RESISTIVE_TOUCH)
    if (!loadTouchCalibration()) calibrateTouch();
#endif
    // The SD Card is not touched before the user enters the Launcher: the boot screen
    // runs on the NVS copy loaded by getFromNVS(). Once initialized (SPI or SDMMC 1-bit),
    // some cards can't be switched to another mode by the booted app without a power
    // cycle. config.conf is loaded at the "Launcher:" label below.

    launcherInputLockInit();
    xTaskCreate(
        taskInputHandler, // Task function
        "InputHandler",   // Task Name
        3500,             // Stack size
        NULL,             // Task parameters
        2,                // Task priority (0 to 3), loopTask has priority 2.
        &xHandle          // Task handle (not used)
    );

    // Command interface over the Serial Monitor (nav/reboot/partitions/flash), always
    // on so a host script can steer the Launcher before it auto-boots a queued OTA app.
    static TaskHandle_t serialConsoleHandle;
    xTaskCreate(
        taskSerialConsole, // Task function
        "SerialConsole",   // Task Name
        4096,              // Stack size
        NULL,              // Task parameters
        1,                 // Task priority, below InputHandler/loopTask
        &serialConsoleHandle
    );

#if defined(HAS_KEYBOARD) || defined(USE_CARDKB2)
    std::vector<LauncherAppMetadata> bootApps = launcherListInstalledApps();
#endif

#if defined(USE_CARDKB2) && defined(CARDKB2_SDA) && defined(CARDKB2_SCL)
    launcherDelayMs(100);
    cardkb2_setup(CARDKB2_SDA, CARDKB2_SCL);
#endif

    // Init any device specific hardware after TFT+CardKb (SD is mounted later)
    _late_setup_gpio();

    // Start Bootscreen timer
#ifdef LAUNCHER_STOPWATCH
    stopwatchBootScreen = true;
#endif
    int i = launcherMillis();
    int j = 0;
    LongPress = true;
    RAM_LOG("before-bootscreen");
    while (launcherMillis() < i + (1000 + bootToApp * bootTimer * 1000)) { // increased from 2500 to 5000
        initDisplay();                                                     // Inicia o display

        if (launcherMillis() > (i + j * 500)) { // Serial message each ~500ms
            launcherConsolePrintln("Press the button to enter the Launcher!");
#if defined(HEADLESS)
#if LED > 0
            launcherGpioWrite(LED, j & 1 ? HIGH : LOW); // keeps on until exit
#endif
#endif
            j++;
        }
#if defined(HAS_TOUCH)
        if (touchPoint.pressed) {
            LTouchPoint *t = &touchPoint;

            // Tap on one of the app shortcut cards: boot that app directly
            bool shortcutHit = false;
            for (MenuOptions &shortcut : launcherBootAppShortcuts()) {
                if (shortcut.contain(t->x, t->y)) {
                    touchPoint.pressed = false;
                    shortcut.action();
                    shortcutHit = true;
                    break;
                }
            }
            if (shortcutHit) continue;

            // Enable touch the center of the screen to get into Launcher
            int third_x = tftWidth / 3;
            int third_y = tftHeight / 3;
            if (t->x > third_x * 1 && t->x < third_x * 2 && ((t->y > third_y && t->y < third_y * 2))) {
                tft->fillScreen(BGCOLOR);
                touchPoint.pressed = false;
                goto Launcher;
            }
        }
#endif
        // Direct input check for startup - bypass check() function to avoid task suspension
#if defined(HAS_1_BUTTON)
        if (check(SelPress) || check(NextPress))
#else
        if (check(SelPress))
#endif
        {
            tft->fillScreen(BGCOLOR);
            goto Launcher;
        }

#if defined(HAS_KEYBOARD) || defined(USE_CARDKB2)
        keyStroke key = _getKeyPress();
        bool anyKeyTriggered = key.pressed && !key.enter;
#elif defined(HAS_1_BUTTON)
        bool anyKeyTriggered = check(EscPress);
#elif defined(HAS_3_BUTTONS)
        bool anyKeyTriggered = check(NextPress);
#else
        bool anyKeyTriggered = check(AnyKeyPress);
#endif
        if (anyKeyTriggered) {
#if defined(HAS_KEYBOARD) || defined(USE_CARDKB2)
            // Digit shortcut: 1..9,0 boots straight into that slot's installed app.
            int appIndex = -1;
            if (!key.word.empty()) {
                char digit = key.word[0];
                if (digit >= '1' && digit <= '9') appIndex = digit - '1';
                else if (digit == '0') appIndex = 9;
            }
            if (appIndex >= 0 && appIndex < static_cast<int>(bootApps.size())) {
                launcherBootAppByLabel(bootApps[appIndex].label.c_str());
                goto Launcher;
            }
#endif
            // The boot screen reads the keys' live level (LongPress). In the app picker below, a
            // set LongPress means Prev is being held, so the list would move or leave on its own.
            LongPress = false;
            launcherBootInstalledAppOrShowMenu();
            goto Launcher;
        }
        vTaskDelay(pdMS_TO_TICKS(10)); // time to inputTask
    }
#ifdef LAUNCHER_STOPWATCH
    stopwatchBootScreen = false;
#endif
    // If nothing is done and there's something installed, launch it
    if (launcherBootCurrentApp()) {
        tft->fillScreen(BGCOLOR);
        _setBrightness(0);

        return (void)releaseHeapObjectsAndReboot();
    }

// If M5 or Enter button is pressed, continue from here
Launcher:
#ifdef LAUNCHER_STOPWATCH
    stopwatchBootScreen = false;
#endif
    RAM_LOG("launcher-label");
    LongPress = false;
#ifndef HEADLESS // headless loop() calls getConfigs() itself
    // First SD Card access: gets the config.conf and fills out the settings JSON
    getConfigs();
    RAM_LOG("after-getConfigs");
#endif
    tft->fillScreen(BGCOLOR);
    launcherConsoleFlush();
#if LED > 0 && defined(HEADLESS)
    launcherGpioWrite(LED, LED_ON ? LOW : HIGH); // turn off the LED
#endif
}

/**********************************************************************
**  Function: loop
**  Main loop
**********************************************************************/
#ifndef HEADLESS
void loop() {
    static bool loggedFirstLoop = false;
    if (!loggedFirstLoop) {
        RAM_LOG("first-loop-start");
        loggedFirstLoop = true;
    }
    bool redraw = true;
    bool update_sd;
    int index = 0;
    int opt = 5; // there are 3 options> 1 list SD files, 2 OTA, 3 USB and 4 Config
    int pass_by = 0;
    bool first_loop = true;
    getBrightness();
    launcherConsolePrintln("Type 'help' for Serial commands.");
#ifndef DISABLE_SDCARD_ICON
    if (!sdcardMounted) index = 1; // select OTA if the SD tile is unavailable
#endif

    const bool tiny = (panelHeight() < 135) || (panelWidth() < 135);
    std::vector<MenuOptions> menuItems = {
#if !defined(DISABLE_SDCARD_ICON)
        {"SD",
                                         tiny ? "Launch from SDCard" : "Launch from or mng SDCard",
                                         [=]() { loopSD(false); },
                                         sdcardMounted},
#endif
#ifndef DISABLE_OTA
        {"OTA", "Online Installer", [=]() { ota_function(); }},
#endif
        {"WUI", tiny ? "Start WebUI" : "Start Web User Interface", [=]() { loopOptionsWebUi(); }},
#if defined(SOC_USB_OTG_SUPPORTED) && !defined(DISABLE_MASS_STORAGE)
        {"USB",
                                         tiny ? "SD->USB" : "SD->USB Interface",
                                         [=]() {
             if (setupSdCard()) {
                 MassStorage();
                 tft->drawPixel(0, 0, 0);
                 tft->fillScreen(BGCOLOR);
             } else {
                 displayError("Insert SD Card");
             }
         }, sdcardMounted},
#endif
#if defined(ENABLE_OTG_READER)
        {"OTG", tiny ? "USB drive" : "Launch from USB drive", [=]() { loopUsbDrive(); }},
#endif
        {tiny ? "PM" : "PMan", "Partition Manager.", [=]() { partList(); }},
        {"CFG", tiny ? "Change Settings." : "Change Launcher Settings.", [=]() { settings_menu(); }}
    };
    if (first_loop) RAM_LOG("first-mainMenu-built");

    for (const LauncherAppMetadata &app : launcherListInstalledApps()) {
        String appLabel = app.label;
        String appName = app.name.isEmpty() ? app.label : app.name;
        String appIcon = app.name.substring(0, 5);
        appIcon.toUpperCase();
        menuItems.push_back(
            {appIcon,
             appName,
             [appLabel]() { launcherShowAppActions(appLabel.c_str()); },
             true,
             false,
             0,
             0,
             0,
             0,
             ALCOLOR}
        );
    }

    menuItems.push_back(
        // Add power off option for devices that are not easy to turn off
        // on e-paper, it keeps the Launcher bootscreen printed
        {"OFF", "Turn off Device", [=]() { powerOff(); }}
    );

    opt = menuItems.size(); // number of options in the menu
    update_sd = sdcardMounted;
    while (1) {
        if (redraw) {
            if (update_sd != sdcardMounted) {
                for (auto o : menuItems) {
                    if (o.name == "SD") o.active = sdcardMounted;
                    if (o.name == "USB") o.active = sdcardMounted;
                }
                update_sd = sdcardMounted;
            }
            if (!dev_mode && pass_by == 5) {
                displayMsg("Dev mode Activated");
                dev_mode = true;
                saveConfigs();
                first_loop = 1;
            }
            drawMainMenu(menuItems, index, first_loop); // flushes the frame itself
            redraw = false;
            LongPress = false;
            returnToMenu = false;
            if (first_loop) {
                first_loop = false;
                launcherDelayMs(350);
                resetGlobals(); // avoid leaking command after menu is shown
            }
        }
#ifndef E_PAPER_DISPLAY
#define REFRESH_TIME_CHARGE 3000 // 3 seconds
#else
#define REFRESH_TIME_CHARGE 300000 // 5 minutes
#endif
        // Plugging/unplugging the charger raises no input event, so poll the header icons.
        static unsigned long statusTmr = 0;
        if (launcherMillis() - statusTmr > REFRESH_TIME_CHARGE) {
            statusTmr = launcherMillis();
            if (drawStatusIcons(false)) tft->display(false);
        }

        // Back has no action on the main menu. Consume it so an unread Escape
        // cannot keep the input task from accepting navigation or Select.
        check(EscPress);
        if (touchPoint.pressed) {
            int i = 0;
            for (auto item : menuItems) {
                if (item.contain(touchPoint.x, touchPoint.y)) {
                    resetGlobals();
                    if (i == index) {
                        item.action();
                        tft->drawPixel(0, 0, 0);
                        tft->fillScreen(BGCOLOR);
                        first_loop = true;
                    } else {
                        index = i;
                        // Just a selection move: only the old/new icon need repainting.
                        drawMainMenu(menuItems, index, false);
                        break;
                    }

                    returnToMenu = false;
                    redraw = true;
                    goto END;
                }
                i++;
            }
#if defined(LAUNCHER_ROUND_DISPLAY)
            // The middle of the dial runs the selection.
            if (roundMainMenuCenterHit(touchPoint.x, touchPoint.y)) SelPress = true;
#endif
            touchPoint.Clear();
        }
        if (check(PrevPress)) {
            if (index == 0) index = opt - 1;
            else if (index > 0) index--;
            pass_by = 0;
            redraw = true;
        }
        // DW Btn to next item
        if (check(NextPress)) {
            index++;
            if ((index + 1) > opt) {
                index = 0;
                if (!dev_mode) pass_by++;
            }
            redraw = true;
        }
#if defined(HAS_KEYBOARD) || defined(HAS_5_BUTTONS) || defined(USE_CARDKB2)
        auto moveMainMenuRow = [&](int direction) {
            if (tftHeight <= 90) return;

            int cols = (tftHeight > 90) ? 3 : 5;
            int rows = (opt + cols - 1) / cols;
            int targetRow = index / cols + direction;
            if (targetRow < 0) {
                targetRow = rows - 1;
            } else if (targetRow >= rows) {
                targetRow = 0;
            }

            int targetStart = targetRow * cols;
            int targetEnd = targetStart + cols;
            if (targetEnd > opt) targetEnd = opt;

            int currentCenter = menuItems[index].x + menuItems[index].w / 2;
            int nextIndex = targetStart;
            int bestDistance = 0x7fffffff;
            for (int i = targetStart; i < targetEnd; ++i) {
                int candidateCenter = menuItems[i].x + menuItems[i].w / 2;
                int distance = candidateCenter > currentCenter ? candidateCenter - currentCenter
                                                               : currentCenter - candidateCenter;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    nextIndex = i;
                }
            }

            index = nextIndex;
            pass_by = 0;
            redraw = true;
        };

        if (check(UpPress)) { moveMainMenuRow(-1); }
        if (check(DownPress)) { moveMainMenuRow(1); }
#endif

        // Select and run function
        if (check(SelPress)) {
            menuItems.at(index).action(); // Call the action associated with the selected menu item
            tft->drawPixel(0, 0, 0);
            tft->fillScreen(BGCOLOR);
            pass_by = 0;
            returnToMenu = false;
            redraw = true;
            goto END;
        }

#if defined(HAS_KEYBOARD)
        // Boot a file bound to a keyboard shortcut (Settings -> Manage shortcuts / SD "Bind to key")
        {
            keyStroke key = _getKeyPress();
            if (key.pressed && !key.enter && !key.exit_key && !key.word.empty()) {
                char pressedChar = key.word[0];
                if (pressedChar >= 'A' && pressedChar <= 'Z') pressedChar += ('a' - 'A');
                String pressedKey = String(pressedChar);
                String boundPath;
                if (sdcardMounted && getKeyBinding(pressedKey, boundPath)) {
                    if (SDM.exists(boundPath)) {
                        updateFromSD(boundPath); // reboots on success; only returns on failure
                    } else {
                        displayError("File not found");
                        removeKeyBinding(pressedKey);
                        displayMsg(String("'") + pressedKey + "' removed");
                    }
                    tft->drawPixel(0, 0, 0);
                    tft->fillScreen(BGCOLOR);
                    pass_by = 0;
                    returnToMenu = false;
                    redraw = true;
                    goto END;
                }
            }
        }
#endif
        checkReboot();
    }

END:
    vTaskDelay(pdMS_TO_TICKS(10));
}

#else
static bool headlessTrySavedWifi(const std::vector<LauncherWifiAp> &networks) {
    std::vector<LauncherSavedWifiNetwork> savedNetworks = getSavedWifiNetworks();
    if (savedNetworks.empty()) {
        launcherConsolePrintln("No saved WiFi networks found.");
        return false;
    }

    if (networks.empty()) {
        launcherConsolePrintln("No WiFi networks found in scan.");
        return false;
    }

    for (const LauncherWifiAp &network : networks) {
        String networkSsid = network.ssid.c_str();
        if (networkSsid.isEmpty()) continue;

        for (const LauncherSavedWifiNetwork &saved : savedNetworks) {
            if (networkSsid != saved.ssid) continue;

            String savedPwd;
            if (!getWifiCredential(saved.ssid, savedPwd)) continue;

            ssid = saved.ssid;
            pwd = savedPwd;
            int count = 0;
            launcherConsolePrintf("Connecting to saved SSID: %s\n", ssid.c_str());

            LauncherWifiConnectState connectState = LauncherWifiConnectState::Pending;
            while (connectState != LauncherWifiConnectState::Connected) {
                connectState = launcherWifiConnectStatus(ssid.c_str(), pwd.c_str(), 500);
                if (connectState == LauncherWifiConnectState::Connected) return true;
                if (connectState == LauncherWifiConnectState::WrongPassword) {
                    launcherConsolePrintln("Wrong Password");
                    break;
                }
#if LED > 0
                launcherGpioWrite(LED, count & 1 ? LED_ON : (LED_ON ? LOW : HIGH)); // blink the LED
#endif
                launcherConsolePrint(".");
                count++;
                if (connectState == LauncherWifiConnectState::Failed || count > 20) break;
            }
            launcherConsolePrintln("");
        }
    }

    return launcherWifiIsConnected();
}

void loop() { // Start SD card, If there's no SD Card installed, see if there's ssid saved on memory,
    RAM_LOG("headless-loop-start");
    launcherConsolePrintLong(
        "     _                            _               \n"
        "    | |                          | |              \n"
        "    | |     __ _ _   _ _ __   ___| |__   ___ _ __ \n"
        "    | |    / _` | | | | '_ \\ / __| '_ \\ / _ \\ '__|\n"
        "    | |___| (_| | |_| | | | | (__| | | |  __/ |   \n"
        "    |______\\__,_|\\__,_|_| |_|\\___|_| |_|\\___|_|   \n"
        "    ----------------------------------------------\n"
        "Welcome to Launcher, an ESP32 firmware where you can have\n"
        "a better control on what you are running on it.\n\n"
        "Now it will Start a web interface, where you can flash a new\n"
        "firmware on a dedicated partition, and swap it whenever you\n"
        "want using this Launcher.\n\n\n"
    );
    getConfigs();
    launcherConsolePrintln("Scanning networks...");
    std::vector<LauncherWifiAp> networks;
    int nets = launcherWifiScan(networks);
    bool mode_ap = true;

    if (nets >= 0) headlessTrySavedWifi(networks);
    else launcherConsolePrintln("WiFi scan failed.");

    if (!launcherWifiIsConnected()) {
        launcherConsolePrintln(
            "Couldn't connect to a saved WiFi network,\n"
            "you can configure it on the WebUI.\n\n"
            "Starting the Launcher in Access point mode\n"
            "Connect into the following network\n"
            "with no other network (mobile data off and unplug wired connections)"
        );
    }

    // if there's no network information, open in Access Point Mode
    if (launcherWifiIsConnected()) mode_ap = false;

    startWebUi("", 0, mode_ap);

    launcherConsolePrintln("Type 'help' for Serial commands.");

    // sorfware will keep trapped in startWebUi loop..
}
#endif
