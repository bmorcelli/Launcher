#pragma once
#include <Arduino.h>

// Only rectangular displays use the fixed-width menu renderer.
#if defined(LAUNCHER_RUSSIAN) && !defined(HEADLESS) && !defined(LAUNCHER_ROUND_DISPLAY)
#define HAS_RUSSIAN_UI
extern bool russianUi;
#define UI_TEXT(en, ru) (russianUi ? (ru) : (en))
void drawUiCentered(const String &text, int x, int y, int font);
#else
#define UI_TEXT(en, ru) en
#define drawUiCentered(...) tft->drawCentreString(__VA_ARGS__)
#endif
