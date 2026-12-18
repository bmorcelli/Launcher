// SPDX-FileCopyrightText: 2026 bmorcelli
//
// SPDX-License-Identifier: MIT
//
// Launcher UI on the desktop.
//
// Compiles the REAL src/main.cpp and src/display.cpp — real setup(), real
// loop(), real menu items, real actions (loopSD, ota_function,
// loopOptionsWebUi, settings_menu, ...) — against DisplayDrivers'
// USE_NATIVE_SDL backend, so the actual UI/navigation code can be driven in
// an SDL2 window instead of on a board. Everything ESP32/Arduino-only that
// those translation units need just to compile (SD, WiFi, NVS, FreeRTOS,
// ArduinoJson-adjacent types) is faked out by the headers in native/sources/,
// which sit ahead of the real src/include on the include path (see
// native/platformio.ini) so `#include "settings.h"` resolves to the real
// Launcher header while `#include <SD.h>` resolves to the fake.
//
// The one piece a board would normally supply (boards/<board>/interface.cpp)
// that this harness provides itself is InputHandler() — see below — which
// polls the SDL window's keyboard state instead of real GPIO/I2C.
//
// This does NOT run the real Launcher app end to end: WiFi, SD, BLE, NVS,
// and OTA are all stubbed (see src/stubs.cpp), not implemented. Screens that
// read real data from those (file lists, firmware search, ...) show nothing
// or fall through immediately. The menu, navigation, and every screen's
// *drawing* code is real.

#include <DisplayDrivers.h>
#include <lgfx/v1/platforms/sdl/Panel_sdl.hpp>

#include <Arduino.h>
#include <FFat.h>
#include <SD.h>
#include <SPIFFS.h>
#include <globals.h>

#include <cstdlib>
#include <vector>

// ---------------------------------------------------------------------------
// Fake filesystem/serial globals the shim headers declared extern. Real
// main.cpp defines everything else (FGCOLOR, tftWidth, KeyStroke, ...).
// ---------------------------------------------------------------------------
HardwareSerial Serial;
SDClass SD;
FFatFS FFat;
SPIFFSFS SPIFFS;

// The real thing, compiled as-is against the fakes above.
#include "../../src/display.cpp"
#include "../../src/main.cpp"

#if defined(LAUNCHER_ROUND_DISPLAY)
#include "../../src/display_round.cpp"
#if defined(HAS_TOUCH)
#include "../../src/hal/inputs/touch_gesture.cpp"
#endif
#endif

#include <atomic>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

// ---------------------------------------------------------------------------
// InputHandler() — what a board's interface.cpp normally provides. Arrow
// keys are a 5-button pad (mapped in by Panel_sdl itself, pins 36-39, active
// low); Enter is Sel, Esc is Esc. -DHAS_5_BUTTONS=1 (native/platformio.ini)
// is what makes real main.cpp's loop() compile in the branch that reads
// UpPress/DownPress for grid navigation. Without it (native-round, an
// encoder-style board) Up/Left are Prev and Down/Right are Next, like a knob.
//
// The mouse is the touchscreen: on LAUNCHER_ROUND_DISPLAY it goes through the
// same gesture reader the round boards use (tap on release, drag = swipe).
// ---------------------------------------------------------------------------
enum {
    GPIO_UP = 36,
    GPIO_RIGHT = 37,
    GPIO_DOWN = 38,
    GPIO_LEFT = 39,
    GPIO_SEL = 1,
    GPIO_ESC = 2,
};

// Script-injected input (see runScript below).
enum { K_SEL = 1, K_ESC = 2, K_PREV = 4, K_NEXT = 8, K_UP = 16, K_DOWN = 32 };
static std::atomic<int> g_keys{0};
static std::atomic<bool> g_fakeDown{false};
static std::atomic<int> g_fakeX{0}, g_fakeY{0};
static std::atomic<bool> g_applied{false};

static void mapKeys() {
    lgfx::Panel_sdl::addKeyCodeMapping(SDLK_RETURN, GPIO_SEL);
    lgfx::Panel_sdl::addKeyCodeMapping(SDLK_ESCAPE, GPIO_ESC);
}

static bool pressedEdge(uint8_t gpio, bool &wasDown) {
    bool down = !lgfx::gpio_in(gpio);
    bool edge = down && !wasDown;
    wasDown = down;
    return edge;
}

void InputHandler(void) {
    static bool upDown = false, downDown = false, leftDown = false, rightDown = false, selDown = false,
                escDown = false;
    const int k = g_keys.exchange(0);
    if (k) g_applied = true;
    PrevPress = pressedEdge(GPIO_LEFT, leftDown) || (k & K_PREV);
    NextPress = pressedEdge(GPIO_RIGHT, rightDown) || (k & K_NEXT);
    UpPress = pressedEdge(GPIO_UP, upDown) || (k & K_UP);
    DownPress = pressedEdge(GPIO_DOWN, downDown) || (k & K_DOWN);
    SelPress = pressedEdge(GPIO_SEL, selDown) || (k & K_SEL);
    EscPress = pressedEdge(GPIO_ESC, escDown) || (k & K_ESC);
#if !defined(HAS_5_BUTTONS)
    PrevPress = PrevPress || UpPress;
    NextPress = NextPress || DownPress;
    UpPress = DownPress = false;
#endif
    AnyKeyPress = PrevPress || NextPress || UpPress || DownPress || SelPress || EscPress;

#if defined(HAS_TOUCH)
    int32_t tx = 0, ty = 0;
    bool down = tft->native()->getTouch(&tx, &ty) > 0;
    if (g_fakeDown) {
        down = true;
        tx = g_fakeX;
        ty = g_fakeY;
    }
#if defined(LAUNCHER_ROUND_DISPLAY)
    hal_touch_gesture(down, tx, ty);
#else
    static bool wasDown = false;
    if (down && !wasDown) {
        touchPoint.x = tx;
        touchPoint.y = ty;
        touchPoint.pressed = true;
        AnyKeyPress = true;
    }
    wasDown = down;
#endif
#endif
}

// ---------------------------------------------------------------------------
// Scripted runs, for checking a layout without a person at the window:
//   NATIVE_SCRIPT=file  one command per line, '#' starts a comment
//     wait <ms>
//     key sel|esc|prev|next|up|down [count]
//     tap <x> <y>
//     hold <x> <y> <ms>
//     swipe <x0> <y0> <x1> <y1> [ms]
//     shot <file.png>     framebuffer as PNG (round panels: outside masked)
//     demo stripe|progress  draw that screen from the script (UI must be idle)
//     quit
// Run it with SDL_VIDEODRIVER=offscreen to keep it headless. NATIVE_SCREEN=keyboard
// opens the on-screen keyboard right after boot instead of the main menu.
// ---------------------------------------------------------------------------
static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static uint32_t crc32(const uint8_t *d, size_t n, uint32_t c = 0xFFFFFFFFu) {
    for (size_t i = 0; i < n; i++) {
        c ^= d[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return c;
}

static void putBE(std::string &s, uint32_t v) {
    for (int i = 3; i >= 0; i--) s += char((v >> (8 * i)) & 0xFF);
}

static void pngChunk(std::string &out, const char *type, const std::string &data) {
    putBE(out, data.size());
    std::string td = std::string(type, 4) + data;
    out += td;
    putBE(out, crc32((const uint8_t *)td.data(), td.size()) ^ 0xFFFFFFFFu);
}

// Uncompressed (stored-block) PNG: no zlib needed, a few hundred KB per shot.
static void writePng(const char *path, int w, int h, const std::vector<uint8_t> &rgb) {
    std::string raw;
    for (int y = 0; y < h; y++) {
        raw += char(0);
        raw.append((const char *)&rgb[y * w * 3], w * 3);
    }
    std::string z = "\x78\x01";
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    for (size_t i = 0; i < raw.size(); i += 65535) {
        size_t n = raw.size() - i < 65535 ? raw.size() - i : 65535;
        z += char(i + n == raw.size() ? 1 : 0);
        z += char(n & 0xFF);
        z += char(n >> 8);
        z += char(~n & 0xFF);
        z += char((~n >> 8) & 0xFF);
        z.append(raw, i, n);
    }
    putBE(z, (b << 16) | a);
    std::string ihdr;
    putBE(ihdr, w);
    putBE(ihdr, h);
    ihdr += std::string("\x08\x02\x00\x00\x00", 5);
    std::string out = "\x89PNG\r\n\x1a\n";
    pngChunk(out, "IHDR", ihdr);
    pngChunk(out, "IDAT", z);
    pngChunk(out, "IEND", "");
    std::ofstream(path, std::ios::binary) << out;
}

static void shot(const char *path) {
    const int w = tft->width(), h = tft->height();
    std::vector<lgfx::bgr888_t> px(w * h);
    tft->native()->readRect(0, 0, w, h, px.data());
    std::vector<uint8_t> rgb(w * h * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const lgfx::bgr888_t &p = px[y * w + x];
            uint8_t *o = &rgb[(y * w + x) * 3];
            o[0] = p.r;
            o[1] = p.g;
            o[2] = p.b;
#if defined(LAUNCHER_ROUND_DISPLAY)
            // What the round glass hides: shaded, so clipped drawing still shows up.
            const float dx = x + 0.5f - w / 2.0f, dy = y + 0.5f - h / 2.0f;
            if (dx * dx + dy * dy > (w / 2.0f) * (w / 2.0f)) {
                o[0] = 0x30 + o[0] / 4;
                o[1] = 0x30 + o[1] / 4;
                o[2] = 0x38 + o[2] / 4;
            }
#endif
        }
    }
    writePng(path, w, h, rgb);
    printf("[script] shot %s\n", path);
}

static void runScript(const char *file) {
    std::ifstream in(file);
    if (!in) {
        printf("[script] cannot open %s\n", file);
        return;
    }
    std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        std::istringstream ss(line);
        std::string cmd;
        if (!(ss >> cmd)) continue;
        if (cmd == "wait") {
            int ms = 0;
            ss >> ms;
            sleepMs(ms);
        } else if (cmd == "key") {
            std::string name;
            int count = 1;
            ss >> name >> count;
            int bit = name == "sel"    ? K_SEL
                      : name == "esc"  ? K_ESC
                      : name == "prev" ? K_PREV
                      : name == "next" ? K_NEXT
                      : name == "up"   ? K_UP
                      : name == "down" ? K_DOWN
                                       : 0;
            for (int i = 0; i < count; i++) {
                // One press, like a finger would give: a screen that is busy past the
                // input task's 75 ms window, or resets input on entry, drops it - so
                // leave the UI time to settle (wait) after changing screens.
                g_applied = false;
                g_keys |= bit;
                for (int t = 0; t < 500 && !g_applied; t++) sleepMs(1);
                sleepMs(250);
            }
        } else if (cmd == "tap" || cmd == "hold") {
            int x = 0, y = 0, ms = 60;
            ss >> x >> y;
            if (cmd == "hold") ss >> ms;
            g_fakeX = x;
            g_fakeY = y;
            g_fakeDown = true;
            sleepMs(ms);
            g_fakeDown = false;
            sleepMs(120);
        } else if (cmd == "swipe") {
            int x0, y0, x1, y1, ms = 200;
            ss >> x0 >> y0 >> x1 >> y1 >> ms;
            const int steps = 10;
            g_fakeDown = true;
            for (int i = 0; i <= steps; i++) {
                g_fakeX = x0 + (x1 - x0) * i / steps;
                g_fakeY = y0 + (y1 - y0) * i / steps;
                sleepMs(ms / steps);
            }
            g_fakeDown = false;
            sleepMs(120);
        } else if (cmd == "shot") {
            std::string path;
            ss >> path;
            sleepMs(150); // let the UI finish the frame it is on
            shot(path.c_str());
        } else if (cmd == "demo") {
            // Draws straight from this thread: only while the UI idles (main menu).
            std::string what;
            ss >> what;
            if (what == "stripe") displayRedStripe("Something to read before going on");
            else if (what == "progress") {
                prog_handler = 0;
                for (int p = 0; p <= 100; p += 5) {
                    progressHandler(p, 100);
                    if (p == 60) shot("shots/demo_progress60.png");
                    sleepMs(30);
                }
            }
        } else if (cmd == "quit") {
            fflush(stdout);
            std::_Exit(0);
        } else {
            printf("[script] unknown command: %s\n", cmd.c_str());
        }
    }
}

// ---------------------------------------------------------------------------
// Panel_sdl owns main(): it pumps the SDL event/render loop on this thread
// and runs setup()/loop() on a second one, closing both when the window does.
// ---------------------------------------------------------------------------
__attribute__((weak)) int user_func(bool *running) {
    mapKeys();
#if defined(NATIVE_FONT_SIZES)
    // What the round board's _setup_gpio() picks for its 412 px panel.
    _fp = 2;
    _fm = 3;
    _fg = 4;
#endif
    if (const char *script = getenv("NATIVE_SCRIPT")) std::thread([script] { runScript(script); }).detach();
    setup();
    // NATIVE_SCREEN=keyboard opens that screen right after boot, for scripts that
    // test it without navigating menus first.
    if (const char *screen = getenv("NATIVE_SCREEN")) {
        if (!strcmp(screen, "keyboard")) {
            String typed = keyboard("", 76, "Search Firmware");
            printf("[screen] keyboard returned \"%s\"\n", typed.c_str());
        }
    }
    do {
        loop();
    } while (*running);
    return 0;
}

int main(int, char **) { return lgfx::Panel_sdl::main(user_func, 128); }
