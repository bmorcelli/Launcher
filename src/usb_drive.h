#pragma once
#include <globals.h>

#if defined(SOC_USB_OTG_SUPPORTED) && !defined(DISABLE_MASS_STORAGE)
#include <FS.h>

// FAT32 flash drive on the USB host port. The host only runs between usbDriveBegin() and
// usbDriveEnd(); on chips where it shares the PHY with the console, Serial is off meanwhile.
extern fs::FS &usbDrive;

// Asks for a drive, waits for it (Esc cancels) and mounts it. Shows its own errors.
bool usbDriveBegin();
void usbDriveEnd();
#endif
