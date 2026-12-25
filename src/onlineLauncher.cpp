#include "ui_language.h"
#include "onlineLauncher.h"
#include "app_registry.h"
#include "backup_manager.h"
#include "display.h"
#include "idf/idf_http_client.h"
#include "idf/idf_network.h"
#include "idf/idf_update.h"
#include "idf/launcher_platform.h"
#include "install_shared.h"
#include "littlefs_patch.h"
#include "mykeyboard.h"
#include "partition_install_layout.h"
#include "partition_table_model.h"
#include "powerSave.h"
#include "ram_profile.h"
#include "sd_functions.h"
#include "settings.h"
#include "utils.h"
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <globals.h>

#define M5_SERVER_PATH "https://m5burner-cdn.m5stack.com/firmware/"

constexpr int kWifiConnectAttempts = 20;

/***************************************************************************************
** Function name: wifiConnect
** Description:   Connects to wifiNetwork
***************************************************************************************/
bool wifiConnect(const String &ssid, int encryptation, bool isAP) {
    RAM_LOG(isAP ? "wifiConnect-ap-start" : "wifiConnect-sta-start");
    if (!isAP) {
        bool found = false;
        bool wrongPass = false;
        getConfigs();

        String knownPwd;
        if (getWifiCredential(ssid, knownPwd)) {
            pwd = knownPwd;
            found = true;
            launcherConsolePrintf("Found SSID: %s\n", ssid.c_str());
        }
        launcherConsolePrintf("sdcardMounted: %d\n", sdcardMounted);

    Retry:
        if (!found || wrongPass) {
            if (encryptation > 0) {
                resetGlobals(); // Reset in case user presses Sel during error msg
                pwd = keyboard(pwd, 63, "Network Password:");
                if (pwd == String(KEY_ESCAPE)) {
                    returnToMenu = true;
                    launcherDelayMs(0);
                    return false;
                }
            }

            if (!found) {
                if (setWifiCredential(ssid, pwd)) {
                    found = true;
                    launcherConsolePrintf("wifiConnect: saved %s\n", ssid.c_str());
                    saveConfigs();
                } else {
                    launcherConsolePrintln("wifiConnect: failed to store new WiFi entry");
                }
            } else if (wrongPass) {
                if (setWifiCredential(ssid, pwd)) {
                    launcherConsolePrintf("Mudou pwd de SSID: %s\n", ssid.c_str());
                    saveConfigs();
                }
            }
        }

        resetTftDisplay(10, 10, FGCOLOR, _fp);
        tft->fillScreen(BGCOLOR);
        tftprint("Connecting to: " + ssid + ".", 10);
        drawScreenFrame(FGCOLOR);

        int count = 0;
        LauncherWifiConnectState connectState = LauncherWifiConnectState::Pending;
        RAM_LOG("before-wifi-connect-status");
        // check state more often
        while (connectState != LauncherWifiConnectState::Connected) {
            connectState = launcherWifiConnectStatus(ssid.c_str(), pwd.c_str(), 500);
            if (connectState == LauncherWifiConnectState::Connected) break;
            if (connectState == LauncherWifiConnectState::WrongPassword) {
                displayError(UI_TEXT("Wrong Password", "Неверный пароль"));
                wrongPass = true;
                goto Retry;
            }
            tftprint(".", 10);
            count++;
            if (connectState == LauncherWifiConnectState::Failed || count > kWifiConnectAttempts) {
                // Some boards miss the Connected event timing but already have an IP;
                // treat that as success instead of showing a spurious Retry menu.
                if (launcherWifiIsConnected()) break;
                options = {
                    {UI_TEXT("Retry", "Повторить"),     [&]() { yield(); }            },
                    {UI_TEXT("Main Menu", "Главное меню"), [&]() { returnToMenu = true; }},
                };
                loopOptions(options);
                if (!returnToMenu) goto Retry;
                launcherDelayMs(0);
                return false;
            }
            tft->display(false);
        }
    } else { // Running in Access point mode
#if !CONFIG_ESP_HOSTED_ENABLED
        launcherWifiStop();
        vTaskDelay(50 / portTICK_PERIOD_MS);
#endif
        RAM_LOG("before-wifi-start-ap");
        if (!launcherWifiStartAp("Launcher", "", 6, 4)) {
            displayError(UI_TEXT("AP start failed", "Ошибка точки доступа"));
            return false;
        }
        vTaskDelay(250 / portTICK_PERIOD_MS);
        launcherConsolePrintf("IP: %s\n", launcherWifiApIp().c_str());
    }
    launcherDelayMs(0);
    RAM_LOG("wifiConnect-end");
    return isAP || launcherWifiIsConnected();
}
bool connectWifi() {
    RAM_LOG("connectWifi-start");
    displayRedStripe(UI_TEXT("Scanning...", "Поиск сетей..."));
#if CONFIG_ESP_HOSTED_ENABLED
    launcherWifiStop();
#endif
    std::vector<LauncherWifiAp> networks;
    int nets = launcherWifiScan(networks);
    // Serial.printf("connectWifi: scan returned %d networks\n", nets);
    if (nets < 0) {
        displayError(UI_TEXT("WiFi scan failed", "Ошибка поиска Wi-Fi"));
        return false;
    }
    for (int i = 0; i < nets; i++) {
        String networkSsid = networks[i].ssid.c_str();
        if (networkSsid.isEmpty()) continue;
        if (!autoConnect) continue;
        String knownPwd;
        if (!getWifiCredential(networkSsid, knownPwd)) continue;
        launcherConsolePrintf("Auto-connecting to saved SSID: %s\n", networkSsid.c_str());
        if (wifiConnect(networkSsid, static_cast<int>(networks[i].authmode))) return true;
        if (returnToMenu) return false;
    }
    options = {};
    for (int i = 0; i < nets; i++) {
        String networkSsid = networks[i].ssid.c_str();
        if (networkSsid.isEmpty()) continue;
        int authMode = static_cast<int>(networks[i].authmode);
        options.push_back({networkSsid, [=]() { wifiConnect(networkSsid, authMode); }});
    }
    options.push_back({UI_TEXT("Hidden SSID", "Скрытая сеть"), [=]() {
                           String __ssid = keyboard("", 32, "Your SSID");
                           if (__ssid != String(KEY_ESCAPE)) wifiConnect(__ssid.c_str(), 8);
                       }});
    options.push_back({UI_TEXT("Main Menu", "Главное меню"), [=]() { returnToMenu = true; }});
    loopOptions(options);
    return launcherWifiIsConnected();
}

bool ensureWifiConnected(const String &ssid, int encryptation, bool isAP) {
    RAM_LOG("ensureWifiConnected-start");
#if defined(M5STACK_COREP4X)
    if (!isAP && ssid.isEmpty()) return p4xChooseNetwork(false) != P4xLink::Offline;
    if (!p4xEnableWifi()) return false;
#endif
    if (launcherWifiIsConnected() && !isAP) return true;
    if (isAP) return wifiConnect(ssid, encryptation, true);
    if (!ssid.isEmpty()) return wifiConnect(ssid, encryptation, false);
    return connectWifi();
}
/***************************************************************************************
** Function name: ota_function
** Description:   Start OTA function
***************************************************************************************/
void ota_function() {
#ifndef DISABLE_OTA
#if !defined(M5STACK_COREP4X)
    if (!hostedWifiAvailable) {
        displayError(UI_TEXT("ESP-Hosted unavailable: no WiFi", "ESP-Hosted недоступен, нет WiFi"), true);
        return;
    }
#endif
    RAM_LOG("ota-start");
    bool fav = false;
    bool upd = false;
    if (ensureWifiConnected()) {
        // Debug
        // Serial.printf("Favorite size: %d\n", favorite.size());
        // serializeJsonPretty(favorite, Serial);
        // Debug
        String dwnJsonPath = dwn_path;
        if (!dwnJsonPath.startsWith("/")) dwnJsonPath = "/" + dwnJsonPath;
        if (!dwnJsonPath.endsWith("/")) dwnJsonPath += "/";
        dwnJsonPath += "downloaded.json";
        bool hasDownloads = sdcardMounted && SDM.exists(dwnJsonPath);
        if (favorite.size() > 0 || hasDownloads) {
            options.clear();
            options.push_back({UI_TEXT("OTA List", "Список OTA"), [&]() {
                                   fav = false;
                                   upd = false;
                               }});
            if (favorite.size() > 0) options.push_back({UI_TEXT("Favorite List", "Избранное"), [&]() { fav = true; }});
            if (hasDownloads) options.push_back({UI_TEXT("Check for Updates", "Проверить обновления"), [&]() { upd = true; }});
            options.push_back({UI_TEXT("Main Menu", "Главное меню"), [=]() { returnToMenu = true; }});
            loopOptions(options);
        }
        if (returnToMenu) return;
        if (upd) {
            if (checkForUpdates()) loopFirmware(true);
        } else if (fav) {
            int idx = 0;
            auto NavMenu = [&](int fw) {
                options.clear();
                if (favorite[fw]["fid"].as<String>().length() > 0) {
                    options.push_back({UI_TEXT("View firmware", "Просмотр прошивки"), [=]() {
                                           loopVersions(favorite[fw]["fid"].as<String>());
                                       }});
                } else {
                    options.push_back({UI_TEXT("Install", "Прошить"), [=]() {
                                           installExtFirmware(favorite[fw]["link"].as<String>());
                                       }});
                }
                options.push_back({UI_TEXT("Remove Favorite", "Убрать из избранного"), [=]() {
                                       favorite.remove(fw);
                                       saveConfigs();
                                   }});
                options.push_back({UI_TEXT("Back to List", "К списку"), [=]() { /* Do nothing, just return */ }});
                options.push_back({UI_TEXT("Main Menu", "Главное меню"), [=]() { returnToMenu = true; }});
                loopOptions(options);
            };
        RELOAD:
            options.clear();
            int count = 0;
            for (JsonObject item : favorite) {
                options.push_back({item["name"].as<String>(), [=]() { NavMenu(count); }});
                count++;
            }
            options.push_back({UI_TEXT("Main Menu", "Главное меню"), [=]() { returnToMenu = true; }, ALCOLOR});
            idx = loopOptions(options, false, FGCOLOR, BGCOLOR, false, idx);
            if (!returnToMenu && idx != -1) goto RELOAD;
        } else {
            if (GetJsonFromLauncherHub()) loopFirmware();
        }
    }
    tft->fillScreen(BGCOLOR);
#endif
}

#ifndef DISABLE_OTA

/***************************************************************************************
** Function name: replaceChars
** Description:   Replace some characters for _
***************************************************************************************/
String replaceChars(String input) {
    // Define os caracteres que devem ser substituídos
    const char charsToReplace[] = {'<', '>', ':', '\"', '/', '\\', '|', '?', '*', '\'', '`', '&'};
    // Define o caractere de substituição (neste exemplo, usamos um espaço)
    const char replacementChar = '_';

    // Percorre a string e substitui os caracteres especificados
    for (size_t i = 0; i < sizeof(charsToReplace); i++) {
        input.replace(String(charsToReplace[i]), String(replacementChar));
    }

    for (size_t i = 0; i < input.length(); i++) {
        if (input[i] < 32) { input.setCharAt(i, replacementChar); }
    }

    input.trim();
    while (input.endsWith(".") || input.endsWith(" ")) { input.remove(input.length() - 1); }

    if (input.isEmpty()) input = "firmware";

    return input;
}

struct RangeBufferContext {
    uint8_t *buffer;
    size_t capacity;
    size_t written;
};

bool rangeBufferCb(const uint8_t *data, size_t len, void *ctx) {
    RangeBufferContext *range = static_cast<RangeBufferContext *>(ctx);
    if (!range || !range->buffer || range->written + len > range->capacity) return false;
    memcpy(range->buffer + range->written, data, len);
    range->written += len;
    return true;
}

static uint8_t inputHandlerPauseDepth = 0;

void pauseInputHandlerTask() {
    if (!xHandle) return;
    if (inputHandlerPauseDepth++ == 0) vTaskSuspend(xHandle);
}

void resumeInputHandlerTask() {
    if (!xHandle || inputHandlerPauseDepth == 0) return;
    inputHandlerPauseDepth--;
    if (inputHandlerPauseDepth == 0) {
        // Time spent suspended is not idle time. checkPowerSaveTime() lives in the very
        // task we froze, so the screen-off deadline went on ageing with nothing able to
        // act on it; the first tick after the resume finds it long past and blanks the
        // display just as the outcome — often an error — reaches the screen.
        wakeUpScreen();
        vTaskResume(xHandle);
    }
}

bool discardHttpCb(const uint8_t *, size_t, void *) { return true; }

bool parseContentRangeTotal(const char *contentRange, size_t &total) {
    if (!contentRange) return false;
    String range = contentRange;
    int slash = range.lastIndexOf('/');
    if (slash < 0 || slash + 1 >= range.length()) return false;
    total = range.substring(slash + 1).toInt();
    return total > 0;
}

bool getRemoteFileSize(const String &url, size_t &size, const char *hwid = nullptr) {
    String activeUrl = url;
    for (uint8_t attempt = 0; attempt < 2; ++attempt) {
        LauncherHttpResponse response;
        bool ok = launcherHttpGetRange(activeUrl.c_str(), 0, 1, discardHttpCb, nullptr, &response, hwid);
        if (ok && response.status == 206) return parseContentRangeTotal(response.content_range, size);
        // A redirect the device can't follow is api.launcherhub.net's answer, not a
        // hiccup on the CDN side; fall back to /proxy (server-side fetch) once
        // instead of failing the whole install before it even starts.
        const bool shouldTryProxy =
            activeUrl.indexOf("/download?") >= 0 &&
            (response.status == 0 || (response.status >= 300 && response.status < 400));
        if (attempt == 0 && shouldTryProxy) {
            activeUrl.replace("/download?", "/proxy?");
            launcherConsolePrintf("Redirect not followed, falling back to /proxy for size probe\n");
            continue;
        }
        return false;
    }
    return false;
}

struct FileDownloadContext {
    File *file;
    size_t downloaded;
    size_t expected;
    long progressTick;
    LauncherHttpResponse *response; // back-pointer to get content_length once headers arrive
};

bool fileDownloadCb(const uint8_t *data, size_t len, void *ctx) {
    FileDownloadContext *download = static_cast<FileDownloadContext *>(ctx);
    if (!download || !download->file) return false;

    if (download->downloaded == 0) RAM_LOG("fileDownloadCb-first-chunk");

    // On the first chunk, content_length is already populated by fetch_headers.
    // Use it to initialize the progress bar with the real file size.
    if (download->expected == 0 && download->response && download->response->content_length > 0) {
        download->expected = static_cast<size_t>(download->response->content_length);
        progressHandler(0, download->expected);
    }

    size_t totalWrote = 0;
    constexpr size_t sdWriteChunk = 512;
    while (totalWrote < len) {
        const size_t part = min(sdWriteChunk, len - totalWrote);
        size_t wrote = download->file->write(data + totalWrote, part);
        if (wrote != part) {
            download->file->flush();
            vTaskDelay(pdMS_TO_TICKS(20));
            wrote = download->file->write(data + totalWrote, part);
        }
        if (wrote != part) {
            launcherConsolePrintf(
                "Download: SD write failed at pos 0x%06X (%u/%u bytes)\n",
                (unsigned)(download->downloaded + totalWrote),
                (unsigned)wrote,
                (unsigned)part
            );
            return false;
        }
        totalWrote += wrote;
    }
    download->downloaded += totalWrote;

    if (download->expected > 0) {
        if (download->progressTick >= 10) {
            download->file->flush();
            vTaskDelay(pdMS_TO_TICKS(2));
            progressHandler(download->downloaded, download->expected);
            RAM_LOG("fileDownloadCb-progress");
            vTaskDelay(pdMS_TO_TICKS(2));
            download->progressTick = 0;
        } else {
            download->progressTick++;
        }
    }
    return true;
}

struct RawHttpUpdateContext {
    uint32_t address;
    size_t partitionSize;
    size_t skipRemaining;
    size_t expected;
    size_t written;
    bool appImage;
    bool started;
    // When set, the image is downloaded here (PSRAM) and flashed only after the HTTP transfer ends:
    // flash ops in the RX callback stall ESP-Hosted's SDIO RX path on P4 and the stream times out.
    uint8_t *buffer;
    int progHandler; // prog_handler to restore for the flash phase
};

// Tries to buffer the whole image in PSRAM; the download phase then shows "Downloading".
void rawHttpUpdatePrepare(RawHttpUpdateContext &u) {
    u.buffer = static_cast<uint8_t *>(heap_caps_malloc(u.expected, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    u.progHandler = prog_handler;
    if (u.buffer) prog_handler = 2;
}

bool launcherRawUpdateHttpCb(const uint8_t *data, size_t len, void *ctx) {
    RawHttpUpdateContext *updateCtx = static_cast<RawHttpUpdateContext *>(ctx);
    if (!updateCtx) return false;
    if (updateCtx->skipRemaining > 0) {
        const size_t skip = min(len, updateCtx->skipRemaining);
        data += skip;
        len -= skip;
        updateCtx->skipRemaining -= skip;
        if (len == 0) return true;
    }
    if (updateCtx->buffer) {
        const size_t room = updateCtx->expected - updateCtx->written;
        const size_t copyLen = len > room ? room : len;
        if (updateCtx->written == 0) progressHandler(0, updateCtx->expected);
        memcpy(updateCtx->buffer + updateCtx->written, data, copyLen);
        updateCtx->written += copyLen;
        progressHandler(updateCtx->written, updateCtx->expected);
        return true;
    }
    if (!updateCtx->started) {
        if (!launcherRawUpdateBegin(
                updateCtx->address, updateCtx->partitionSize, updateCtx->expected, updateCtx->appImage
            )) {
            return false;
        }
        updateCtx->started = true;
        progressHandler(0, updateCtx->expected);
    }
    const size_t remaining =
        updateCtx->written < updateCtx->expected ? updateCtx->expected - updateCtx->written : 0;
    const size_t writeLen = len > remaining ? remaining : len;
    if (writeLen == 0) return true;
    size_t wrote = launcherRawUpdateWrite(data, writeLen);
    if (wrote != writeLen) { return false; }
    updateCtx->written += wrote;
    progressHandler(updateCtx->written, updateCtx->expected);
    return true;
}

// Flashes a PSRAM-buffered download (if any) and closes the update. Frees the buffer.
bool rawHttpUpdateFinish(RawHttpUpdateContext &u) {
    bool ok = u.written == u.expected;
    if (ok && u.buffer) {
        prog_handler = u.progHandler;
        progressHandler(0, u.expected);
        ok = launcherRawUpdateBegin(u.address, u.partitionSize, u.expected, u.appImage);
        for (size_t pos = 0; ok && pos < u.expected; pos += 4096) {
            const size_t len = min<size_t>(4096, u.expected - pos);
            ok = launcherRawUpdateWrite(u.buffer + pos, len) == len;
            progressHandler(pos + len, u.expected);
        }
    }
    free(u.buffer);
    u.buffer = nullptr;
    prog_handler = u.progHandler;
    return ok && launcherRawUpdateEnd();
}

bool flashRawRangeFromHttp(
    const String &url, uint32_t sourceOffset, size_t imageSize, const LauncherPartitionEntry &target,
    bool appImage, const char *hwid = nullptr, String *errorOut = nullptr
) {
    pauseInputHandlerTask();
    RawHttpUpdateContext update = {
        target.offset, target.size, sourceOffset, imageSize, 0, appImage, false, nullptr, 0
    };
    rawHttpUpdatePrepare(update);
    LauncherHttpResponse response;
    RAM_LOG("flashRawRangeFromHttp-stream");
    launcherConsolePrintf(
        "HTTP install %u bytes, %s\n", (unsigned)imageSize, update.buffer ? "PSRAM" : "stream"
    );
    bool httpOk =
        launcherHttpGetStream(url.c_str(), launcherRawUpdateHttpCb, &update, &response, "HWID", hwid);
    bool complete = update.written == imageSize;
    bool ok = rawHttpUpdateFinish(update);
    if (ok && !appImage) {
        String patchError;
        if (!launcherPatchReducedLittlefsSuperblocks(target, &patchError)) {
            launcherConsolePrintf(
                "LittleFS patch failed after HTTP copy label=%s offset=0x%08X size=0x%08X: %s\n",
                target.label,
                target.offset,
                target.size,
                patchError.c_str()
            );
            ok = false;
        }
    }
    if (!ok && errorOut) {
        if (launcherUpdateLastError() != LAUNCHER_UPDATE_ERROR_OK) {
            *errorOut = launcherUpdateLastErrorName();
        } else if (!httpOk && response.transport_error != 0) {
            *errorOut = String("HTTP transport error ") + response.transport_error;
        } else if (!httpOk && response.status != 0) {
            *errorOut = response.status >= 300 && response.status < 400
                            ? String("Redirect ") + response.status + " not followed"
                            : String("HTTP status ") + response.status;
        } else if (!complete) {
            *errorOut = String("Download incomplete (") + update.written + "/" + imageSize + ")";
        } else {
            *errorOut = "Unknown failure";
        }
    }
    resumeInputHandlerTask();
    return ok;
}

// `sourceFile` names the install in the app registry and backupData.json ("ota::/<file>");
// empty uses the URL's file name.
bool installFirmwareDynamic(
    const String &fileAddr, const String &file, uint32_t appSize, uint32_t appPartitionSize,
    uint32_t appOffset, bool nb, std::vector<LauncherInstallDataPartition> &dataPartitions,
    const String &installedName, const String &updateLabel = "", const String &sourceFile = ""
) {
    String error;
    LauncherPartitionTable table;
    if (!launcherPartitionReadCurrent(table, &error)) {
        displayError(error.length() ? error : UI_TEXT("Partition read failed", "Ошибка чтения раздела"));
        return false;
    }

    size_t updateSize = appSize;
    String hwid = String(launcherNetworkMac().c_str());
    if (updateSize == 0) {
        size_t remoteSize = 0;
        if (!getRemoteFileSize(fileAddr, remoteSize, hwid.c_str())) {
            displayError(UI_TEXT("Size failed", "Ошибка размера"));
            return false;
        }
        if (nb) {
            updateSize = remoteSize;
        } else {
            if (appOffset >= remoteSize) {
                displayError(UI_TEXT("Bad app offset", "Неверное смещение"));
                return false;
            }
            updateSize = remoteSize - appOffset;
        }
    }
    if (updateSize == 0) {
        displayError(UI_TEXT("Invalid app size", "Неверный размер"));
        return false;
    }
    if (appPartitionSize == 0 || appPartitionSize < updateSize) appPartitionSize = updateSize;

    LauncherPartitionEntry appEntry;
    // "Update <app>": the app being replaced may come from another file (other appNum).
    String oldAppNum = updateLabel.isEmpty() ? "" : launcherAppNumForLabel(updateLabel.c_str());

    if (updateLabel.isEmpty() ? !launcherSelectInstallLayout(
                                    table,
                                    appPartitionSize,
                                    launcherInstallNextAppLabel(table, file, installedName),
                                    dataPartitions,
                                    appEntry,
                                    error
                                )
                              : !launcherSelectUpdateLayout(
                                    table, appPartitionSize, updateLabel, dataPartitions, appEntry, error
                                )) {
        displayError(error.length() ? error : UI_TEXT("No install space", "Не хватает места"));
        return false;
    }

    pauseInputHandlerTask();
    bool success = false;
    prog_handler = 0;
    if (!updateLabel.isEmpty() && !launcherApplyUpdateLayoutMoves(table, appEntry, error)) {
        displayError(error.length() ? error : UI_TEXT("Move failed", "Ошибка переноса"));
        goto DONE;
    }
    progressHandler(0, updateSize);
    {
        String appError;
        if (!flashRawRangeFromHttp(
                fileAddr, nb ? 0 : appOffset, updateSize, appEntry, true, hwid.c_str(), &appError
            )) {
            displayError(String("APP: ") + appError);
            goto DONE;
        }
    }

    for (const auto &dp : dataPartitions) {
        if (!dp.hasEntry || dp.copySize == 0) continue;
        const char *typeStr = dp.subtype == 0x81 ? "FAT" : dp.subtype == 0x83 ? "LittleFS" : "SPIFFS";
        displayRedStripe(String(UI_TEXT("Installing ", "Установка ")) + typeStr);
        prog_handler = 1;
        const uint32_t copySize = dp.copySize > dp.entry.size ? dp.entry.size : dp.copySize;
        progressHandler(0, copySize);
        // Data that ships as a separate file is fetched from its own URL at its own
        // source offset; embedded data keeps using the app image URL (fileAddr).
        const String &partAddr = dp.sourceUrl.isEmpty() ? fileAddr : dp.sourceUrl;
        String dpError;
        if (!flashRawRangeFromHttp(
                partAddr, dp.sourceOffset, copySize, dp.entry, false, hwid.c_str(), &dpError
            )) {
            displayError(String(typeStr) + ": " + dpError);
            goto DONE;
        }
    }

    displayRedStripe(UI_TEXT("Writing table", "Запись таблицы"));
    if (!launcherPartitionWriteGeneratedTable(table, &error)) {
        displayError(error.length() ? error : UI_TEXT("Table failed", "Ошибка таблицы"));
        goto DONE;
    }

    displayRedStripe(UI_TEXT("Setting boot", "Настройка запуска"));
    if (!launcherPartitionSetOtaBoot(table, appEntry.subtype, &error)) {
        displayError(error.length() ? error : UI_TEXT("Boot failed", "Сбой запуска"));
        goto DONE;
    }

    {
        std::vector<String> fatLabels;
        String registeredSpiffsLabel;
        for (const auto &dp : dataPartitions) {
            if (!dp.hasEntry) continue;
            if (dp.subtype == 0x81) fatLabels.push_back(dp.label);
            else registeredSpiffsLabel = dp.label;
        }
        String sourceName = sourceFile;
        if (sourceName.isEmpty()) {
            sourceName = file.substring(0, file.indexOf('?') >= 0 ? file.indexOf('?') : file.length());
            sourceName = sourceName.substring(sourceName.lastIndexOf('/') + 1);
        }
        // Not an SD path: "ota::/" keeps it apart from SD installs of a file with the same name.
        sourceName = "ota::/" + sourceName;
        launcherSaveInstalledAppMetadata(
            table, appEntry, sourceName, installedName, fatLabels, registeredSpiffsLabel
        );
        launcherRegisterInstalledBackup(
            sourceName, launcherInstallAppDisplayName(sourceName, installedName), oldAppNum, dataPartitions
        );
    }

    saveIntoNVS();
    success = true;

DONE:
    resumeInputHandlerTask();
    if (success) {
        displayRedStripe(UI_TEXT("Restarting", "Перезагрузка"));
        launcherDelayMs(500);

        return releaseHeapObjectsAndReboot();
    }
    return success;
}

// outStatus, when given, receives the HTTP status of the last attempt, so the caller
// can tell a definitive server answer (e.g. 404 for a category with no firmware
// registered yet) from a transport failure and word the message itself.
bool getInfo(
    const String &serverUrl, JsonDocument &_doc, JsonDocument *filter = nullptr, int *outStatus = nullptr
) {
    if (!launcherNetworkReady()) {
        displayError(UI_TEXT("Network offline", "Нет сети"));
        return false;
    }

    pauseInputHandlerTask();
    resetTftDisplay();
    tft->setTextSize(_fm);
    drawScreenFrame(FGCOLOR);
    tft->drawCentreString("Getting info from", tftWidth / 2, tftHeight / 3, 1);
    tft->drawCentreString("LauncherHub", tftWidth / 2, tftHeight / 3 + _fm * 9, 1);
    tft->display(false);
    tft->setCursor(18, tftHeight / 3 + _fm * 9 * 2);
    const uint8_t maxAttempts = 5;
    for (uint8_t attempt = 0; attempt < maxAttempts; ++attempt) {
        String payload;
        LauncherHttpResponse resp;
        launcherConsolePrintf("getInfo: GET attempt %u url_len=%u\n", attempt + 1, serverUrl.length());
        if (launcherHttpGetToString(serverUrl.c_str(), payload, 65536, &resp)) {
            launcherConsolePrintf("getInfo: GET ok status=%d bytes=%u\n", resp.status, payload.length());
            _doc.clear();
            RAM_LOG("getInfo-before-parse");
            DeserializationError error =
                filter ? deserializeJson(_doc, payload, DeserializationOption::Filter(*filter))
                       : deserializeJson(_doc, payload);
            if (error) {
                displayError(String("JSON Parse Failed: ") + error.c_str());
                _doc.clear();
                resumeInputHandlerTask();
                return false;
            }
            RAM_LOG("getInfo-after-parse");
            resumeInputHandlerTask();
            return true;
        }

        // Report why this attempt failed: a transport error (network/TLS/timeout)
        // surfaces as a negative esp_err_t in transport_error; otherwise the HTTP
        // status (e.g. 404, 500) explains the failure.
        String reason;
        if (resp.status >= 200 && resp.status < 600 && resp.status != 0) {
            reason = String("HTTP ") + resp.status;
        } else {
            reason = String("Net err ") + resp.transport_error;
        }
        launcherConsolePrintf(
            "getInfo: GET failed attempt=%u status=%d transport=%d\n",
            attempt + 1,
            resp.status,
            resp.transport_error
        );
        if (outStatus) *outStatus = resp.status;

        // A 4xx is the server's final answer, not a glitch: retrying the same request
        // can only get the same reply, so stop burning attempts and let the caller
        // explain it.
        if (resp.status >= 400 && resp.status < 500) {
            resumeInputHandlerTask();
            if (!outStatus) displayError(reason);
            return false;
        }

        displayRedStripe(String("GET failed (") + (attempt + 1) + "/" + maxAttempts + "): " + reason);

        // The connection may have dropped mid-flow; abort early instead of burning
        // the remaining attempts (each can block up to the HTTP timeout).
        if (!launcherNetworkReady()) {
            displayError(UI_TEXT("Network disconnected", "Соединение потеряно"));
            resumeInputHandlerTask();
            return false;
        }

        tftprint(".", 10);
        vTaskDelay(pdTICKS_TO_MS(500));
    }

    displayError(UI_TEXT("Server unreachable", "Сервер недоступен"));
    resumeInputHandlerTask();
    return false;
}

/***************************************************************************************
** Function name: GetJsonFromLauncherHub
** Description:   Gets JSON from github server
***************************************************************************************/
String encodeQueryValue(const String &value) {
    String encoded;
    for (size_t i = 0; i < value.length(); ++i) {
        char c = value[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~') {
            encoded += c;
        } else {
            char hex[4];
            snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned char>(c));
            encoded += hex;
        }
    }
    return encoded;
}

String normalizeExtraQuery(String extra) {
    extra.trim();
    while (extra.startsWith("/") || extra.startsWith("\\")) { extra.remove(0, 1); }
    if (extra.length() == 0) return extra;
    if (!extra.startsWith("&") && !extra.startsWith("?")) extra = "&" + extra;
    return extra;
}

bool GetJsonFromLauncherHub(uint8_t page, const String &order, bool star, const String &query) {
    String q = "&order_by=" + order;
    q += page > 1 ? "&page=" + String(page) : "";
    q += query.length() > 0 ? "&q=" + encodeQueryValue(query) : "";
    q += star ? "&star=1" : "";
#ifdef OTA_EXTRA
    q += normalizeExtraQuery(String(OTA_EXTRA));
#endif
    String serverUrl = "https://api.launcherhub.net/firmwares?category=" + ota_tag + q;

    JsonDocument filter;
    buildFirmwareListFilter(filter);
    int status = 0;
    if (getInfo(serverUrl, doc, &filter, &status)) {
        total_firmware = doc["total"].as<int>();
        num_pages = doc["total"].as<int>() / doc["page_size"].as<int>();
        current_page = page;
        RAM_LOG("firmwareList-doc-resident");
        return true;
    }
    // 404 means LauncherHub doesn't know this category at all
    // ({"error":"Category not found."}): nothing was ever published for this
    // device, so there is nothing to retry and nothing to list.
    if (status == 404) {
        displayError(UI_TEXT("No firmware available on the list", "Список прошивок пуст"), true);
        return false;
    }
    displayError(UI_TEXT("Firmware list fetch Failed", "Ошибка загрузки списка"));
    return false;
}
JsonDocument getVersionInfo(const String &fid) {
    JsonDocument versions(launcherJsonAllocator());
    String serverUrl = "https://api.launcherhub.net/firmwares?fid=" + fid;
    if (!getInfo(serverUrl, versions)) displayError(UI_TEXT("Version fetch Failed", "Ошибка загрузки версии"));
    return versions;
}

// ArduinoJson's ::String converter falls back to serializeJson() (yielding the
// literal text "null") when the variant isn't a JSON string, so a plain .as<String>()
// on an absent/optional manifest field (e.g. "data": null) does NOT come back empty.
// Use this wherever a field may legitimately be null to get a real empty String instead.
static String jsonOptString(JsonVariantConst v) {
    return v.is<const char *>() ? String(v.as<const char *>()) : String();
}

// Resolves the HTTP URL a data partition's payload should be fetched from during an
// OTA install. Returns empty when the payload is embedded in the app image (manifest
// "source" is "firmware" or absent); otherwise the direct URL of the matching
// install.sources entry (e.g. a standalone SPIFFS/LittleFS image).
static String buildSourceUrl(const String &fid, const String &sourceUrl, bool useProxy);

static String resolveDataPartitionSource(JsonObject part, JsonObject sources) {
    String src = jsonOptString(part["source"]);
    if (src.isEmpty() || src == "firmware" || sources.isNull()) return String();
    String url = jsonOptString(sources[src]);
    if (url.isEmpty()) return String();
    return buildSourceUrl(String(), url, false);
}

void installFirmwareFromManifest(const String &fid, const String &version, String installedName) {
    JsonDocument detail(launcherJsonAllocator());
    String serverUrl =
        "https://api.launcherhub.net/firmwares?fid=" + fid + "&version=" + encodeQueryValue(version);
    if (!getInfo(serverUrl, detail)) {
        displayError(UI_TEXT("Install info failed", "Нет данных установки"));
        return;
    }

    JsonObject versionObj = detail["version"].as<JsonObject>();
    JsonObject install = versionObj["install"].as<JsonObject>();
    JsonObject app = install["app"].as<JsonObject>();
    JsonArray partitions = install["partitions"].as<JsonArray>();
    JsonObject sources = install["sources"].as<JsonObject>();
    String file = versionObj["file"].as<String>();
    if (file.isEmpty() || app.isNull()) {
        displayError(UI_TEXT("Bad install info", "Ошибка данных установки"));
        return;
    }

    uint32_t appOffset = app["source_offset"] | 0;
    uint32_t appCopySize = app["image_size"] | 0;
    uint32_t appPartitionSize = appCopySize;
    bool nb = appOffset == 0;

    std::vector<LauncherInstallDataPartition> dataPartitions;

    for (JsonObject part : partitions) {
        String type = part["type"].as<String>();
        String subtype = part["subtype"].as<String>();
        if (type == "app" && subtype == "ota") {
            appOffset = part["source_offset"] | appOffset;
            appCopySize = part["copy_size"] | appCopySize;
            appPartitionSize = appCopySize;
            nb = appOffset == 0;
        } else if (type == "data" && (subtype == "spiffs" || subtype == "littlefs")) {
            LauncherInstallDataPartition dp;
            dp.subtype = (subtype == "littlefs") ? 0x83 : 0x82;
            uint32_t declaredSize = part["size"] | 0;
            dp.sourceOffset = part["source_offset"] | 0;
            dp.copySize = part["copy_size"] | 0;
            dp.sourceUrl = resolveDataPartitionSource(part, sources);
            dp.label = part["label"].as<String>();
            if (dp.label.isEmpty()) dp.label = "spiffs";
            // accept data partitions as they are
            if (dp.label != "label" && dp.copySize > 0 && declaredSize > LAUNCHER_DEFAULT_SPIFFS_SIZE) {
                dp.partitionSize = declaredSize;
            } else if (declaredSize > LAUNCHER_DEFAULT_SPIFFS_THRESHOLD) {
                dp.partitionSize = LAUNCHER_INSTALL_USE_REMAINING_SPIFFS_SIZE;
            } else {
                dp.partitionSize = LAUNCHER_DEFAULT_SPIFFS_SIZE;
            }
            dataPartitions.push_back(dp);
        } else if (type == "data" && subtype == "fat") {
            LauncherInstallDataPartition dp;
            dp.subtype = 0x81;
            dp.label = part["label"].as<String>();
            bool hasExistingFat = std::any_of(
                dataPartitions.begin(), dataPartitions.end(), [](const LauncherInstallDataPartition &d) {
                    return d.subtype == 0x81;
                }
            );
            uint32_t declaredSize = part["size"] | 0;
            dp.sourceOffset = part["source_offset"] | 0;
            dp.sourceUrl = resolveDataPartitionSource(part, sources);
            uint32_t requestedCopySize = part["copy_size"] | 0;
            LauncherPartitionPayloadPlan payload =
                launcherPartitionFatPayloadPlan(dp.label.c_str(), declaredSize, requestedCopySize);
            dp.partitionSize = payload.partitionSize;
            dp.copySize = payload.copySize;
            dataPartitions.push_back(dp);
        }
    }

    if (appCopySize == 0 || appPartitionSize == 0) {
        displayError(UI_TEXT("Invalid app size", "Неверный размер"));
        return;
    }

    String fileAddr = buildSourceUrl(fid, file, true);
    if (!file.startsWith("http")) file = M5_SERVER_PATH + file;
    if (fid == "") fileAddr = file;

    String manifestName = detail["name"].as<String>();
    if (!manifestName.isEmpty()) installedName = manifestName;
    // Same file name "Download->SD" saves, so OTA and SD installs of a release match each other.
    String sourceFile = installedName;
    String versionSuffix = " - " + version;
    if (sourceFile.endsWith(versionSuffix)) sourceFile.remove(sourceFile.length() - versionSuffix.length());
    sourceFile = replaceChars(sourceFile + "." + version.substring(0, 10)) + ".bin";

    // "Update <app>" when an installed app came from a file with the same version-free name
    // and the image fits in it, in free space next to it, or after compacting the flash.
    String updateLabel;
    {
        String label = launcherInstallUpdateTarget(
            launcherFindAppLabelForSource(sourceFile), appPartitionSize, dataPartitions
        );
        if (!label.isEmpty()) {
            int choice = -1;
            std::vector<Option> opts = {
                {UI_TEXT("New Install", "Новая установка"),                                             [&]() { choice = 0; }},
                {UI_TEXT("Update ", "Обновить ") + launcherAppDisplayNameForLabel(label.c_str()), [&]() { choice = 1; }},
                {UI_TEXT("Cancel", "Отмена"),                                                  [&]() { choice = 2; }},
            };
            loopOptions(opts);
            if (choice < 0 || choice == 2) return;
            if (choice == 1) updateLabel = label;
        }
    }

    if (!installFirmwareDynamic(
            fileAddr,
            file,
            appCopySize,
            appPartitionSize,
            appOffset,
            nb,
            dataPartitions,
            installedName,
            updateLabel,
            sourceFile
        )) {
        launcherDelayMs(2500);
    }
}
/***************************************************************************************
** Function name: downloadFirmware
** Description:   Downloads the firmware and save into the SDCard
***************************************************************************************/
void saveDownloadedFirmware(const String &folder, const String &fid, const String &version) {
    if (fid.isEmpty() || version.isEmpty()) return;
    if (!setupSdCard()) return;
    String path = folder;
    if (!path.startsWith("/")) path = "/" + path;
    if (!path.endsWith("/")) path += "/";
    path += "downloaded.json";

    JsonDocument dwnDoc;
    File f = SDM.open(path, FILE_READ);
    if (f) {
        deserializeJson(dwnDoc, f);
        f.close();
    }
    JsonArray arr = dwnDoc.as<JsonArray>();
    if (arr.isNull()) {
        dwnDoc.clear();
        arr = dwnDoc.to<JsonArray>();
    }
    JsonObject obj;
    if (arr.size() > 0) obj = arr[0].as<JsonObject>();
    if (obj.isNull()) obj = arr.add<JsonObject>();
    obj[fid] = version;

    f = SDM.open(path, FILE_WRITE);
    if (f) {
        serializeJson(dwnDoc, f);
        f.close();
    }
}

bool checkForUpdates() {
    if (!setupSdCard()) return false;
    String path = dwn_path;
    if (!path.startsWith("/")) path = "/" + path;
    if (!path.endsWith("/")) path += "/";
    path += "downloaded.json";

    File f = SDM.open(path, FILE_READ);
    if (!f) {
        displayError(UI_TEXT("No downloads found", "Загрузок нет"));
        return false;
    }
    String body;
    while (f.available()) body += (char)f.read();
    f.close();

    if (body.isEmpty() || body == "[]" || body == "[{}]") {
        displayError(UI_TEXT("No downloads found", "Загрузок нет"));
        return false;
    }

    displayRedStripe(UI_TEXT("Checking updates...", "Проверка обновлений..."));
    pauseInputHandlerTask();
    String serverUrl = String("https://api.launcherhub.net/updateList");
    String response;
    LauncherHttpResponse httpResp;
    bool ok = launcherHttpPost(serverUrl.c_str(), body.c_str(), body.length(), response, 65536, &httpResp);
    resumeInputHandlerTask();

    if (!ok || response.isEmpty()) {
        displayError(UI_TEXT("Update check failed", "Ошибка проверки обновлений"));
        return false;
    }

    doc.clear();
    JsonDocument filter;
    buildFirmwareListFilter(filter);
    RAM_LOG("updateList-before-parse");
    DeserializationError err = deserializeJson(doc, response, DeserializationOption::Filter(filter));
    RAM_LOG("updateList-after-parse");
    if (err) {
        displayError(UI_TEXT("Bad server response", "Ошибка ответа сервера"));
        return false;
    }

    total_firmware = doc["total"] | 0;

    if (total_firmware == 0) {
        displayError(UI_TEXT("No updates found", "Обновлений нет"));
        return false;
    }

    // loopFirmware() reads doc["page_size"] and doc["page"] to build the list;
    // inject them so all update results fit on one page
    doc["page_size"] = (int)total_firmware;
    doc["page"] = 1;
    num_pages = 1;
    current_page = 1;
    return true;
}

/***************************************************************************************
** Function name: launcherBootloaderFlashOffset
** Description:   Flash address of the second-stage bootloader for the running chip,
**               taken straight from the IDF sdkconfig (CONFIG_BOOTLOADER_OFFSET_IN_FLASH).
***************************************************************************************/
static uint32_t launcherBootloaderFlashOffset() {
#ifdef CONFIG_BOOTLOADER_OFFSET_IN_FLASH
    return CONFIG_BOOTLOADER_OFFSET_IN_FLASH;
#elif CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S2
    return 0x1000;
#elif CONFIG_IDF_TARGET_ESP32P4 || CONFIG_IDF_TARGET_ESP32C5
    return 0x2000;
#else
    return 0x0;
#endif
}

// Streams one HTTP source into the merged image, tracking the running write
// position so gaps between components can be padded with 0xFF (erased flash).
// Optionally snapshots a window of the stream (captureBuf/Start/Len) so the
// embedded partition table of a factory image can be read without seeking back.
struct MergedDownloadContext {
    File *file;
    size_t *pos;
    size_t sourceExpected;
    size_t sourceWritten;
    long progressTick;
    LauncherHttpResponse *response;
    uint8_t *captureBuf;
    size_t captureStart;
    size_t captureLen;
};

static bool mergedDownloadCb(const uint8_t *data, size_t len, void *ctx) {
    MergedDownloadContext *d = static_cast<MergedDownloadContext *>(ctx);
    if (!d || !d->file) return false;

    if (d->sourceExpected == 0 && d->response && d->response->content_length > 0) {
        d->sourceExpected = static_cast<size_t>(d->response->content_length);
        progressHandler(0, d->sourceExpected);
    }

    const size_t absStart = *d->pos; // absolute file offset this chunk lands at

    size_t totalWrote = 0;
    constexpr size_t sdWriteChunk = 512;
    while (totalWrote < len) {
        const size_t part = min(sdWriteChunk, len - totalWrote);

        size_t written = d->file->write(data + totalWrote, part);
        if (written != part) {
            d->file->flush();
            vTaskDelay(pdMS_TO_TICKS(20));
            written = d->file->write(data + totalWrote, part);
        }
        if (written != part) {
            launcherConsolePrintf(
                "Merge: SD write failed at pos 0x%06X (%u/%u bytes)\n",
                (unsigned)(*d->pos + totalWrote),
                (unsigned)written,
                (unsigned)part
            );
            return false;
        }
        totalWrote += part;
    }
    d->sourceWritten += totalWrote;
    *d->pos += totalWrote;

    // Snapshot the requested window (e.g. the partition table at 0x8000) as it
    // streams by, so callers can parse it without reopening/seeking the file.
    if (d->captureBuf && d->captureLen) {
        const size_t capEnd = d->captureStart + d->captureLen;
        const size_t s = max(absStart, d->captureStart);
        const size_t e = min(absStart + len, capEnd);
        if (s < e) memcpy(d->captureBuf + (s - d->captureStart), data + (s - absStart), e - s);
    }

    if (d->sourceExpected > 0) {
        if (d->progressTick >= 10) {
            d->file->flush();
            vTaskDelay(pdMS_TO_TICKS(2));
            progressHandler(d->sourceWritten, d->sourceExpected);
            vTaskDelay(pdMS_TO_TICKS(2));
            d->progressTick = 0;
        } else {
            d->progressTick++;
        }
    }
    return true;
}

static void waitOrDelay(bool autoAdvance, uint16_t delayMs) {
    if (autoAdvance) launcherDelayMs(delayMs);
    else
        while (!check(SelPress)) yield();
}

static bool reportDownloadOutcome(
    bool ok, const String &filePath, const String &folder, const String &fid, const String &version,
    bool autoAdvance, const char *successLog
) {
    if (!ok) {
        SDM.remove(filePath);
        displayRedStripe(UI_TEXT("Download FAILED", "Сбой загрузки"));
        waitOrDelay(autoAdvance, 1500);
        return false;
    }

    progressHandler(100, 100);
    launcherConsolePrintln(successLog);
    saveDownloadedFirmware(folder, fid, version);
    displayRedStripe(UI_TEXT(" Downloaded ", "Загружено"));
    waitOrDelay(autoAdvance, 1000);
    return true;
}

// Pads the merged file with 0xFF from the current write position up to `target`.
static bool padMergedFile(File &file, size_t &pos, size_t target) {
    if (pos > target) {
        launcherConsolePrintf(
            "Merge: overlap while placing source at 0x%06X (pos 0x%06X)\n", (unsigned)target, (unsigned)pos
        );
        return false; // components overlap: malformed manifest
    }
    constexpr size_t padProgressThreshold = 128 * 1024;
    constexpr size_t padProgressStep = 64 * 1024; // redraw at most once per 32KB written
    const size_t total = target - pos;
    const bool report = total > padProgressThreshold;
    if (report) {
        progressHandler(0, total); // repaints the frame, so label it afterwards
        displayRedStripe(UI_TEXT("Padding..", "Выравнивание"));
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    uint8_t ff[4096];
    memset(ff, 0xFF, sizeof(ff));
    size_t done = 0, lastReported = 0;
    while (pos < target) {
        vTaskDelay(pdMS_TO_TICKS(2));
        const size_t chunk = min(sizeof(ff), target - pos);
        size_t written = file.write(ff, chunk);
        if (written != chunk) {
            file.flush();
            vTaskDelay(pdMS_TO_TICKS(20));
            written = file.write(ff, chunk);
        }
        if (written != chunk) {
            launcherConsolePrintf(
                "Merge: SD write failed while padding to 0x%06X (pos 0x%06X)\n",
                (unsigned)target,
                (unsigned)pos
            );
            return false;
        }
        pos += chunk;
        done += chunk;
        if (done - lastReported >= padProgressStep) {
            lastReported = done;
            file.flush();
            if (report) progressHandler(done, total);
            wakeUpScreen();
        }
    }
    if (report) file.flush();
    return true;
}

static String buildSourceUrl(const String &fid, const String &sourceUrl, bool useProxy) {
    String url = sourceUrl;
    if (!url.startsWith("http")) url = M5_SERVER_PATH + url;
    if (useProxy && !fid.isEmpty()) {
        url = String("https://api.launcherhub.net/download?fid=") + fid + "&file=" + url;
    }
    return url;
}

// Downloads a single source URL into `file` at absolute flash `offset`, padding
// the preceding gap with 0xFF. Only the firmware/app source is routed through the
// LauncherHub proxy (so the backend can count the download); bootloader, partitions
// and data are fetched directly from their source URLs. When captureBuf is set, the
// window [captureStart, captureStart+captureLen) of the merged image is snapshotted.
static bool mergeSourceIntoFile(
    File &file, size_t &pos, size_t offset, const String &fid, const String &sourceUrl, bool useProxy,
    uint8_t *captureBuf = nullptr, size_t captureStart = 0, size_t captureLen = 0
) {
    if (sourceUrl.isEmpty()) return false;
    if (!padMergedFile(file, pos, offset)) return false;
    String activeUrl = buildSourceUrl(fid, sourceUrl, useProxy);

    for (uint8_t attempt = 0; attempt < 2; ++attempt) {
        LauncherHttpResponse resp;
        MergedDownloadContext ctx = {&file, &pos, 0, 0, 0, &resp, captureBuf, captureStart, captureLen};
        bool ok = launcherHttpGetStream(
            activeUrl.c_str(), mergedDownloadCb, &ctx, &resp, "HWID", launcherNetworkMac().c_str()
        );
        file.flush();

        if (ok && resp.status == 200) {
            if (resp.content_length > 0 && ctx.sourceWritten != (size_t)resp.content_length) return false;
            return true;
        }

        // Nothing was written for this source yet (a redirect that failed to
        // connect never reaches the data callback), so pos/file are untouched and
        // it's safe to retry in place after falling back to /proxy. A genuine
        // mid-stream drop (some bytes already written) is not retried here, to
        // avoid writing this source's bytes twice.
        const bool unfollowedRedirect = resp.status >= 300 && resp.status < 400;
        if (attempt == 0 && ctx.sourceWritten == 0 && unfollowedRedirect &&
            activeUrl.indexOf("/download?") >= 0) {
            activeUrl.replace("/download?", "/proxy?");
            launcherConsolePrintf("Redirect not followed, falling back to /proxy for source download\n");
            continue;
        }
        return false;
    }
    return false;
}

// Scans a raw partition table blob and returns the flash offset of the first data
// partition (type byte == 0x01), or 0 if none is found. Used to locate where the
// separate data image must go inside a factory (merged) firmware.
static uint32_t firstDataPartitionOffsetFromTable(const uint8_t *table, size_t len) {
    for (size_t i = 0; i + LAUNCHER_PARTITION_ENTRY_SIZE <= len; i += LAUNCHER_PARTITION_ENTRY_SIZE) {
        const uint8_t *e = table + i;
        if (e[0] != 0xAA || e[1] != 0x50) break;  // reached end / padding
        if (e[0x02] == 0x01 && e[0x03] > 0x079) { // type == data, subtype FAT, SPIFFS or LittleFS
            return (uint32_t)e[0x04] | ((uint32_t)e[0x05] << 8) | ((uint32_t)e[0x06] << 16) |
                   ((uint32_t)e[0x07] << 24);
        }
    }
    return 0;
}

/***************************************************************************************
** Function name: downloadSplitFirmware
** Description:   Assembles a multi-source firmware into a single merged .bin on the SD
**               card, so updateFromSD can flash it like a normal image. Handles two
**               layouts:
**                 - split : separate bootloader + partitions + app [+ data], each
**                           placed at its manifest flash offset.
**                 - merged: firmware is a full factory image flashed at 0x0; a separate
**                           data image is appended at the offset declared inside the
**                           factory image's embedded partition table (0x8000).
***************************************************************************************/
static bool __attribute__((noinline)) downloadSplitFirmware(
    const String &fid, JsonObject install, const String &filePath, const String &folder,
    const String &version, bool autoAdvance
) {
    JsonObject sources = install["sources"].as<JsonObject>();
    String blUrl = jsonOptString(sources["bootloader"]);
    String partUrl = jsonOptString(sources["partitions"]);
    String fwUrl = jsonOptString(sources["firmware"]);
    String dataUrl = jsonOptString(sources["data"]);

    // A merged/factory firmware ships bootloader+partitions+app inside a single image
    // and has no separate bootloader/partitions sources.
    const bool mergedFirmware = blUrl.isEmpty() && partUrl.isEmpty();
    bool hasData = !dataUrl.isEmpty();

    // App flash offset: prefer install.app.flash_offset, then the app/ota partition
    // entry, finally the conventional 0x10000. Data offset comes from the manifest when
    // present; for merged images it is discovered from the embedded partition table.
    uint32_t appOffset = install["app"]["flash_offset"] | 0;
    uint32_t dataOffset = 0;
    for (JsonObject part : install["partitions"].as<JsonArray>()) {
        String type = part["type"].as<String>();
        String subtype = part["subtype"].as<String>();
        if (type == "app" && subtype == "ota" && appOffset == 0) {
            appOffset = part["flash_offset"] | 0;
        } else if (type == "data" && dataOffset == 0) {
            dataOffset = part["flash_offset"] | 0;
        }
    }
    if (appOffset == 0) appOffset = 0x10000;

    const uint32_t blOffset = launcherBootloaderFlashOffset();
    const uint32_t partOffset = LAUNCHER_PARTITION_TABLE_OFFSET; // 0x8000

    File file = SDM.open(filePath, FILE_WRITE);
    if (!file) {
        displayError(UI_TEXT("Fail creating file.", "Ошибка создания файла"));
        return false;
    }

    size_t pos = 0;
    bool ok = true;
    pauseInputHandlerTask();
    if (mergedFirmware) {
        // Factory image goes to 0x0. Snapshot the embedded partition table (0x8000) as
        // it streams by so we can locate the data partition afterwards.
        uint8_t ptable[LAUNCHER_PARTITION_TABLE_SIZE];
        memset(ptable, 0xFF, sizeof(ptable));
        displayRedStripe(UI_TEXT("Firmware..", "Прошивка..."));
        ok = mergeSourceIntoFile(
            file, pos, 0x0, fid, fwUrl, true, hasData ? ptable : nullptr, partOffset, sizeof(ptable)
        );
        if (ok && hasData) {
            if (dataOffset == 0) dataOffset = firstDataPartitionOffsetFromTable(ptable, sizeof(ptable));
            if (dataOffset == 0 || dataOffset < pos) {
                launcherConsolePrintf(
                    "Merge: could not resolve data partition offset (0x%06X)\n", (unsigned)dataOffset
                );
                ok = false;
            } else {
                displayRedStripe(UI_TEXT("Data..", "Данные..."));
                ok = mergeSourceIntoFile(file, pos, dataOffset, fid, dataUrl, false);
            }
        }
    } else {
        // Split image: place each component at its own flash offset.
        if (ok && !blUrl.isEmpty()) {
            displayRedStripe(UI_TEXT("Bootloader..", "Загрузчик..."));
            ok = mergeSourceIntoFile(file, pos, blOffset, fid, blUrl, false);
        }
        if (ok && !partUrl.isEmpty()) {
            displayRedStripe(UI_TEXT("Partitions..", "Разделы..."));
            ok = mergeSourceIntoFile(file, pos, partOffset, fid, partUrl, false);
        }
        if (ok) {
            displayRedStripe(UI_TEXT("Firmware..", "Прошивка..."));
            ok = mergeSourceIntoFile(file, pos, appOffset, fid, fwUrl, true);
        }
        if (ok && hasData) {
            if (dataOffset == 0) {
                launcherConsolePrintln("Merge: split firmware missing data flash offset");
                ok = false;
            } else {
                displayRedStripe(UI_TEXT("Data..", "Данные..."));
                ok = mergeSourceIntoFile(file, pos, dataOffset, fid, dataUrl, false);
            }
        }
    }
    file.flush();
    file.close();
    resumeInputHandlerTask();
    return reportDownloadOutcome(
        ok, filePath, folder, fid, version, autoAdvance, "Merged firmware assembled.."
    );
}

void downloadFirmware(
    const String &fid, String file_url, String fileName, String folder, const String &version,
    bool autoAdvance
) {
    displayRedStripe(UI_TEXT("Preparing..", "Подготовка..."));
    RAM_LOG("downloadFirmware-start");
    String fileAddr = buildSourceUrl(fid, file_url, true);
    int tries = 0;
    fileName = replaceChars(fileName);
    prog_handler = 2;
    if (!setupSdCard()) {
        displayError(UI_TEXT("SDCard Not Found", "Нет SD-карты"));
        return;
    }
    if (!folder.endsWith("/")) folder = folder + "/";
    if (!folder.startsWith("/")) folder = "/" + folder;
    String folder_name = folder.substring(0, folder.length() - 1);
    if (folder_name.length() > 2) {
        if (!SDM.exists(folder_name)) {
            if (!SDM.mkdir(folder_name)) {
                launcherConsolePrintf("Download: Couldn't create folder '%s'\n", folder_name.c_str());
                displayError("Can't create: '" + folder_name + "'");
                return;
            }
        }
    }
    String filePath = folder + fileName + ".bin";

    // Some firmwares need assembling before they can be flashed from SD:
    //   - split : separate bootloader + partitions + app [+ data] sources.
    //   - merged: a factory image plus a separate data (filesystem) image.
    // In both cases build one merged .bin; otherwise fall through to a plain download.
    if (!fid.isEmpty() && !version.isEmpty()) {
        JsonDocument detail(launcherJsonAllocator());
        String infoUrl =
            "https://api.launcherhub.net/firmwares?fid=" + fid + "&version=" + encodeQueryValue(version);
        if (getInfo(infoUrl, detail)) {
            JsonObject install = detail["version"]["install"].as<JsonObject>();
            JsonObject sources = install["sources"].as<JsonObject>();

            bool hasBootAndParts = !jsonOptString(sources["bootloader"]).isEmpty() &&
                                   !jsonOptString(sources["partitions"]).isEmpty();
            bool hasSeparateData = !jsonOptString(sources["data"]).isEmpty();
            if (!sources.isNull() && (hasBootAndParts || hasSeparateData)) {
                downloadSplitFirmware(fid, install, filePath, folder, version, autoAdvance);
                wakeUpScreen();
                return;
            }
        }
    }

    File file;
retry:
    file = SDM.open(filePath, FILE_WRITE);
    if (!file) {
        launcherConsolePrintf("Download: Couldn't create file %s", filePath.c_str());
        displayError(UI_TEXT("Fail creating file.", "Ошибка создания файла"));
        return;
    }
    LauncherHttpResponse response;
    prog_handler = 2;
    pauseInputHandlerTask();
    RAM_LOG("downloadFirmware-before-httpGetStream");
    FileDownloadContext download = {&file, 0, 0, 0, &response};
    String hwid = launcherNetworkMac().c_str();
    bool ok =
        launcherHttpGetStream(fileAddr.c_str(), fileDownloadCb, &download, &response, "HWID", hwid.c_str());
    launcherConsolePrintf(
        "downloadFirmware: ok=%d status=%d transport_error=%d content_length=%lld downloaded=%u\n",
        (int)ok,
        response.status,
        response.transport_error,
        (long long)response.content_length,
        (unsigned)download.downloaded
    );
    file.flush();
    file.close();
    resumeInputHandlerTask();

    vTaskDelay(pdTICKS_TO_MS(50));
    file = SDM.open(filePath, FILE_READ);
    size_t sdSize = file ? file.size() : 0;
    if (file) file.close();
    if ((!ok || sdSize <= bufSize) && tries < 1) {
        tries++;
        SDM.remove(filePath);
        // A redirect the device can't follow is api.launcherhub.net's answer, not a
        // hiccup on the CDN side; use the single retry we already have to fall back
        // to /proxy instead of just repeating the doomed request.
        if (response.status >= 300 && response.status < 400 && fileAddr.indexOf("/download?") >= 0) {
            fileAddr.replace("/download?", "/proxy?");
            launcherConsolePrintf("Redirect not followed, falling back to /proxy for SD download\n");
        }
        goto retry;
    }
    ok = ok && !(response.content_length > 0 && sdSize != (size_t)response.content_length);
    reportDownloadOutcome(ok, filePath, folder, fid, version, autoAdvance, "File successfully downloaded..");
    wakeUpScreen();
}
/***************************************************************************************
** Function name: installExtFirmware
** Description:   installs External Firmware using OTA grabbing file information from url
***************************************************************************************/
bool installExtFirmware(const String &url) {
    size_t file_size;
    bool nb = 1;
    std::vector<LauncherInstallDataPartition> dataPartitions;
    uint8_t bytes[32];
    uint8_t buff[bufSize]; // on-demand range/parse buffer (was a resident global, see docs/milestone_2.md)
    if (!url.startsWith("http")) {
        displayError(UI_TEXT("Invalid link", "Неверная ссылка"));
        return false;
    }
    displayRedStripe(UI_TEXT("Getting file info", "Сведения о файле"));
    LauncherHttpResponse response;
    RangeBufferContext range = {buff, bufSize, 0};
    if (!launcherHttpGetRange(url.c_str(), 32768, 416, rangeBufferCb, &range, &response) ||
        response.status != 206) {
        displayError(UI_TEXT("File not found", "Файл не найден"));
        return false;
    }
    if (!parseContentRangeTotal(response.content_range, file_size)) return false;

    size_t PartitionSize = 0;
    size_t PartitionOffset = 0x10000;
    if (buff[0] == 0xAA) {
        nb = 0;
        for (int i = 0x0; i <= 0x1A0; i += 0x20) {
            memcpy(bytes, &buff[i], 32);

            if (bytes[3] == 0x00 || (bytes[3] >= 0x10 && bytes[3] <= 0x1F)) {
                if (bytes[0x0A] > 0 && PartitionSize == 0) {
                    PartitionSize = (bytes[0x0A] << 16) | (bytes[0x0B] << 8) | bytes[0x0C];
                    PartitionOffset = (bytes[0x06] << 16) | (bytes[0x07] << 8) | bytes[0x08];
                }
            }
            if (bytes[3] == 0x81) {
                char labelBuf[17] = {0};
                memcpy(labelBuf, bytes + 12, 16);
                if (labelBuf[0] == '\0') continue;
                LauncherInstallDataPartition dp;
                dp.subtype = 0x81;
                dp.label = String(labelBuf);
                dp.sourceOffset = (bytes[0x06] << 16) | (bytes[0x07] << 8) | bytes[0x08];
                bytes[0x0C] = 0;
                uint32_t declaredSize = (bytes[0x0A] << 16) | (bytes[0x0B] << 8) | bytes[0x0C];
                LauncherPartitionPayloadPlan payload =
                    launcherPartitionFatPayloadPlan(dp.label.c_str(), declaredSize, declaredSize);
                dp.partitionSize = payload.partitionSize;
                dp.copySize = payload.copySize;
                dataPartitions.push_back(dp);
            }
            if (bytes[3] == 0x82 || bytes[3] == 0x83) {
                char labelBuf[17] = {0};
                memcpy(labelBuf, bytes + 12, 16);
                if (labelBuf[0] == '\0') continue;
                LauncherInstallDataPartition dp;
                dp.subtype = bytes[3];
                dp.label = String(labelBuf);
                dp.sourceOffset = (bytes[0x06] << 16) | (bytes[0x07] << 8) | bytes[0x08];
                bytes[0x0C] = 0;
                dp.partitionSize = (bytes[0x0A] << 16) | (bytes[0x0B] << 8) | bytes[0x0C];
                dp.copySize = dp.partitionSize;
                dataPartitions.push_back(dp);
            }
        }
        if (file_size < PartitionOffset + PartitionSize) PartitionSize = file_size - PartitionOffset;
        for (auto &dp : dataPartitions) {
            if (dp.subtype != 0x81 && file_size < dp.sourceOffset + dp.copySize)
                dp.copySize = file_size - dp.sourceOffset;
        }
    }
    installFirmware("", url, PartitionSize, PartitionOffset, nb, dataPartitions, "External OTA");
    return true;
}

/***************************************************************************************
** Function name: installFirmware
** Description:   installs Firmware using OTA
***************************************************************************************/
void installFirmware(
    String fid, String file, uint32_t app_size, uint32_t app_offset, bool nb,
    std::vector<LauncherInstallDataPartition> &dataPartitions, String installedName
) {
    String fileAddr = buildSourceUrl(fid, file, true);
    if (!file.startsWith("http")) file = M5_SERVER_PATH + file;
    if (fid == "") fileAddr = file;

    {
        auto spiffsIt = std::find_if(
            dataPartitions.begin(), dataPartitions.end(), [](const LauncherInstallDataPartition &d) {
                return d.subtype != 0x81 && d.label == "spiffs";
            }
        );
        if (spiffsIt != dataPartitions.end()) {
            if (!askSpiffs) {
                spiffsIt->copySize = 0;
            } else if (spiffsIt->copySize > 0) {
                bool copySpiffs = true;
                options = {
                    {UI_TEXT("SPIFFS No", "Без SPIFFS"),  [&]() { copySpiffs = false; }},
                    {UI_TEXT("SPIFFS Yes", "С SPIFFS"), [&]() { copySpiffs = true; } },
                };
                loopOptions(options);
                if (!copySpiffs) spiffsIt->copySize = 0;
            }
        }
    }

    tft->fillRect(7, 40, tftWidth - 14, 88, BGCOLOR); // Erase the information below the firmware name
    displayRedStripe(UI_TEXT("Connecting FW", "Подключение"));

    if (!installFirmwareDynamic(
            fileAddr, file, app_size, app_size, app_offset, nb, dataPartitions, installedName
        )) {
        launcherDelayMs(2500);
    }
}

/***************************************************************************************
** Function name: installFAT_OTA
** Description:   install FAT partition OverTheAir
***************************************************************************************/
bool installFAT_OTA(String file, uint32_t offset, uint32_t size, const char *label) {
    prog_handler = 1; // review

    tft->fillRect(7, 40, tftWidth - 14, 88, BGCOLOR); // Erase the information below the firmware name
    displayRedStripe(UI_TEXT("Connecting FAT", "Подключение FAT"));

    const esp_partition_t *partition =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    if (!partition) {
        displayError(UI_TEXT("Partition not found", "Раздел не найден"));
        return false;
    }

    RawHttpUpdateContext fatUpdate = {
        partition->address, partition->size, offset, size, 0, false, false, nullptr, 0
    };
    rawHttpUpdatePrepare(fatUpdate);
    displayRedStripe(UI_TEXT("Installing FAT", "Установка FAT"));
    pauseInputHandlerTask();
    launcherHttpGetStream(file.c_str(), launcherRawUpdateHttpCb, &fatUpdate);
    bool ok = rawHttpUpdateFinish(fatUpdate);
    resumeInputHandlerTask();
    if (ok) {
        String patchError;
        if (!launcherPatchReducedLittlefsSuperblocks(partition->address, partition->size, &patchError)) {
            launcherConsolePrintf(
                "LittleFS patch failed after FAT OTA label=%s: %s\n", label, patchError.c_str()
            );
            ok = false;
        }
    }
    vTaskDelay(pdTICKS_TO_MS(500));
    return ok;
}

#endif
