#ifndef _PERIPH_CTRL_SHIM_H_
#define _PERIPH_CTRL_SHIM_H_

// Shimmed implementation for periph_ctrl.h which was removed in ESP-IDF v5.3+
// This provides compatibility for libraries like EPD_Painter that use removed headers

#include <sdkconfig.h>

#if defined(ESP_ARDUINO_VERSION) && (ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0))
// For ESP-IDF v5.3+, periph_ctrl is no longer needed; the driver/periph_ctrl API is removed
// and functionality moved to other modules
#else
// For older versions, include the actual header if available
#include "esp_private/periph_ctrl.h"
#endif

#endif // _PERIPH_CTRL_SHIM_H_
