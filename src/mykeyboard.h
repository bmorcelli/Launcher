#ifndef __KEYBOARD_H
#define __KEYBOARD_H
#include <WString.h>
#include <globals.h>

String keyboard(String mytext, int maxSize = 76, const String &msg = "Type your message:");

keyStroke _getKeyPress(); // return the key pressed to use as shortcut or input in keyboard environment
                          // by using the flag HAS_KEYBOARD

void launcherInputLockInit();
void launcherInputLock();
void launcherInputUnlock();

bool launcherSelectHeld();
bool launcherKeyHeld(volatile bool &flag);

void __attribute__((weak)) powerOff();

void __attribute__((weak)) reboot();

void __attribute__((weak)) checkReboot();

// It is here to not create a new set of files just to use AXP192 library again
int __attribute__((weak)) getBattery();

// true while the battery is being charged; drives the bolt on the battery icon
bool __attribute__((weak)) isCharging();
#endif
