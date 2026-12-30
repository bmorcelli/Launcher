#pragma once
#include <globals.h>

// Opt-in per board (-DENABLE_OTG_READER=1): the USB port has to supply 5V to the drive.
#if defined(ENABLE_OTG_READER)
#include <FS.h>

// FAT32 flash drive on the USB host port. The host only runs between usbDriveBegin() and
// usbDriveEnd(); on chips where it shares the PHY with the console, Serial is off meanwhile.
extern fs::FS &usbDrive;

// Asks for a drive, waits for it (Esc cancels) and mounts it. Shows its own errors.
bool usbDriveBegin();
void usbDriveEnd();

// Boards that have to switch on the 5V of the USB port implement this in interface.cpp.
void usbHostPower(bool on);
#endif
