#ifndef LAUNCHER_APP_REGISTRY_H
#define LAUNCHER_APP_REGISTRY_H

#include "partition_table_model.h"
#include <Arduino.h>
#include <vector>

struct LauncherAppMetadata {
    String name;
    String label;
    std::vector<String> fatLabels;
    String spiffsLabel;
    String appNum;     // CRC32 8-char hash of SD filepath (e.g. "a1b2c3d4")
    String sourceFile; // file name it was installed from (NVS "p_<label>"), not user-editable
};

std::vector<LauncherAppMetadata> launcherLoadAppRegistry();
std::vector<LauncherAppMetadata> launcherListInstalledApps();
bool launcherSaveAppMetadata(const LauncherAppMetadata &app);
bool launcherRemoveAppMetadata(const char *label);
bool launcherPruneAppRegistry(const LauncherPartitionTable &table);
std::vector<String> launcherAppFatLabelsForLabel(const char *label);
String launcherAppSpiffsLabelForLabel(const char *label);
void launcherShowAppLauncher();
void launcherShowAppActions(const char *label);
String launcherAppDisplayNameForLabel(const char *label);
String launcherAppNumForLabel(const char *label);
String launcherSelectedBootAppName();
bool launcherBootCurrentApp();
bool launcherBootInstalledAppOrShowMenu();
bool launcherBootAppByLabel(const char *label);
bool launcherDeleteAppByLabel(const char *label);
bool launcherRenameAppByLabel(const char *label);
String launcherAppNameFromFile(const String &source);
// Version-free stem of a firmware file name ("MyFirmwareName_v1.2.bin" -> "myfirmwarename"), used to tell
// a new release of an installed app from another firmware with a similar name.
String launcherAppSourceStem(const String &fileName);
// Label of the replaceable installed app whose source file (or name, for apps registered
// before the source file was stored) has the same stem as `sourceFile`; "" if none.
String launcherFindAppLabelForSource(const String &sourceFile);
bool launcherClearAppRegistry();

#endif
