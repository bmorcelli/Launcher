#pragma once

#ifdef USB_HOST_DRIVE
#include <FS.h>

// FAT32 flash drive on a USB host port. Boards that define USB_HOST_DRIVE implement this.
extern fs::FS &usbDrive;
extern volatile bool usbDriveMounted;

// Starts the USB host. Drives are then mounted/unmounted in the background as they come and go.
bool usbDriveBegin();

// Hold the drive while its files are in use: if it is pulled out, reads fail but the filesystem
// is only torn down after the release. Returns false (and holds nothing) when no drive is mounted.
bool usbDriveAcquire();
void usbDriveRelease();
#endif
