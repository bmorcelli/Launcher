#include "mykeyboard.h"
#include "display.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include "settings.h"
#include <globals.h>
#include <soc/soc_caps.h>
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include <driver/usb_serial_jtag.h>
#endif
#ifdef USE_CARDKB2
#include <cardkb2.h>
#endif

#ifndef HAS_1_BUTTON // if not defined, use 0 for calculations
#define HAS_1_BUTTON 0
#else
#undef HAS_1_BUTTON    // make sure it is 1 when defined
#define HAS_1_BUTTON 1 // make sure it is 1 when defined
#endif
int max_FM_size = (tftWidth - RES) / (LW * _fm) - 1;
int max_FP_size = (tftWidth - RES) / (LW)-2;

// QWERTY KEYSET
const int qwerty_keyboard_width = 12;
const int qwerty_keyboard_height = 4;
char qwerty_keyset[qwerty_keyboard_height][qwerty_keyboard_width][2] = {
    //  4 lines, with 12 characters, capital and lowercase
    {{'1', '!'},
     {'2', '@'},
     {'3', '#'},
     {'4', '$'},
     {'5', '%'},
     {'6', '^'},
     {'7', '&'},
     {'8', '*'},
     {'9', '('},
     {'0', ')'},
     {'-', '_'},
     {'=', '+'} },
    {{'q', 'Q'},
     {'w', 'W'},
     {'e', 'E'},
     {'r', 'R'},
     {'t', 'T'},
     {'y', 'Y'},
     {'u', 'U'},
     {'i', 'I'},
     {'o', 'O'},
     {'p', 'P'},
     {'[', '{'},
     {']', '}'} },
    {{'a', 'A'},
     {'s', 'S'},
     {'d', 'D'},
     {'f', 'F'},
     {'g', 'G'},
     {'h', 'H'},
     {'j', 'J'},
     {'k', 'K'},
     {'l', 'L'},
     {';', ':'},
     {'"', '\''},
     {'|', '\\'}},
    {{'\\', '|'},
     {'z', 'Z'},
     {'x', 'X'},
     {'c', 'C'},
     {'v', 'V'},
     {'b', 'B'},
     {'n', 'N'},
     {'m', 'M'},
     {',', '<'},
     {'.', '>'},
     {'?', '/'},
     {'/', '/'} }
};

// HEX KEYSET
const int hex_keyboard_width = 4;
const int hex_keyboard_height = 4;
char hex_keyset[hex_keyboard_height][hex_keyboard_width][2] = {
    {{'0', '0'}, {'1', '1'}, {'2', '2'}, {'3', '3'}},
    {{'4', '4'}, {'5', '5'}, {'6', '6'}, {'7', '7'}},
    {{'8', '8'}, {'9', '9'}, {'A', 'a'}, {'B', 'b'}},
    {{'C', 'c'}, {'D', 'd'}, {'E', 'e'}, {'F', 'f'}},
};

// NUMBERS ONLY KEYSET
const int numpad_keyboard_width = 4;
const int numpad_keyboard_height = 3;
char numpad_keyset[numpad_keyboard_height][numpad_keyboard_width][2] = {
    // 3 lines, with 4 characters each:
    {{'1', '1'}, {'2', '2'}, {'3', '3'}, {'\0', '\0'}},
    {{'4', '4'}, {'5', '5'}, {'6', '6'}, {'.', '.'}  },
    {{'7', '7'}, {'8', '8'}, {'9', '9'}, {'0', '0'}  }
};

#if defined(HAS_TOUCH)
struct box_t {
    int x;
    int y;
    int w;
    int h;
    std::uint16_t color;
    int touch_id = -1;
    char key;
    char key_sh;

    void clear(void) {
        for (int i = 0; i < 8; ++i) { tft->fillRect(x, y, w, h, BGCOLOR); }
    }
    void draw(void) {
        int ie = touch_id < 0 ? 4 : 8;
        for (int i = 0; i < ie; ++i) {
            tft->drawRect(x, y, w, h, color);
            tft->setTextColor(color);
            tft->drawString(String(key), x + w / 2 - _fm * LW / 2, y + h / 2 - _fm * LH / 2);
        }
    }
    bool contain(int x, int y) {
        return this->x <= x && x < (this->x + this->w) && this->y <= y && y < (this->y + this->h);
    }
};

#endif

// Retrieves the current keyStroke from InputHandler, resets it after use.
// This function is used in loopTask to get the latest key press.
static SemaphoreHandle_t inputLock = nullptr;
static StaticSemaphore_t inputLockStorage;

void launcherInputLockInit() {
    if (inputLock == nullptr) inputLock = xSemaphoreCreateRecursiveMutexStatic(&inputLockStorage);
}

void launcherInputLock() {
    if (inputLock != nullptr) xSemaphoreTakeRecursive(inputLock, portMAX_DELAY);
}

void launcherInputUnlock() {
    if (inputLock != nullptr) xSemaphoreGiveRecursive(inputLock);
}

bool launcherSelectHeld() {
    launcherInputLock();
    bool held = SelPress;
#if defined(HAS_TOUCH)
    held = held || touchPoint.pressed;
#endif
    launcherInputUnlock();
    return held;
}

// While LongPress is set the input task clears every flag and then writes each key's live level
// back, all under the lock. Read without it, a held key can look released for that instant (on
// dual-core chips loopTask runs alongside), and the flag set again afterwards is kept as an
// unread press on e-paper: one tap, two steps. Release checks under LongPress read through here.
bool launcherKeyHeld(volatile bool &flag) {
    launcherInputLock();
    bool held = flag;
    launcherInputUnlock();
    return held;
}

keyStroke _getKeyPress() {
    // Waiting on the mutex instead of suspending the input task: the writer finishes its
    // update and releases, so neither side is ever frozen mid-allocation. See mykeyboard.h.
    launcherInputLock();
    keyStroke key = KeyStroke;
    KeyStroke.Clear();
    launcherInputUnlock();
    return key;
} // Returns a keyStroke that the keyboards won't recognize by default

/*********************************************************************
** Shared keyboard helper functions
**********************************************************************/

/// Handles character deletion from the text string and screen
bool handleDelete(String &current_text, int &cursor_x, int &cursor_y) {
    if (current_text.length() == 0) return false;

    // remove from string
    current_text.remove(current_text.length() - 1);
    // delete from screen:
    int fontSize = _fm;
    if (current_text.length() > max_FP_size) {
        tft->setTextSize(_fp);
        fontSize = _fp;
    } else tft->setTextSize(_fm);
    tft->setCursor((cursor_x - fontSize * LW), cursor_y);
    tft->setTextColor(FGCOLOR, BGCOLOR);
    tft->print(" ");
    tft->setTextColor(getComplementaryColor(BGCOLOR), 0x5AAB);
    tft->setCursor(cursor_x - fontSize * LW, cursor_y);
    cursor_x = tft->getCursorX();
    cursor_y = tft->getCursorY();
    return true;
}

/// Handles adding a character to the text string
bool handleCharacterAdd(
    String &current_text, char character, int &cursor_x, int &cursor_y, const int max_size
) {
    if (current_text.length() >= max_size) return false;

    current_text += character;
    if (current_text.length() != (max_FP_size + 1)) tft->print(character);
    cursor_x = tft->getCursorX();
    cursor_y = tft->getCursorY();
    return true;
}

/// Handles adding space to the text string
bool handleSpaceAdd(String &current_text, const int max_size) {
    if (current_text.length() >= max_size) return false;
    current_text += ' ';
    return true;
}

// Enum for keyboard action results
enum KeyboardAction { KEYBOARD_CONTINUE, KEYBOARD_OK, KEYBOARD_CANCEL, KEYBOARD_REDRAW };

/// Handles keyboard selection logic for regular keyboard
KeyboardAction handleKeyboardSelection(
    int &x, int &y, String &current_text, bool &caps, bool &direction, int &cursor_x, int &cursor_y,
    const int max_size, char character
) {
    tft->setCursor(cursor_x, cursor_y);

    if (y == -1) {
        switch (x) {
            case 0: // OK button
                return KEYBOARD_OK;
            case 1: // CAP button
                caps = !caps;
                return KEYBOARD_REDRAW;
            case 2: // DEL button
                if (handleDelete(current_text, cursor_x, cursor_y)) return KEYBOARD_REDRAW;
                break;
            case 3: // SPACE button
                if (handleSpaceAdd(current_text, max_size)) return KEYBOARD_REDRAW;
                break;
            case 4: // BACK button
                current_text = KEY_ESCAPE;
                return KEYBOARD_CANCEL;
#if HAS_1_BUTTON
            case 5: // Direction button
                direction = !direction;
                return KEYBOARD_REDRAW;
#endif
            default: break;
        }

    } else if (y > -1 && current_text.length() < max_size) {
        // add a letter to current_text
        if (handleCharacterAdd(current_text, character, cursor_x, cursor_y, max_size)) {
            if (current_text.length() >= max_size) { // put the Cursor at "Ok" when max size reached
                x = 0;
                y = -1;
            }

            return KEYBOARD_REDRAW;
        }
    }

    return KEYBOARD_CONTINUE;
}

template <int KeyboardHeight, int KeyboardWidth>
String generalKeyboard(
    String current_text, int max_size, const String &textbox_title,
    char keys[KeyboardHeight][KeyboardWidth][2]
) {
    resetTftDisplay();
    tft->setTextSize(_fm);
    touchPoint.Clear();
#ifdef USE_CARDKB2
    KeyStroke.Clear();      // drop keys queued while navigating menus
    CardKB2TextMode = true; // printable keys type instead of navigating
#endif

    /* SUPPORT VARIABLES */
    bool caps = false;
    bool last_caps = false;
    bool selection_made = false; // used for detecting if an key or a button was selected
    bool redraw = true;
    long last_input_time = launcherMillis(); // used for input debouncing
    // cursor coordinates: kep track of where the next character should be printed (in screen pixels)
    int cursor_x = 0;
    int cursor_y = 0;
    // keyboard navigation coordinates: keep track of which key (or button) is currently selected
    int x = 0;
    int y = -1; // -1 is where the buttons_strings are, out of the keys[][][] array
    int old_x = 0;
    int old_y = 0;
    //       [x][y] [z], old_x and old_y are the previous position of x and y, used to redraw only that spot
    //       on keyboard screen

    /*====================Initial Setup====================*/
    const int counter_height = (panelWidth() > 90) && (panelHeight() > 90) ? LH * _fp : 0;
    bool direction = true; // for auto navigation, true is forward, false is backward, usend on HAS_1_BUTTON
    bool last_dir = true;  // to keep track of the last direction when auto navigating, used for better
                           // handling of direction changes on HAS_1_BUTTON
    int buttons_number = 5 + HAS_1_BUTTON;

    /*-----------------------------HOW btns_layout IS CALCULATED-----------------------------*/
    // const char *buttons_strings[] = {"OK", "aa", "<-", "[_]", "Esc"};
    // // { x coord of btn border, btn width, x coord of the inside text }
    // int btns_layout[buttons_number][3];
    // where:
    //      LW = Letter Width of font 1 (Ususally 6px)
    //      PAD = padding between buttons (2px usually)
    //      _fm = Font Size for medium size (2 for the most of devices, 1 for smaller screens, and bigger for
    //      bigger screens)
    //      x=item number, y=Sum of characters of previous items;
    //      n=number of characters of this item
    // btns_layout[0][0] = x*PAD + y*LW*_fm;
    // btns_layout[0][1] = n*LW*_fm; //
    // btns_layout[0][3] = x*PAD + y*LW*_fm + LW*_fm/2;
    //
    // for (size_t i = 0; i < buttons_number; i++) {
    //     // start of previous btn + width of that btn + 2px padding between the buttons
    //     btns_layout[i][0] = btns_layout[i - 1][0] + btns_layout[i - 1][1] + 2;
    //     // 12px per character (10 for char + 2 for padding before next letter) - last padding
    //     // + 9px padding * 2 (before and after string)
    //     btns_layout[i][1] = (strlen(buttons_strings[i]) * 12) - 2 + 9 * 2;
    //     // x coord for start of string
    //     btns_layout[i][2] = btns_layout[i][0] + 9;
    // }
    //
    // for smaller screens is the same thing, just different values for padding etc.
    //
    // btns_layouts are hard coded because there is no way yet to enable/disable buttons,
    // so these do not change
    /*---------------------------------------------------------------------------------------*/

#define PAD 2
#define KBLH (6 + LH * _fm) // Keyboard Buttons Line Height
    // { x coord of btn border, btn width, x coord of the inside text }
    // 12 px = 10 px + 2 of padding between the letters -> refer to the section above to better understand
    // ((12px * n_letters) - 2px ) + 9*2px = width
    // clang-format off
    const int btns_layout[][3] = {
        {1 * PAD + 0 * LW * _fm + RES,  3 * LW * _fm, 1 * PAD + RES + 0 * LW * _fm + LW * _fm / 2 }, // OK
        {2 * PAD + 3 * LW * _fm + RES,  3 * LW * _fm, 2 * PAD + RES + 3 * LW * _fm + LW * _fm / 2 }, // ab (Caps)
        {3 * PAD + 6 * LW * _fm + RES,  3 * LW * _fm, 3 * PAD + RES + 6 * LW * _fm + LW * _fm / 2 }, // <- (DEL)
        {4 * PAD + 9 * LW * _fm + RES,  3 * LW * _fm, 4 * PAD + RES + 10 * LW * _fm               }, // _ (SPACE)
        {5 * PAD + 12 * LW * _fm + RES, 3 * LW * _fm, 5 * PAD + RES + 12 * LW * _fm + LW * _fm / 2}, // Ex
#if HAS_1_BUTTON
        {6 * PAD + 15 * LW * _fm + RES, 4 * LW * _fm, 6 * PAD + RES + 15 * LW * _fm + LW * _fm / 2}, // R/D or L/U
#endif
    };
    // clang-format on

    const int key_width = tftWidth / KeyboardWidth;
    const int key_height = (tftHeight - (2 * KBLH + LH * _fm)) / KeyboardHeight;
    // characters are px high and 10px wide
    const int text_offset_x = key_width / 2 - LW * _fm / 2;
    const int text_offset_y = key_height / 2 - LH * _fp / 2; // Centralize the characters in the key box

#if defined(HAS_TOUCH) // filling touch box list
    // Calculate actual box count
    const int keyboard_boxes = KeyboardHeight * KeyboardWidth;
    const int box_count = keyboard_boxes + buttons_number;

    box_t box_list[box_count];

    int k = 0;
    // Setup keyboard touch boxes
    for (int i = 0; i < KeyboardWidth; i++) {      // x coord
        for (int j = 0; j < KeyboardHeight; j++) { // y coord
            box_list[k].key = keys[j][i][0];
            box_list[k].key_sh = keys[j][i][1];
            box_list[k].color = ~BGCOLOR;
            box_list[k].x = i * key_width;
            box_list[k].y = j * key_height + 2 * KBLH + LH * _fm;
            box_list[k].w = key_width;
            box_list[k].h = key_height;
            k++;
        }
    }
    const int buttons_start_index = k;
    // Setup buttons_strings touch boxes
    for (int i = 0; i < buttons_number; i++) {
        box_list[k].key = ' ';
        box_list[k].key_sh = ' ';
        box_list[k].color = ~BGCOLOR;
        box_list[k].x = btns_layout[i][0];
        box_list[k].y = 0;
        box_list[k].w = btns_layout[i][1];
        box_list[k].h = KBLH + 2;
        k++;
    }

    k = 0;
#endif

    tft->fillScreen(BGCOLOR); // reset the screen

#if defined(HAS_3_BUTTONS) // StickCs and Core for long press detection logic
    uint8_t longNextPress = 0;
    uint8_t longPrevPress = 0;
    unsigned long LongPressTmp = launcherMillis();
#endif

    bool firstKeyboardDraw = true;

    // main loop
    while (1) {
        if (redraw) {
            // Every key's label depends on caps, so a caps flip needs every cell repainted;
            // plain navigation only needs the previously- and newly-selected cell redrawn.
            bool fullKeyRedraw = firstKeyboardDraw || caps != last_caps;
            firstKeyboardDraw = false;

            // setup
            tft->setCursor(0, 0);
            tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
            tft->setTextSize(_fm);

            // Draw the top row buttons_strings
            if (y < 0 || old_y < 0 || direction != last_dir || caps != last_caps) {
                last_dir = direction;
                last_caps = caps;
                tft->fillRect(0, 1, tftWidth, KBLH, BGCOLOR);
                // Draw the buttons_strings borders
                for (int i = 0; i < buttons_number; ++i) {
                    tft->drawRect(
                        btns_layout[i][0], 2, btns_layout[i][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                }

                /* Highlight the corresponding button when the user cursor is over it */
                // OK
                if (x == 0 && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[0][0], 2, btns_layout[0][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                tft->drawString("OK", btns_layout[0][2], 5);
                // CAP
                if (x == 1 && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[1][0], 2, btns_layout[1][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else if (caps) {
                    tft->fillRect(btns_layout[1][0], 2, btns_layout[1][1], KBLH, DARKGREY);
                    tft->setTextColor(getComplementaryColor(BGCOLOR), DARKGREY);
                } else {
                    tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                }
                tft->drawString(caps ? "ab" : "A@", btns_layout[1][2], 5);

                // DEL
                if (x == 2 && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[2][0], 2, btns_layout[2][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                tft->drawString("<-", btns_layout[2][2], 5);
                // SPACE
                if (x == 3 && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[3][0], 2, btns_layout[3][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                tft->drawString("_", btns_layout[3][2], 5);
                //   BACK
                if (((x >= 4 && !HAS_1_BUTTON) || (x == 4 && HAS_1_BUTTON)) && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[4][0], 2, btns_layout[4][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                tft->drawString("Ex", btns_layout[4][2], 5);
#if HAS_1_BUTTON
                //   >v or <^ direction
                if (x >= 5 && y == -1) {
                    tft->setTextColor(BGCOLOR, getComplementaryColor(BGCOLOR));
                    tft->fillRect(
                        btns_layout[5][0], 2, btns_layout[5][1], KBLH, getComplementaryColor(BGCOLOR)
                    );
                } else if (direction == false) { // highlight the button when in backward direction
                    tft->fillRect(btns_layout[5][0], 2, btns_layout[5][1], KBLH, DARKGREY);
                    tft->setTextColor(getComplementaryColor(BGCOLOR), DARKGREY);
                } else tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                tft->drawString(direction ? "R/D" : "L/U", btns_layout[5][2], 5);
#endif
                tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
            }

            // Prints the chars counter
            if (counter_height > 0) {
                tft->setTextSize(_fp);
                String chars_counter = String(current_text.length()) + "/" + String(max_size);
                tft->fillRect(
                    tftWidth - ((chars_counter.length() * LW * _fp) + 20) -
                        RES / 2, // 6px per char + 1 padding
                    KBLH + 4,
                    (chars_counter.length() * LW * _fp) + 20,
                    7,
                    BGCOLOR
                ); // clear previous text
                tft->drawString(
                    chars_counter, tftWidth - ((chars_counter.length() * LW * _fp) + 10) - RES / 2, KBLH + 4
                );

                tft->drawString(
                    textbox_title.substring(0, max_FP_size - chars_counter.length() - 1),
                    3 + RES / 2,
                    KBLH + 4
                );
            }
            // Drawing the textbox and the currently typed string
            tft->setTextSize(_fm);
            // reset the text box if needed
            if (current_text.length() == (max_FM_size) || current_text.length() == (max_FM_size + 1) ||
                current_text.length() == (max_FP_size) || current_text.length() == (max_FP_size + 1))
                tft->fillRect(3 + RES / 2, KBLH + counter_height + 4, tftWidth - 3 - RES, KBLH, BGCOLOR);
            // typed string border
            tft->drawRect(3 + RES / 2, KBLH + counter_height + 4, tftWidth - 3 - RES, KBLH, FGCOLOR);
            // write the text
            if (current_text.length() >
                max_FM_size) { // if the text is too long, we try to set the smaller font
                tft->setTextSize(_fp);
                if (current_text.length() >
                    max_FP_size) { // if its still too long, we divide it into two lines
                    tft->drawString(
                        current_text.substring(0, max_FP_size), 5 + RES / 2, KBLH + counter_height + 6
                    );
                    tft->drawString(
                        current_text.substring(max_FP_size, current_text.length()),
                        5 + RES / 2,
                        KBLH + LH * _fp + counter_height + 6
                    );
                } else {
                    tft->drawString(current_text, 5 + RES / 2, KBLH + counter_height + 6);
                }
            } else {
                // else if it fits, just draw the text
                tft->drawString(current_text, 5 + RES / 2, KBLH + counter_height + 6);
            }

            tft->setTextSize(_fm);
            // Draw the actual keyboard
            for (int i = 0; i < KeyboardHeight; i++) {
                for (int j = 0; j < KeyboardWidth; j++) {
                    bool isOldSelection = (old_x == j && old_y == i);
                    bool isNewSelection = (x == j && y == i);
                    if (!fullKeyRedraw && !isOldSelection && !isNewSelection) continue;

                    // key coordinates
                    int key_x = j * key_width;
                    int key_y = i * key_height + KBLH * 2 + counter_height + 6;

                    // Use the previous coordinates to redraw only the previous letter
                    if (old_x == j && old_y == i) {
                        tft->setTextColor(~BGCOLOR, BGCOLOR);
                        tft->fillRect(key_x, key_y, key_width, key_height, BGCOLOR);
                    }
                    // If selected, highlight it by changing font color and filling the back rectangle
                    if (x == j && y == i) {
                        tft->setTextColor(BGCOLOR, ~BGCOLOR);
                        tft->fillRect(key_x, key_y, key_width, key_height, ~BGCOLOR);
                    }

                    // Print the letters
                    if (!caps)
                        drawCharAt(
                            key_x + text_offset_x,
                            key_y + 2 + text_offset_y,
                            keys[i][j][0],
                            x == j && y == i ? BGCOLOR : FGCOLOR,
                            x == j && y == i ? ~BGCOLOR : BGCOLOR
                        );
                    else
                        drawCharAt(
                            key_x + text_offset_x,
                            key_y + 2 + text_offset_y,
                            keys[i][j][1],
                            x == j && y == i ? BGCOLOR : FGCOLOR,
                            x == j && y == i ? ~BGCOLOR : BGCOLOR
                        );

                    // Return colors to normal to print the other letters
                    if (x == j && y == i) { tft->setTextColor(~BGCOLOR, BGCOLOR); }
                    ALIVIATE_TASK;
                }
            }
            // backup key coordinates
            old_x = x;
            old_y = y;
            redraw = false;
            tft->display(false);
#if defined(E_PAPER_DISPLAY) && defined(USE_M5GFX)
            M5.Display.setEpdMode(epd_mode_t::epd_fast);
#endif
#ifdef HAS_3_BUTTONS
            vTaskDelay(pdMS_TO_TICKS(200));
            resetGlobals();
#endif
        }

        // Cursor Handler
        if (current_text.length() > max_FM_size) {
            tft->setTextSize(_fp);
            if (current_text.length() > (max_FP_size)) {
                cursor_y = KBLH + LH * _fp + counter_height + 6;
                cursor_x = 5 + RES / 2 + (current_text.length() - max_FP_size) * LW * _fp;
            } else {
                cursor_y = KBLH + counter_height + 6;
                cursor_x = 5 + RES / 2 + current_text.length() * LW * _fp;
            }
        } else {
            cursor_y = KBLH + counter_height + 6;
            cursor_x = 5 + RES / 2 + current_text.length() * LW * _fm;
        }

#ifdef USE_CARDKB2
        if (CardKB2Installed && KeyStroke.pressed) {
            wakeUpScreen();
            if (KeyStroke.exit_key) { // ESC (Fn+1) cancels
                resetGlobals();
                current_text = KEY_ESCAPE;
                break;
            }
            if (KeyStroke.enter) {
                resetGlobals();
                break;
            }
            tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
            tft->setCursor(cursor_x, cursor_y);
            if (KeyStroke.del) handleDelete(current_text, cursor_x, cursor_y);
            for (auto ch : KeyStroke.word) {
                handleCharacterAdd(current_text, ch, cursor_x, cursor_y, max_size);
            }
            resetGlobals();
            redraw = true;
        }
#endif

        if (launcherMillis() - last_input_time > 250) { // INPUT DEBOUCING
            // waits at least 250ms before accepting another input, to prevent rapid involuntary repeats

#if defined(HAS_TOUCH) // CYD, Core2, CoreS3
            if (touchPoint.pressed) {
                // If using touchscreen and buttons_strings, reset the navigation states to avoid inconsistent
                // behavior, and reset the navigation coords to the OK button.
                SelPress = false;
                EscPress = false;
                NextPress = false;
                PrevPress = false;
                UpPress = false;
                DownPress = false;
                x = 0;
                y = -1;

                bool touchHandled = false;

                if (box_list[buttons_start_index].contain(touchPoint.x, touchPoint.y)) { // OK btn
                    break;
                }
                if (box_list[buttons_start_index + 1].contain(touchPoint.x, touchPoint.y)) { // CAPS btn
                    caps = !caps;
                    tft->fillRect(0, 54, tftWidth, tftHeight - 54, BGCOLOR);
                    touchHandled = true;
                }
                if (box_list[buttons_start_index + 2].contain(touchPoint.x, touchPoint.y)) { // DEL btn
                    if (current_text.length() > 0) {
                        handleDelete(current_text, cursor_x, cursor_y);
                        touchHandled = true;
                    }
                }
                if (box_list[buttons_start_index + 3].contain(touchPoint.x, touchPoint.y)) { // SPACE btn
                    if (current_text.length() < max_size) {
                        handleSpaceAdd(current_text, max_size);
                        touchHandled = true;
                    }
                }
                if (box_list[buttons_start_index + 4].contain(touchPoint.x, touchPoint.y)) { // BACK btn
                    current_text = KEY_ESCAPE; // ASCII ESC CHARACTER
                    break;
                }
                for (k = 0; k < keyboard_boxes; k++) {
                    if (box_list[k].contain(touchPoint.x, touchPoint.y)) {
                        if (caps)
                            handleCharacterAdd(
                                current_text, box_list[k].key_sh, cursor_x, cursor_y, max_size
                            );
                        else handleCharacterAdd(current_text, box_list[k].key, cursor_x, cursor_y, max_size);
                        touchHandled = true;
                        break;
                    }
                }

                if (touchHandled) {
                    wakeUpScreen();
                    touchPoint.Clear();
                    redraw = true;
                }
            }
#endif

#if HAS_1_BUTTON // T-Dongle, Waveshare LCD 1.47
            auto moveKeyboardCursorNext = [&]() {
                if (y < 0) {
                    x++;
                    if (x >= buttons_number) {
                        y = 0;
                        x = 0;
                    }
                } else {
                    x++;
                    if (x >= KeyboardWidth) {
                        x = 0;
                        y++;
                    }
                    if (y >= KeyboardHeight) { y = -1; }
                }
                redraw = true;
            };

            auto moveKeyboardCursorPrev = [&]() {
                if (y < 0) {
                    x--;
                    if (x >= buttons_number) x = buttons_number - 2;
                    if (x < 0) {
                        y = KeyboardHeight - 1;
                        x = KeyboardWidth - 1;
                    }
                } else {
                    x--;
                    if (x < 0) {
                        y--;
                        if (y < 0) {
                            y = -1;
                            x = buttons_number - 1;
                        } else {
                            x = KeyboardWidth - 1;
                        }
                    }
                }
                redraw = true;
            };

            if (check(EscPress)) {
                direction = !direction;
                redraw = true;
            }
            if (check(SelPress)) {
                selection_made = true;
            } else if (check(NextPress)) {
                if (direction) moveKeyboardCursorNext();
                else moveKeyboardCursorPrev();
            } else if (check(PrevPress)) {
                if (direction) {
                    y++;
                    if (y >= KeyboardHeight) { y = -1; }
                } else {
                    y--;
                    if (y < -1) y = KeyboardHeight - 1;
                }
                redraw = true;
            }
#elif defined(HAS_3_BUTTONS) // StickCs and Core
            if (check(SelPress)) {
                selection_made = true;
            } else {
                /* Down Btn to move in X axis (to the right) */
                if (longNextPress || NextPress) {
                    unsigned long now = launcherMillis();
                    if (!longNextPress) {
                        longNextPress = 1;
                        LongPress = true;
                        LongPressTmp = now;
                    }
                    launcherDelayMs(1); // does not work without it
                    // Check if the button is held long enough (long press)
                    if (now - LongPressTmp > 300) {
                        x--; // Long press action
                        longNextPress = 2;
                        LongPress = false;
                        check(NextPress);
                        LongPressTmp = now;
#if defined(E_PAPER_DISPLAY)
                        // The redraw that follows outlasts 300 ms on e-paper, so the test above
                        // would pass again on every loop and walk the cursor left on its own,
                        // with every other key lost to resetGlobals() after each redraw. One
                        // step per hold here; the next one needs the key pressed again.
                        longNextPress = 0;
#endif
                    } else if (!launcherKeyHeld(NextPress)) {
                        if (longNextPress != 2) x++; // Short press action
                        longNextPress = 0;
                    } else {
                        continue;
                    }
                    LongPress = false;
                    // wait 10 ms
                    if (y < 0 && x >= buttons_number) x = 0;
                    if (x >= KeyboardWidth) x = 0;
                    else if (x < 0) x = KeyboardWidth - 1;
                    redraw = true;
                }
                /* UP Btn to move in Y axis (Downwards) */
                if (longPrevPress || PrevPress) {
                    unsigned long now = launcherMillis();
                    if (!longPrevPress) {
                        longPrevPress = 1;
                        LongPress = true;
                        LongPressTmp = now;
                    }
                    launcherDelayMs(1); // does not work without it
                    // Check if the button is held long enough (long press)
                    if (now - LongPressTmp > 300) {
                        y--; // Long press action
                        longPrevPress = 2;
                        LongPress = false;
                        check(PrevPress);
                        LongPressTmp = now;
#if defined(E_PAPER_DISPLAY)
                        longPrevPress = 0; // one step per hold, see the Next key above
#endif
                    } else if (!launcherKeyHeld(PrevPress)) {
                        if (longPrevPress != 2) y++; // Short press action
                        longPrevPress = 0;
                    } else {
                        continue;
                    }
                    LongPress = false;
                    if (y >= KeyboardHeight) {
                        y = -1;
                    } else if (y < -1) y = KeyboardHeight - 1;
                    redraw = true;
                }
            }
#elif defined(HAS_5_BUTTONS) // Smoochie and Marauder-Mini
            if (check(SelPress)) {
                selection_made = true;
            } else {
                /* Down Btn to move in X axis (to the right) */
                if (check(NextPress)) {
                    x++;
                    if ((y < 0 && x >= buttons_number) || x >= KeyboardWidth) x = 0;
                    redraw = true;
                }
                if (check(PrevPress)) {
                    x--;
                    if (y < 0 && x >= buttons_number) x = buttons_number - 1;
                    else if (x < 0) x = KeyboardWidth - 1;
                    redraw = true;
                }
                /* UP Btn to move in Y axis (Downwards) */
                if (check(DownPress)) {
                    y++;
                    if (y > KeyboardHeight - 1) { y = -1; }
                    redraw = true;
                }
                if (check(UpPress)) {
                    y--;
                    if (y < -1) y = KeyboardHeight - 1;
                    redraw = true;
                }
            }
#elif defined(HAS_KEYBOARD)  // Cardputer, T-Deck and T-LoRa-Pager
            if (KeyStroke.pressed) {
                wakeUpScreen();
                tft->setCursor(cursor_x, cursor_y);
                tft->setTextColor(getComplementaryColor(BGCOLOR), BGCOLOR);
                String keyStr = "";
                for (auto i : KeyStroke.word) {
                    if (keyStr != "") {
                        keyStr = keyStr + "+" + i;
                    } else {
                        keyStr += i;
                    }
                }
                if (KeyStroke.fn && KeyStroke.exit_key) {
                    current_text = KEY_ESCAPE;
                    break;
                }

                if (current_text.length() < max_size && !KeyStroke.enter && !KeyStroke.del) {
                    current_text += keyStr;
                    if (current_text.length() != (max_FM_size + 1) &&
                        current_text.length() != (max_FM_size + 1))
                        tft->print(keyStr.c_str());
                    cursor_x = tft->getCursorX();
                    cursor_y = tft->getCursorY();
                    if (current_text.length() == (max_FM_size + 1) ||
                        current_text.length() == (max_FP_size + 1))
                        redraw = true;
                }
                if (KeyStroke.del && current_text.length() > 0) { // delete 0x08
                    // Handle backspace key
                    current_text.remove(current_text.length() - 1);
                    int fontSize = _fm;
                    if (current_text.length() > max_FP_size) {
                        tft->setTextSize(_fp);
                        fontSize = _fp;
                    } else tft->setTextSize(_fm);
                    cursor_x = cursor_x - fontSize * LW;
                    tft->setCursor(cursor_x, cursor_y);
                    tft->fillRect(cursor_x, cursor_y, fontSize * LW, fontSize * LH, BGCOLOR);
                    if (current_text.length() == max_FM_size) redraw = true;
                    if (current_text.length() == max_FP_size) redraw = true;
                }

                if (KeyStroke.enter) {
                    resetGlobals();
                    break;
                }
                resetGlobals();
                int _of = tft->getTextSize();
                tft->setTextSize(_fp);
                String chars_counter = String(current_text.length()) + "/" + String(max_size);
                tft->drawString(
                    chars_counter, tftWidth - ((chars_counter.length() * LW * _fp) + 10), KBLH + 4
                );
                tft->setTextSize(_of);
                tft->display(false);
            }
#endif

#if defined(HAS_ENCODER) // T-Embed and T-LoRa-Pager
#ifndef HAS_TOUCH
            LongPress = true;
#endif
            // WaveSentry has Encoder and Touchscreen
            // if touchscreen is pressed, ignore encoder input
            if ((check(SelPress) || selection_made) && touchPoint.pressed == false) {
                LongPress = false;
                selection_made = true;
            } else {
                /* NEXT "Btn" to move forward on th X axis (to the right) */
                // if ESC is pressed while NEXT or PREV is received, then we navigate on the Y axis
                // instead
                if (check(NextPress) && touchPoint.pressed == false) {
                    if (EscPress) {
                        y++;
                    } else if ((x >= buttons_number - 1 && y <= -1) || (x >= KeyboardWidth - 1 && y >= 0)) {
                        // if we are at the end of the current line
                        y++;   // next line
                        x = 0; // reset to first key
                    } else x++;

                    if (y >= KeyboardHeight)
                        y = -1; // if we are at the end of the keyboard, then return to the top

                    // If we move to a new line using the ESC-press navigation and the previous x
                    // coordinate is greater than the number of available buttons_strings on the new line,
                    // reset x to avoid out-of-bounds behavior, this can only happen when switching to the
                    // first line, as the others have all the same number of keys
                    if (y == -1 && x >= buttons_number) x = 0;

                    redraw = true;
                }
                /* PREV "Btn" to move backwards on th X axis (to the left) */
                if (check(PrevPress) && touchPoint.pressed == false) {
                    if (EscPress) {
                        y--;
                    } else if (x <= 0) {
                        y--;
                        if (y == -1) x = buttons_number - 1;
                        else x = KeyboardWidth - 1;
                    } else x--;

                    if (y < -1) { // go back to the bottom right of the keyboard
                        y = KeyboardHeight - 1;
                        x = KeyboardWidth - 1;
                    }
                    // else if (y == -1 && x >= buttons_number) x = buttons_number - 1;
                    // else if (x < 0) x = KeyboardWidth - 1;

                    redraw = true;
                }
            }
#endif
        } // end of physical input detection

        if (selection_made) { // if something was selected then handle it
            selection_made = false;

            char selected_char = (y == -1) ? ' ' : keys[y][x][caps];

            if (selected_char == '\0') { continue; } // if we selected a key which have the value of

            KeyboardAction action = handleKeyboardSelection(
                x, y, current_text, caps, direction, cursor_x, cursor_y, max_size, selected_char
            );

            if (action == KEYBOARD_OK) { // OK BTN
                break;
            } else if (action == KEYBOARD_CANCEL) { // BACK BTN
                current_text = KEY_ESCAPE;          // ASCII ESC CHARACTER
                break;
            } else if (action == KEYBOARD_REDRAW) {
                redraw = true;
            }

            last_input_time = launcherMillis();
        }
    }

    // Resets screen when finished writing
    tft->fillScreen(BGCOLOR);
    resetTftDisplay();
    tft->setTextSize(_fm);
#ifdef USE_CARDKB2
    CardKB2TextMode = false;
#endif
#if defined(E_PAPER_DISPLAY) && defined(USE_M5GFX)
    M5.Display.setEpdMode(epd_mode_t::epd_fast);
#endif
    return current_text;
}

/// This calls the QUERTY keyboard. Returns the user typed strings, return the ASCII ESC character
/// if the operation was cancelled
String keyboard(String current_text, int max_size, const String &textbox_title) {
#if defined(LAUNCHER_ROUND_DISPLAY) && !defined(HAS_KEYBOARD) && !defined(USE_CARDKB2)
    return roundKeyboard(current_text, max_size, textbox_title); // display_round.cpp
#endif
    max_FM_size = tftWidth / (LW * _fm) - 1;
    max_FP_size = tftWidth / (LW)-2;
    return generalKeyboard<qwerty_keyboard_height, qwerty_keyboard_width>(
        current_text, max_size, textbox_title, qwerty_keyset
    );
}

// /// This calls a keyboard with the characters useful to write hexadecimal codes.
// /// Returns the user typed strings, return the ASCII ESC character if the operation was cancelled
// String hex_keyboard(String current_text, int max_size, String textbox_title) {
//     return generalKeyboard<hex_keyboard_height, hex_keyboard_width>(
//         current_text, max_size, textbox_title, hex_keyset
//     );
// }

// /// This calls a numbers only keyboard. Returns the user typed strings, return the ASCII ESC character
// /// if the operation was cancelled
// String num_keyboard(String current_text, int max_size, String textbox_title) {
//     return generalKeyboard<numpad_keyboard_height, numpad_keyboard_width>(
//         current_text, max_size, textbox_title, numpad_keyset
//     );
// }

/* Turns off device */
void __attribute__((weak)) powerOff() {
#if defined(SOC_PM_SUPPORT_EXT0_WAKEUP)
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, LOW);
    vTaskDelay(pdMS_TO_TICKS(200));
#endif
    esp_deep_sleep_start();
}

/* reboot device */
void __attribute__((weak)) reboot() { ESP.restart(); }

/* Verifies if the appropriate btn was pressed to turn off device */
void __attribute__((weak)) checkReboot() {}
#ifdef ANALOG_BAT_PIN
#ifndef ANALOG_BAT_MULTIPLIER
#define ANALOG_BAT_MULTIPLIER 2.0f
#endif
static float analogBatMv() {
    static bool adcInitialized = false;
    if (!adcInitialized) {
        launcherGpioInput(ANALOG_BAT_PIN);
        adcInitialized = true;
    }
    return (float)analogReadMilliVolts(ANALOG_BAT_PIN) * ANALOG_BAT_MULTIPLIER;
}
#endif

/***************************************************************************************
** Function name: getBattery()
** Description:   Delivers the battery value from 0-100
***************************************************************************************/
int __attribute__((weak)) getBattery() {
#ifdef ANALOG_BAT_PIN
    float actualVoltage = analogBatMv();
    const float MIN_VOLTAGE = 3300.0f;
    const float MAX_VOLTAGE = 4150.0f;
    float percent = ((actualVoltage - MIN_VOLTAGE) / (MAX_VOLTAGE - (MIN_VOLTAGE + 50.0f))) * 100.0f;

    if (percent < 0) percent = 1;
    if (percent > 100) percent = 100;
    return (int)percent;
#endif
    return 0;
}

/***************************************************************************************
** Function name: isCharging()
** Description:   true while the battery is charging. Boards with a PMIC/gauge override it.
**                 The default has no charger to ask, so it guesses:
**                 - native USB (USB-Serial-JTAG): a host sending SOF frames means VBUS is
**                   up, so the charger is running. Blind to wall chargers/power banks.
**                 - ANALOG_BAT_PIN: the cell voltage jumps up when a charger is plugged in,
**                   drops when it is pulled, and only a charger holds it above a resting
**                   cell's ceiling. A big load change can fake a plug-in until the next
**                   drop; that is the price of having no charge-status line.
***************************************************************************************/
bool __attribute__((weak)) isCharging() {
    bool charging = false;
#if SOC_USB_SERIAL_JTAG_SUPPORTED
    charging = usb_serial_jtag_is_connected();
#endif
#ifdef ANALOG_BAT_PIN
    const float CHARGER_MV = 4220.0f; // no resting LiPo reads above this
    const float STEP_MV = 100.0f;     // plug/unplug step vs the running average
    static bool plugged = false;
    static float avg = 0;
    static uint8_t falling = 0;
    static unsigned long last = 0;
    const unsigned long now = launcherMillis();
    // Callers poll every few seconds; sampling faster only adds ADC noise.
    if (last == 0 || now - last >= 2000) {
        last = now;
        float mv = 0;
        for (int i = 0; i < 8; ++i) mv += analogBatMv();
        mv /= 8;
        if (avg == 0) avg = mv;
        const float d = mv - avg;
        if (mv > CHARGER_MV || d > STEP_MV) {
            plugged = true;
            falling = 0;
        } else if (d < -STEP_MV) {
            plugged = false;
        } else if (plugged) {
            // A charger never lets the cell sag steadily; ~16s of decline means it is gone.
            if (d < -8.0f) {
                if (++falling >= 8) plugged = false;
            } else if (d > 0) {
                falling = 0;
            }
        }
        avg += (mv - avg) / 4;
    }
    charging = charging || plugged;
#endif
    return charging;
}
