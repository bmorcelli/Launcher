#include "touch_gesture.h"

#if defined(HAS_TOUCH)
#include "powerSave.h"
#include "touch.h"
#include <globals.h>

volatile bool touchDragMode = false;

void hal_touch_tap_or_drag(bool down, int16_t x, int16_t y) {
    static bool active = false;
    static bool swallow = false; // the rest of this contact is ignored
    static bool drag = false;    // contact began in touchDragMode: it stays a drag

    const bool first = down && !active;
    active = down;
    if (first) {
        swallow = false;
        drag = touchDragMode;
    }
    if (!down || swallow) return;
    // A slider contact must not become a tap on the screen behind it.
    if (drag && !touchDragMode) {
        swallow = true;
        return;
    }
    if (!first && !drag && !LongPress) return;

    LTouchPoint point;
    point.x = x;
    point.y = y;
    if (first || !drag) {
        // Swallow the contact that woke the screen, and don't let a footer key repeat on sliders.
        swallow = !hal_touch_apply(point) || (drag && y >= tftHeight);
        return;
    }
    // A moving drag skips the footer and [ESC] zones: sliding over them is not a press.
    wakeUpScreen();
    touchPoint.x = x;
    touchPoint.y = y;
    touchPoint.pressed = true;
    AnyKeyPress = true;
}
#endif

#if defined(LAUNCHER_ROUND_DISPLAY) && defined(HAS_TOUCH)
#include "idf/launcher_platform.h"

void hal_touch_gesture(bool down, int16_t x, int16_t y) {
    static bool active = false;  // finger down on a gesture we own
    static bool swallow = false; // this contact woke the screen
    static bool held = false;    // long press already published
    static bool drag = false;    // contact began in touchDragMode: it stays a drag
    static int16_t x0 = 0, y0 = 0, lx = 0, ly = 0;
    static uint32_t t0 = 0;
    static int8_t steps = 0; // swipe steps left to deliver: >0 Next, <0 Prev
    static uint32_t stepAt = 0;

    const int16_t slop = tftWidth / 16 > 12 ? tftWidth / 16 : 12;
    const uint32_t now = launcherMillis();

    // The input task polls again right away once a screen reads the press, but
    // only after its 75 ms timeout when nobody did (busy redrawing): re-send then.
    if (steps) {
        if (now - stepAt < 70) steps += steps > 0 ? -1 : 1;
        if (steps) {
            if (steps > 0) NextPress = true;
            else PrevPress = true;
            AnyKeyPress = true;
            stepAt = now;
        }
    }

    if (down) {
        if (!active) {
            active = true;
            held = false;
            swallow = wakeUpScreen();
            x0 = lx = x;
            y0 = ly = y;
            t0 = now;
            drag = touchDragMode;
            if (drag && !swallow) {
                touchPoint.x = x;
                touchPoint.y = y;
                touchPoint.pressed = true;
                AnyKeyPress = true;
            }
            return;
        }
        if (swallow) return;
        if (drag) {
            // Only movement is news; once the slider screen is gone, nothing.
            const bool moved = x != lx || y != ly;
            lx = x;
            ly = y;
            if (touchDragMode && moved) {
                touchPoint.x = x;
                touchPoint.y = y;
                touchPoint.pressed = true;
                AnyKeyPress = true;
            }
            return;
        }
        lx = x;
        ly = y;
        if (!held) {
            const int dx = lx - x0, dy = ly - y0;
            if (dx * dx + dy * dy >= slop * slop || now - t0 < 450) return;
            held = true;
        } else if (!LongPress) {
            return; // published once; only a held-selection reader wants it again
        }
        touchPoint.x = x0;
        touchPoint.y = y0;
        touchPoint.pressed = true;
        AnyKeyPress = true;
        return;
    }

    if (!active) return;
    active = false;
    if (swallow || held || drag) return;

    const int dx = lx - x0, dy = ly - y0;
    const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (adx < slop && ady < slop) {
        touchPoint.x = x0;
        touchPoint.y = y0;
        touchPoint.pressed = true;
        AnyKeyPress = true;
        return;
    }
    if (adx > ady && dx > 0 && x0 < tftWidth / 5) {
        EscPress = true;
        AnyKeyPress = true;
        return;
    }
    const int dist = adx > ady ? adx : ady;
    int n = dist / (2 * LH * _fm);
    if (n < 1) n = 1;
    if (n > 8) n = 8;
    // left/up moves forward, right/down back; the first step goes out now.
    const bool fwd = adx > ady ? dx < 0 : dy < 0;
    if (fwd) NextPress = true;
    else PrevPress = true;
    AnyKeyPress = true;
    steps = fwd ? n : -n;
    stepAt = now;
}
#endif
