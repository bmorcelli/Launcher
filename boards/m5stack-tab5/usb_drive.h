#pragma once

#include <FS.h>

// FAT32 flash drive on the Tab5's USB-A port (ESP32-P4 high-speed OTG controller).
// USB-C runs on the separate full-speed controller, so the console is not affected.
extern fs::FS &usbDrive;
extern volatile bool usbDriveMounted;

// Starts the USB host. Drives are then mounted/unmounted in the background as they come and go.
bool usbDriveBegin();
