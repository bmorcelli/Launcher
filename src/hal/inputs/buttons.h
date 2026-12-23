#ifndef LAUNCHER_HAL_INPUTS_BUTTONS_H
#define LAUNCHER_HAL_INPUTS_BUTTONS_H

#include "../device.h"

void hal_buttons_init(const DeviceButtons &cfg, uint8_t count);

void hal_buttons_poll_1(const DeviceButtons &cfg);

void hal_buttons_init_2(const DeviceButtons &cfg, uint16_t long_press_ms = 600, bool btn2ActiveHigh = false);

void hal_buttons_poll_2();

void hal_buttons_poll_3(const DeviceButtons &cfg);

void hal_buttons_poll_5(const DeviceButtons &cfg);

void hal_buttons_poll_6(const DeviceButtons &cfg, bool esc_on_combo_too = false);

// hal_buttons_poll_6()'s press handling for buttons already read some other
// way (e.g. through an I2C IO expander): same 200ms repeat gate, wake-up
// swallow and Esc-wins rule.
void hal_buttons_apply_6(bool prev, bool next, bool up, bool down, bool sel, bool esc);

#endif
