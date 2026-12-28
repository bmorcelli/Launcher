#ifndef LAUNCHER_HAL_TOUCH_GESTURE_H
#define LAUNCHER_HAL_TOUCH_GESTURE_H

#include <stdint.h>

#if defined(LAUNCHER_ROUND_DISPLAY) && defined(HAS_TOUCH)
// Round panels have no corner [ESC] and no footer strip, so a touch is read as
// a gesture instead of a press-on-contact. Feed it every poll with the raw
// state (down + point, already rotated to screen coordinates):
//   - tap (released without moving): published to touchPoint on release
//   - swipe left/up = NextPress, right/down = PrevPress, one step per ~2 rows
//     of travel, emitted one per poll so every screen sees plain key presses
//   - swipe right that starts at the left edge: EscPress (back, as on watches)
//   - hold still ~450 ms: published as a tap while the finger is still down,
//     and kept asserted while LongPress is set (long press on SD folders)
// A contact that wakes the screen is swallowed whole.
void hal_touch_gesture(bool down, int16_t x, int16_t y);
#endif

#if defined(HAS_TOUCH)
// Rectangular panels: one event per tap, repeated only while LongPress is set,
// and the live finger position while a slider holds a TouchDragScope. Feed it
// every poll with the raw state, in screen coordinates.
void hal_touch_tap_or_drag(bool down, int16_t x, int16_t y);

// Sliders want the finger itself, not swipe steps: while set, every poll with
// the finger down publishes its current point to touchPoint, and lifting it
// raises nothing. Hold it for the slider's lifetime with TouchDragScope.
extern volatile bool touchDragMode;
struct TouchDragScope {
    TouchDragScope() { touchDragMode = true; }
    ~TouchDragScope() { touchDragMode = false; }
};
#endif

#endif
