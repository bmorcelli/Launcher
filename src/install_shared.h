#ifndef LAUNCHER_INSTALL_SHARED_H
#define LAUNCHER_INSTALL_SHARED_H

#include "backup_manager.h"
#include "partition_install_layout.h"
#include "partition_table_model.h"
#include <vector>

const char *launcherInstallDefaultDataLabel(uint8_t subtype);

String launcherInstallAppDisplayName(const String &sourceName, const String &fallbackName = "");
String launcherInstallNextAppLabel(
    const LauncherPartitionTable &table, const String &sourceName, const String &preferredName = "",
    const char *emptyFallback = nullptr
);

void launcherSaveInstalledAppMetadata(
    const LauncherPartitionTable &table, const LauncherPartitionEntry &appEntry, const String &sourceName,
    const String &preferredName, const std::vector<String> &fatLabels, const String &spiffsLabel = ""
);

// backupData.json entry of a previous install of `sourceName`, or of the app an "Update"
// replaces (`oldAppNum`) when this source has none yet. Empty when neither exists.
BackupInstallInfo launcherInstallPreviousBackup(const String &sourceName, const String &oldAppNum);

// Registers the install in backupData.json under generateAppNum(sourceName) with its data
// partitions, carrying over their last backup paths. On an update, the replaced app's entry
// and backup folder are re-keyed to this source first. `sourceName` is the SD path, or
// "ota::/<file>" for OTA installs.
void launcherRegisterInstalledBackup(
    const String &sourceName, const String &appName, const String &oldAppNum,
    const std::vector<LauncherInstallDataPartition> &dataPartitions
);

#endif
