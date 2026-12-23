// Screens for fully round panels (LAUNCHER_ROUND_DISPLAY), where the
// rectangular layouts lose their corners, header and footer to the glass.
// display.cpp hands off to these; nothing here is built for other boards.
//
// Shapes used throughout: the main menu is a dial (items on a ring, the
// selection described in the middle), lists are a wheel (selection pinned to
// the centre row, rows clipped to the circle) and the top band of a screen is
// its back button. Touch arrives as taps and swipes (hal/inputs/touch_gesture).
#include "display.h"

#if defined(LAUNCHER_ROUND_DISPLAY)
#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <math.h>

static inline int rCx() { return tftWidth / 2; }
static inline int rCy() { return tftHeight / 2; }
static inline int rR() { return (tftWidth < tftHeight ? tftWidth : tftHeight) / 2; }
static inline int rTopH() { return rR() * 3 / 10; } // back button band
static inline uint16_t dimColor(uint16_t c) { return (c >> 1) & 0x7BEF; }

int roundHalfChord(int y) {
    const float dy = y + 0.5f - rCy();
    const float r = rR();
    if (dy * dy >= r * r) return 0;
    return static_cast<int>(sqrtf(r * r - dy * dy));
}

int roundBandHalf(int y, int h) {
    const int a = roundHalfChord(y), b = roundHalfChord(y + h - 1);
    return a < b ? a : b;
}

bool roundBackHit(int x, int y) {
    (void)x;
    return y < rTopH();
}

// Arc band between radii ir..r around the panel centre, in drawArc's angle
// convention (0 = 6 o'clock, clockwise). Built from triangles: backends'
// fillArc walks the whole circle's bounding box (~0.3 s for a 412 px ring).
static void roundArc(int r, int ir, int a0, int a1, uint16_t color) {
    if (a1 <= a0) return;
    const float k = static_cast<float>(M_PI) / 180.0f;
    const int cx = rCx(), cy = rCy();
    int px0 = 0, py0 = 0, px1 = 0, py1 = 0;
    for (int a = a0;; a += 4) {
        if (a > a1) a = a1;
        const float t = (a + 90) * k, c = cosf(t), s = sinf(t);
        const int x0 = cx + lroundf(r * c), y0 = cy + lroundf(r * s);
        const int x1 = cx + lroundf(ir * c), y1 = cy + lroundf(ir * s);
        if (a != a0) {
            tft->fillTriangle(px0, py0, px1, py1, x0, y0, color);
            tft->fillTriangle(px1, py1, x0, y0, x1, y1, color);
        }
        px0 = x0, py0 = y0, px1 = x1, py1 = y1;
        if (a == a1) break;
    }
}

// Full ring, 2 px.
static void roundRing(int r, uint16_t color) {
    tft->drawCircle(rCx(), rCy(), r, color);
    tft->drawCircle(rCx(), rCy(), r - 1, color);
}

// One line centred on x, cut (and shrunk down to _fp) to fit the circle.
static void roundLine(
    const String &s, int x, int y, uint8_t size, uint16_t fg, uint16_t bg, int halfW = -1, bool shrink = true
) {
    String t = s;
    for (;;) {
        int hw = halfW >= 0 ? halfW : roundBandHalf(y, LH * size) - 6;
        int maxChars = 2 * hw / (LW * size);
        if (static_cast<int>(t.length()) <= maxChars || size <= _fp || !shrink) {
            if (maxChars < 1) return;
            if (static_cast<int>(t.length()) > maxChars) t = t.substring(0, maxChars);
            break;
        }
        size--;
    }
    tft->setTextSize(size);
    tft->setTextColor(fg, bg);
    tft->drawCentreString(t, x, y, 1);
}

// Word-wraps text into up to maxLines centred lines, each as wide as the
// circle allows at its own height. Returns the y below the last line.
static int
roundWrap(const String &s, int y, uint8_t size, uint16_t fg, uint16_t bg, int maxLines, int maxHalf = 9999) {
    String rest = s;
    rest.trim();
    const int lh = LH * size + 2;
    for (int line = 0; line < maxLines && rest.length() > 0; line++) {
        int hw = roundBandHalf(y, LH * size) - 6;
        if (hw > maxHalf) hw = maxHalf;
        int maxChars = 2 * hw / (LW * size);
        if (maxChars < 1) break;
        String part = rest;
        if (static_cast<int>(rest.length()) > maxChars) {
            int cut = maxChars;
            if (line < maxLines - 1) {
                for (int i = maxChars; i > 0; i--) {
                    if (rest[i] == ' ') {
                        cut = i;
                        break;
                    }
                }
            }
            part = rest.substring(0, cut);
            rest = rest.substring(cut);
            rest.trim();
        } else {
            rest = "";
        }
        tft->setTextSize(size);
        tft->setTextColor(fg, bg);
        tft->drawCentreString(part, rCx(), y, 1);
        y += lh;
    }
    return y;
}

void roundCentreLine(const String &s, int y, uint8_t size, uint16_t fg, uint16_t bg) {
    roundLine(s, rCx(), y, size, fg, bg);
}

void roundBackButton(uint16_t fg, uint16_t bg) {
    const int y = rTopH() - LH * _fp - 10;
    tft->fillRect(rCx() - rR() / 2, 0, rR(), rTopH(), bg);
    roundLine("< Back", rCx(), y, _fp, dimColor(fg), bg);
}

// Bottom band twin of the back button: a "Select" pill for screens (the bordered
// loopOptions box) that leave the bottom of the circle free.
bool roundSelectHit(int x, int y) {
    (void)x;
    return y > tftHeight - rTopH();
}

void roundSelectButton(uint16_t fg, uint16_t bg) {
    const int y = tftHeight - rTopH() + 8, h = LH * _fp + 8, hw = 4 * LW * _fp;
    tft->fillRect(rCx() - rR() / 2, tftHeight - rTopH(), rR(), rTopH(), bg);
    tft->fillRoundRect(rCx() - hw, y, 2 * hw, h, h / 2, fg);
    tft->setTextSize(_fp);
    tft->setTextColor(bg, fg);
    tft->drawCentreString("Select", rCx(), y + 4, 1);
}

void roundScreenFrame(uint16_t color) {
    tft->drawCircle(rCx(), rCy(), rR() - 2, color);
    tft->drawCircle(rCx(), rCy(), rR() - 3, color);
}

/***************************************************************************************
** Main menu: a dial. Items sit on a ring starting at 12 o'clock, clockwise like
** a knob turns; a segment on the rim points at the selection and the middle
** names and describes it. Tapping an item selects it, tapping it again or the
** middle runs it.
***************************************************************************************/
struct RoundDial {
    int n, br, rr, ci;
};

static RoundDial dialGeom(int n) {
    const int R = rR();
    int br = (5 * LW * _fp) / 2 + 6; // fits a 5-letter app icon
    int rr = R - br - 8;
    if (n > 1) {
        const float s = sinf(static_cast<float>(M_PI) / n);
        for (int pass = 0; pass < 2; pass++) {
            const int maxBr = static_cast<int>(rr * s) - 3;
            if (maxBr < br) br = maxBr;
            rr = R - br - 8;
        }
    }
    const int minBr = LH * _fp / 2 + 4;
    if (br < minBr) br = minBr;
    return {n, br, rr, rr - br - 8};
}

static void dialPos(const RoundDial &g, int i, int &x, int &y) {
    const float a = (-90.0f + 360.0f * i / g.n) * static_cast<float>(M_PI) / 180.0f;
    x = rCx() + static_cast<int>(lroundf(g.rr * cosf(a)));
    y = rCy() + static_cast<int>(lroundf(g.rr * sinf(a)));
}

static void drawDialItem(MenuOptions &o, const RoundDial &g, int i, bool sel) {
    int x, y;
    dialPos(g, i, x, y);
    const uint16_t c = o.active ? o.color : DARKGREY;
    tft->fillCircle(x, y, g.br + 4, BGCOLOR);
    if (sel) {
        tft->fillCircle(x, y, g.br, c);
        tft->drawCircle(x, y, g.br + 3, c);
    } else {
        tft->drawCircle(x, y, g.br, c);
        tft->drawCircle(x, y, g.br - 1, c);
    }
    const uint8_t size = static_cast<int>(o.name.length()) * LW * _fm <= 2 * g.br - 10 ? _fm : _fp;
    roundLine(o.name, x, y - LH * size / 2, size, sel ? BGCOLOR : c, sel ? c : BGCOLOR, g.br - 3);
    o.x = x - g.br;
    o.y = y - g.br;
    o.w = 2 * g.br;
    o.h = 2 * g.br;
}

static int dialSelected = -1;
static RoundDial dialLast = {0, 0, 0, 0};

bool roundMainMenuCenterHit(int x, int y) {
    const int dx = x - rCx(), dy = y - rCy();
    return dialLast.ci > 0 && dx * dx + dy * dy < dialLast.ci * dialLast.ci;
}

void roundDrawMainMenu(std::vector<MenuOptions> &opt, int index, bool full) {
    const int n = opt.size();
    const RoundDial g = dialGeom(n);
    const int R = rR(), cx = rCx(), cy = rCy();
    const uint16_t track = dimColor(dimColor(FGCOLOR));
    const int span = 180 / n - 3 > 4 ? 180 / n - 3 : 4;
    // Rim segment pointing at item i (drawArc angles: 180 = 12 o'clock).
    auto rimAt = [&](int i, uint16_t color) {
        const int ac = (i * 360 / n + 180) % 360;
        roundArc(R, R - 7, ac - span, ac + span, color);
        if (color == BGCOLOR) roundArc(R - 2, R - 3, ac - span, ac + span, track);
    };
    if (full || dialLast.n != n || dialSelected < 0 || dialSelected >= n) {
        tft->fillScreen(BGCOLOR);
        roundRing(R - 2, track);
        for (int i = 0; i < n; i++) drawDialItem(opt[i], g, i, i == index);
    } else if (dialSelected != index) {
        rimAt(dialSelected, BGCOLOR);
        drawDialItem(opt[dialSelected], g, dialSelected, false);
        drawDialItem(opt[index], g, index, true);
    }
    dialSelected = index;
    dialLast = g;
    const uint16_t c = opt[index].active ? opt[index].color : LIGHTGREY;
    rimAt(index, c);

    // Middle: title, selection name, description, status.
    const int ci = g.ci;
    tft->fillCircle(cx, cy, ci, BGCOLOR);
    roundLine(
        "Launcher " + String(LAUNCHER),
        cx,
        cy - ci * 7 / 10,
        _fp,
        dimColor(FGCOLOR),
        BGCOLOR,
        roundBandHalf(cy - ci * 7 / 10, LH * _fp) - (R - ci)
    );
    uint8_t s = _fg;
    while (s > _fp && static_cast<int>(opt[index].name.length()) * LW * s > 2 * ci - 16) s--;
    roundLine(opt[index].name, cx, cy - LH * s - 2, s, c, BGCOLOR, ci - 8);
    roundWrap(opt[index].text, cy + 8, _fp, FGCOLOR, BGCOLOR, 2, ci - 10);
    drawStatusIcons(true);
    tft->setTextSize(_fm);
}

// Status row (battery, wifi) for drawBatteryStatus()/drawWifiStatus(): low in
// the middle of the dial.
void roundStatusOrigin(int &bx, int &by) {
    const int ci = dialLast.ci > 0 ? dialLast.ci : rR() / 2;
    bx = rCx() + (4 * LW * _fp) / 2 - 17;
    by = rCy() + ci * 6 / 10;
}

/***************************************************************************************
** Lists (loopOptions without a border): a wheel. The selection stays on the
** centre row as a filled pill, neighbours fade with distance, each row is as
** wide as the circle at its height. The top band is Back, the bottom shows
** "n/total", and the right rim gets a scroll thumb on long lists.
***************************************************************************************/
Opt_Coord roundDrawOptions(
    int index, std::vector<Option> &opt, std::vector<MenuOptions> &t_menu, uint16_t fg, uint16_t bg, bool full
) {
    Opt_Coord coord;
    coord.fgcolor = fg;
    coord.bgcolor = bg;
    t_menu.clear();
    const int n = opt.size();
    if (n == 0) return coord;
    if (index < 0) index = 0;
    if (index >= n) index = n - 1;

    const int R = rR(), cx = rCx(), cy = rCy();
    const int rowH = LH * _fm + 10;
    const int topH = rTopH(), botH = R / 4;
    int rows = (tftHeight - topH - botH) / rowH;
    if (!(rows & 1)) rows--;
    if (rows < 1) rows = 1;
    const int half = rows / 2;
    const int listTop = cy - rowH / 2 - half * rowH;
    coord.boxX = 0;
    coord.boxY = listTop;
    coord.boxW = tftWidth;
    coord.boxH = rows * rowH;

    if (full) {
        tft->fillScreen(bg);
        roundBackButton(fg, bg);
    }
    MenuOptions esc("", "ESC", nullptr, true, false);
    esc.setCoords(cx - R / 2, 0, R, topH);
    t_menu.push_back(esc);

    for (int k = -half; k <= half; k++) {
        ALIVIATE_TASK;
        const int i = index + k;
        const int y = listTop + (k + half) * rowH;
        int hw = roundBandHalf(y, rowH) - 14;
        if (hw > R * 4 / 5) hw = R * 4 / 5;
        tft->fillRect(0, y, tftWidth, rowH, bg);
        if (i < 0 || i >= n || hw <= 0) continue;
        uint16_t c = opt[i].color == NO_COLOR ? fg : opt[i].color;
        const String &label = opt[i].label;
        const int ty = y + (rowH - LH * _fm) / 2;
        if (k == 0) {
            const int maxChars = (2 * hw - rowH) / (LW * _fm);
            tft->fillRoundRect(cx - hw, y + 1, 2 * hw, rowH - 2, (rowH - 2) / 2, c);
            tft->setTextSize(_fm);
            tft->setTextColor(bg, c);
            if (static_cast<int>(label.length()) < maxChars) {
                tft->drawCentreString(label, cx, ty, 1);
                coord.x = cx - label.length() * LW * _fm / 2;
            } else {
                coord.x = cx - hw + rowH / 2;
                tft->drawString(label.substring(0, maxChars - 1), coord.x, ty);
            }
            coord.y = ty;
            coord.size = maxChars;
            coord.fgcolor = bg;
            coord.bgcolor = c;
        } else {
            roundLine(label, cx, ty, _fm, (k == 1 || k == -1) ? c : dimColor(c), bg, hw, false);
        }
        MenuOptions item(String(i), "", nullptr, true, i == index);
        item.setCoords(cx - hw, y, 2 * hw, rowH);
        t_menu.push_back(item);
    }

    const int cntY = tftHeight - botH + 6;
    tft->fillRect(cx - R / 2, cntY, R, LH * _fp, bg);
    roundLine(String(index + 1) + "/" + String(n), cx, cntY, _fp, dimColor(fg), bg);

    if (n > rows) {                     // scroll thumb on the right rim (drawArc: 270 = 3 o'clock, clockwise)
        const int a0 = 235, sweep = 70; // 235 is the top of the rim segment, 305 the bottom
        int th = sweep * rows / n;
        if (th < 6) th = 6;
        const int pos = a0 + (sweep - th) * index / (n - 1); // first item at the top
        roundArc(R - 3, R - 8, a0 - 2, a0 + sweep + 2, bg);
        roundArc(R - 5, R - 6, a0, a0 + sweep, dimColor(dimColor(fg)));
        roundArc(R - 3, R - 8, pos, pos + th, fg);
    }
    tft->setTextSize(_fm);
    tft->display(false);
    return coord;
}

/***************************************************************************************
** Firmware version page: name, author, version and date centred, "Install"
** below, arrows on the rim and one dot per version at the bottom. Swipe or
** tap the sides to change version, tap the button to open its options.
***************************************************************************************/
void roundDisplayCurrentVersion(
    const String &name, const String &author, const String &version, const String &published_at,
    int versionIndex, int count
) {
    const int R = rR(), cx = rCx(), cy = rCy();
    tft->fillScreen(BGCOLOR);
    roundBackButton(FGCOLOR, BGCOLOR);

    int y = rTopH() + 2;
    y = roundWrap(name, y, _fm, FGCOLOR, BGCOLOR, 2);
    roundLine("by " + author, cx, y + 2, _fp, ALCOLOR, BGCOLOR);
    roundLine(version, cx, cy - LH * _fg / 2 + 6, _fg, ~BGCOLOR, BGCOLOR, R * 3 / 5);
    roundLine(published_at, cx, cy + LH * _fg / 2 + 12, _fp, dimColor(FGCOLOR), BGCOLOR);

    int bw, bh, bx, by;
    roundVersionButton(bx, by, bw, bh);
    tft->fillRoundRect(bx, by, bw, bh, bh / 2, ALCOLOR);
    roundLine("Options", cx, by + (bh - LH * _fm) / 2, _fm, BGCOLOR, ALCOLOR, bw / 2);

    if (count > 1) {
        tft->setTextSize(_fg);
        tft->setTextColor(FGCOLOR, BGCOLOR);
        tft->drawString("<", cx - R + 12, cy - LH * _fg / 2);
        tft->drawRightString(">", cx + R - 12, cy - LH * _fg / 2, 1);
        const int dotY = tftHeight - R / 5;
        if (count <= 12) {
            const int gap = 14, x0 = cx - (count - 1) * gap / 2;
            for (int i = 0; i < count; i++) {
                if (i == versionIndex) tft->fillCircle(x0 + i * gap, dotY, 4, ALCOLOR);
                else tft->drawCircle(x0 + i * gap, dotY, 3, dimColor(FGCOLOR));
            }
        } else {
            roundLine(
                String(versionIndex + 1) + "/" + String(count),
                cx,
                dotY - LH * _fp / 2,
                _fp,
                dimColor(FGCOLOR),
                BGCOLOR
            );
        }
    }
    tft->setTextSize(_fm);
    tft->display(false);
}

void roundVersionButton(int &x, int &y, int &w, int &h) {
    h = LH * _fm + 12;
    w = 9 * LW * _fm;
    x = rCx() - w / 2;
    y = rCy() + rR() * 2 / 5;
}

void roundVersionsTouch(int x, int y) {
    int bx, by, bw, bh;
    roundVersionButton(bx, by, bw, bh);
    if (roundBackHit(x, y)) EscPress = true;
    else if (x >= bx && x < bx + bw && y >= by && y < by + bh) SelPress = true;
    else if (x < rCx() - rR() / 2) PrevPress = true;
    else if (x > rCx() + rR() / 2) NextPress = true;
}

/***************************************************************************************
** Progress: a ring around the rim filling clockwise from 12 o'clock, the stage
** in the middle (red stripe) and the percentage under it.
***************************************************************************************/
void roundProgress(size_t progress, size_t total) {
    static int lastDeg = -1;
    static uint32_t lastDraw = 0;
    const int R = rR();
    const int deg = total ? static_cast<int>(360.0 * progress / total) : 0;
    if (progress == 0) {
        lastDeg = 0;
        tft->fillScreen(BGCOLOR);
        roundLine("-=Launcher=-", rCx(), rTopH() - LH * _fm, _fm, ALCOLOR, BGCOLOR);
        roundRing(R - 8, dimColor(dimColor(FGCOLOR)));
        const char *txt = prog_handler == 1   ? "Copying Data"
                          : prog_handler == 2 ? "Downloading"
                                              : "Installing FW";
        displayRedStripe(txt);
    } else if (progress < total && (deg == lastDeg || launcherMillis() - lastDraw < 80)) {
        wakeUpScreen();
        return;
    }
    lastDraw = launcherMillis();
    const uint16_t c = prog_handler == 1 ? ALCOLOR : FGCOLOR;
    if (deg > lastDeg) roundArc(R - 2, R - 14, 180 + lastDeg, 180 + deg, c);
    lastDeg = deg;
    const int py = rCy() + rR() / 3;
    tft->fillRect(rCx() - 3 * LW * _fm, py, 6 * LW * _fm, LH * _fm, BGCOLOR);
    roundLine(
        String(total ? static_cast<int>(100.0 * progress / total) : 0) + "%", rCx(), py, _fm, FGCOLOR, BGCOLOR
    );
    tft->display();
    wakeUpScreen();
}

/***************************************************************************************
** Boot shortcut cards: a row where the circle is wide enough, a third down.
***************************************************************************************/
void roundBootCardsArea(int row, int boxH, int &x, int &y, int &w) {
    y = rR() / 3 + row * (boxH + 2);
    const int hw = roundBandHalf(y, boxH) - 6;
    x = rCx() - hw;
    w = 2 * hw;
}

/***************************************************************************************
** Keyboard: the characters of one page sit on the ring, as on a rotary dial,
** with the actions (OK, delete, space, next page, cancel) at 6 o'clock between
** the two halves. The knob or Prev/Next walks the highlight and Sel types it;
** a tap on the ring types that character straight away and a tap in the middle
** types the highlighted one. The middle shows the title, the text so far and a
** big preview of the highlight, so the knob alone is enough.
***************************************************************************************/
namespace {
enum RoundKeyAction : char { RK_OK = 1, RK_DEL, RK_SPACE, RK_PAGE, RK_CANCEL };

const char *const kRoundKeyPages[] = {
    "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "0123456789.,-_@:/+=",
    "!\"#$%&'()*;<>?[\\]^`{|}~",
};
const char *const kRoundKeyPageNames[] = {"abc", "ABC", "123", "#+="};
const int kRoundKeyPageCount = 4;

struct RoundKeyboard {
    String text;
    int maxSize;
    String title;
    int page = 0;
    String slots; // one char per slot: a character, or a RoundKeyAction code
    int hl = 0;
    int cell = 0, rr = 0, ci = 0;

    void build() {
        const String chars = kRoundKeyPages[page];
        const int half = (chars.length() + 1) / 2;
        slots = chars.substring(0, half);
        slots += char(RK_OK);
        slots += char(RK_DEL);
        slots += char(RK_SPACE);
        slots += char(RK_PAGE);
        slots += char(RK_CANCEL);
        slots += chars.substring(half);
        cell = LH * _fm + 8;
        rr = rR() - cell / 2 - 6;
        ci = rr - cell / 2 - 6;
    }

    static bool isAction(char c) { return c >= RK_OK && c <= RK_CANCEL; }

    String label(char c, bool longForm) const {
        switch (c) {
            case RK_OK: return "OK";
            case RK_DEL: return longForm ? "Delete" : "<";
            case RK_SPACE: return longForm ? "Space" : "_";
            case RK_PAGE: return kRoundKeyPageNames[(page + 1) % kRoundKeyPageCount];
            case RK_CANCEL: return longForm ? "Cancel" : "x";
            default: return String(c);
        }
    }

    void slotPos(int i, int &x, int &y) const {
        const float a = (-90.0f + 360.0f * i / slots.length()) * static_cast<float>(M_PI) / 180.0f;
        x = rCx() + static_cast<int>(lroundf(rr * cosf(a)));
        y = rCy() + static_cast<int>(lroundf(rr * sinf(a)));
    }

    void drawSlot(int i) const {
        int x, y;
        slotPos(i, x, y);
        const char c = slots[i];
        const bool act = isAction(c), sel = i == hl;
        const uint16_t col = act ? ALCOLOR : FGCOLOR;
        const int r = cell / 2;
        const String l = label(c, false);
        const uint8_t size = static_cast<int>(l.length()) * LW * _fm <= 2 * r ? _fm : _fp;
        // A pill as wide as the label (at least a circle), so "123"/"#+=" fit.
        const int hw = max(r, static_cast<int>(l.length()) * LW * size / 2 + 5);
        tft->fillRoundRect(x - hw, y - r, 2 * hw, 2 * r, r, sel ? col : BGCOLOR);
        tft->setTextSize(size);
        tft->setTextColor(sel ? BGCOLOR : col, sel ? col : BGCOLOR);
        tft->drawCentreString(l, x, y - LH * size / 2, 1);
    }

    int fieldHalf() const {
        int hw = roundBandHalf(rCy() - ci / 2, ci / 2) - (rR() - ci) - 4;
        return hw;
    }

    void drawText() const {
        const int cx = rCx(), top = rCy() - ci * 45 / 100, lh = LH * _fm + 4;
        const int hw = fieldHalf();
        const int perLine = (2 * hw - 16) / (LW * _fm);
        tft->fillRoundRect(cx - hw, top, 2 * hw, 2 * lh + 10, 8, BGCOLOR);
        tft->drawRoundRect(cx - hw, top, 2 * hw, 2 * lh + 10, 8, dimColor(FGCOLOR));
        String shown = text + "_";
        if (perLine > 0 && static_cast<int>(shown.length()) > 2 * perLine)
            shown = shown.substring(shown.length() - 2 * perLine);
        tft->setTextSize(_fm);
        tft->setTextColor(~BGCOLOR, BGCOLOR);
        for (int line = 0; line < 2 && perLine > 0; line++) {
            const String part = shown.substring(line * perLine, (line + 1) * perLine);
            if (part.length()) tft->drawString(part, cx - hw + 8, top + 6 + line * lh);
        }
        const int cy2 = top + 2 * lh + 14;
        tft->fillRect(cx - hw, cy2, 2 * hw, LH * _fp, BGCOLOR);
        roundLine(String(text.length()) + "/" + String(maxSize), cx, cy2, _fp, dimColor(FGCOLOR), BGCOLOR);
    }

    void drawPreview() const {
        const char c = slots[hl];
        const String l = label(c, true);
        const int y0 = rCy() + ci * 22 / 100, h = LH * _fg * 2;
        const int hw = roundBandHalf(y0, h) - (rR() - ci) - 4;
        tft->fillRect(rCx() - hw, y0, 2 * hw, h, BGCOLOR);
        uint8_t size = isAction(c) ? _fg : _fg * 2;
        roundLine(l, rCx(), y0 + (h - LH * size) / 2, size, isAction(c) ? ALCOLOR : FGCOLOR, BGCOLOR, hw);
    }

    void drawAll() const {
        tft->fillScreen(BGCOLOR);
        for (int i = 0; i < static_cast<int>(slots.length()); i++) drawSlot(i);
        const int ty = rCy() - ci * 72 / 100;
        roundLine(
            title, rCx(), ty, _fp, dimColor(FGCOLOR), BGCOLOR, roundBandHalf(ty, LH * _fp) - (rR() - ci)
        );
        drawText();
        drawPreview();
    }

    void move(int to) {
        const int n = slots.length();
        const int old = hl;
        hl = (to % n + n) % n;
        drawSlot(old);
        drawSlot(hl);
        drawPreview();
    }

    // Returns true when the keyboard is done (OK or cancel).
    bool activate() {
        const char c = slots[hl];
        if (c == RK_OK) return true;
        if (c == RK_CANCEL) {
            text = KEY_ESCAPE; // same as generalKeyboard
            return true;
        }
        if (c == RK_PAGE) {
            page = (page + 1) % kRoundKeyPageCount;
            build();
            hl = slots.indexOf(char(RK_PAGE));
            drawAll();
            return false;
        }
        if (c == RK_DEL) {
            if (text.length()) text.remove(text.length() - 1);
        } else if (static_cast<int>(text.length()) < maxSize) {
            text += c == RK_SPACE ? ' ' : c;
            if (static_cast<int>(text.length()) >= maxSize) move(slots.indexOf(char(RK_OK)));
        }
        drawText();
        return false;
    }

    // Slot under a tap, -1 for the middle, -2 for neither.
    int hit(int x, int y) const {
        const float dx = x - rCx(), dy = y - rCy();
        const float d = sqrtf(dx * dx + dy * dy);
        if (d < ci) return -1;
        if (fabsf(d - rr) > cell) return -2;
        float a = atan2f(dy, dx) * 180.0f / static_cast<float>(M_PI) + 90.0f;
        if (a < 0) a += 360.0f;
        const int n = slots.length();
        return static_cast<int>(lroundf(a * n / 360.0f)) % n;
    }
};
} // namespace

String roundKeyboard(const String &text, int maxSize, const String &title) {
    RoundKeyboard kb;
    kb.text = text;
    kb.maxSize = maxSize;
    kb.title = title;
    kb.build();
    kb.drawAll();
    tft->display(false);
    resetGlobals();
    for (;;) {
        bool done = false, drew = false;
        if (touchPoint.pressed) {
            const int h = kb.hit(touchPoint.x, touchPoint.y);
            touchPoint.Clear();
            if (h >= 0) {
                kb.move(h);
                done = kb.activate();
                drew = true;
            } else if (h == -1) {
                done = kb.activate();
                drew = true;
            }
        }
        if (check(NextPress)) {
            kb.move(kb.hl + 1);
            drew = true;
        }
        if (check(PrevPress)) {
            kb.move(kb.hl - 1);
            drew = true;
        }
        if (check(SelPress)) {
            done = kb.activate();
            drew = true;
        }
        if (check(EscPress)) {
            kb.text = KEY_ESCAPE; // same as generalKeyboard
            done = true;
        }
        if (drew) tft->display(false);
        if (done) break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    tft->fillScreen(BGCOLOR);
    return kb.text;
}

#endif
