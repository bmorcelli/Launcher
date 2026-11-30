#include "install_shared.h"
#include "app_registry.h"
#include "backup_manager.h"
#include "ble_bonds.h"
#include <globals.h>

const char *launcherInstallDefaultDataLabel(uint8_t subtype) { return subtype == 0x81 ? "vfs" : "spiffs"; }

String launcherInstallAppDisplayName(const String &sourceName, const String &fallbackName) {
    if (!fallbackName.isEmpty()) return fallbackName;
    return launcherAppNameFromFile(sourceName);
}

String launcherInstallNextAppLabel(
    const LauncherPartitionTable &table, const String &sourceName, const String &preferredName,
    const char *emptyFallback
) {
    String labelSource = launcherInstallAppDisplayName(sourceName, preferredName);
    if (labelSource.isEmpty() && emptyFallback != nullptr) labelSource = emptyFallback;
    return launcherPartitionNextAppLabel(table, labelSource);
}

void launcherSaveInstalledAppMetadata(
    const LauncherPartitionTable &table, const LauncherPartitionEntry &appEntry, const String &sourceName,
    const String &preferredName, const std::vector<String> &fatLabels, const String &spiffsLabel
) {
    if (appEntry.offset == 0) {
        lastInstalledApp = launcherInstallAppDisplayName(sourceName, preferredName);
        if (lastInstalledApp.isEmpty()) lastInstalledApp = "WebUI File";
        return;
    }

    String installedLabel = String(appEntry.label);
    launcherPruneAppRegistry(table);
    // Installing an app also sets it to boot, so it inherits the live NimBLE bond
    // store the same way a menu launch does -- and a record left by another firmware
    // bootloops it. Hand it a store holding only its own records.
    launcherBleBondsSwitchTo(installedLabel.c_str());

    LauncherAppMetadata metadata;
    metadata.name = launcherInstallAppDisplayName(sourceName, preferredName);
    if (metadata.name.isEmpty()) metadata.name = installedLabel;
    metadata.label = installedLabel;
    metadata.fatLabels = fatLabels;
    metadata.spiffsLabel = spiffsLabel;
    metadata.appNum = generateAppNum(sourceName);
    int slash = sourceName.lastIndexOf('/');
    int backslash = sourceName.lastIndexOf('\\');
    metadata.sourceFile = sourceName.substring((slash > backslash ? slash : backslash) + 1);
    launcherSaveAppMetadata(metadata);
    lastInstalledApp = metadata.name;
}

BackupInstallInfo launcherInstallPreviousBackup(const String &sourceName, const String &oldAppNum) {
    BackupInstallInfo prev = loadInstalledFromConfig(generateAppNum(sourceName));
    if (prev.appNum.isEmpty() && !oldAppNum.isEmpty()) prev = loadInstalledFromConfig(oldAppNum);
    return prev;
}

void launcherRegisterInstalledBackup(
    const String &sourceName, const String &appName, const String &oldAppNum,
    const std::vector<LauncherInstallDataPartition> &dataPartitions
) {
    const String appNum = generateAppNum(sourceName);
    // Backups of the replaced app now belong to this source: re-key them (paths move with the folder).
    migrateInstalledAppNum(oldAppNum, appNum, sourceName, appName);
    BackupInstallInfo prev = launcherInstallPreviousBackup(sourceName, oldAppNum);

    BackupInstallInfo info;
    info.appNum = appNum;
    info.sdFilepath = sourceName;
    info.appName = appName;
    for (const auto &dp : dataPartitions) {
        if (!dp.hasEntry) continue;
        BackupPartitionInfo part;
        part.label = dp.label;
        part.type = dp.subtype == 0x81 ? "FAT" : dp.subtype == 0x83 ? "LittleFS" : "SPIFFS";
        for (const auto &bp : prev.partitions) {
            if (bp.label == part.label && !bp.lastBackupPath.isEmpty()) {
                part.lastBackupPath = bp.lastBackupPath;
                break;
            }
        }
        info.partitions.push_back(part);
    }
    saveInstalledToConfig(info);
}
