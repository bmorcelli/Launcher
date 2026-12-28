#ifndef LAUNCHER_HAL_M5_SD_RAIL_H
#define LAUNCHER_HAL_M5_SD_RAIL_H

// M5Stack boards whose microSD 3V3 is switched by the M5IOE1 expander.
// Header-only: only the boards that include it link M5Unified for it.
#include "idf/launcher_platform.h"
#include <M5Unified.h>
#include <utility/M5IOE1_Class.hpp>

// Power-cycles the card, so the next firmware can start it in SPI or SD mode.
// Call it right before restarting: the SPI pins are left detached.
inline void hal_m5_sd_power_cycle(uint8_t ioePin) {
    const int pins[] = {SDCARD_CS, SDCARD_SCK, SDCARD_MOSI, SDCARD_MISO};
    auto &ioe = M5.getIOExpander(0);

    // Hold the bus low while the rail is off, or the card stays powered through it.
    for (int pin : pins) {
        gpio_reset_pin(static_cast<gpio_num_t>(pin));
        launcherGpioWrite(pin, 0);
        launcherGpioOutput(pin);
    }
    ioe.digitalWrite(ioePin, false);
    launcherDelayMs(100);
    for (int pin : pins) launcherGpioInput(pin);

    // The expander keeps its state across the restart: don't leave the rail off.
    for (int i = 0; i < 5 && !ioe.digitalWrite(ioePin, true); i++) launcherDelayMs(5);
    launcherDelayMs(20);
}

#endif
