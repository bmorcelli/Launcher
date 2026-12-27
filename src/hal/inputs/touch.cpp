#include "touch.h"

#include "DisplayConfig.h" // displayConfig.width/height -- see panelSize() below
#include "globals.h"
#include "idf/launcher_platform.h"
#include "powerSave.h"

// The touch controller's coordinate range is the physical panel, full stop
// -- it has no notion of the footer bar main.cpp/settings.cpp carve out of
// tftHeight for the nav-hint strip (HAS_TOUCH && !HAS_TOUCH_NO_BORDER).
// Using tftWidth/tftHeight here (as this file used to, via caller-supplied
// parameters) silently shrank the touch-side height by that footer on every
// board with one, throwing off any MirrorX/MirrorY math by exactly that
// many pixels. displayConfig.width/height ("visible panel size, unrotated")
// is the board-fundamental constant that doesn't have this problem;
// swapping the two per rotation replicates the same swap main.cpp does for
// tftWidth/tftHeight, just without the footer subtraction.
static void panelSize(int16_t &w, int16_t &h) {
    if (rotation & 1) {
        w = displayConfig.height;
        h = displayConfig.width;
    } else {
        w = displayConfig.width;
        h = displayConfig.height;
    }
}

#if defined(TOUCH_CTRL_XPT2046)
#include "CYD28_TouchscreenR.h"
#include <SPI.h>
#ifndef CYD28_DISPLAY_HOR_RES_MAX
#define CYD28_DISPLAY_HOR_RES_MAX 320
#endif
#ifndef CYD28_DISPLAY_VER_RES_MAX
#define CYD28_DISPLAY_VER_RES_MAX 240
#endif
// Named `touch` (external linkage, not `static`) on purpose: settings.cpp's
// calibrateTouch()/loadTouchCalibration() (HAS_RESISTIVE_TOUCH) still do
// `extern CYD28_TouchR touch;` to reach the raw setTouch()/touched()/
// getPointRaw() calibration API, same as every un-migrated XPT2046 board's
// own interface.cpp used to provide. Keep this name until every
// TOUCH_CTRL_XPT2046 board is migrated and that calibration code is updated
// to go through a HAL entry point instead.
CYD28_TouchR touch(CYD28_DISPLAY_HOR_RES_MAX, CYD28_DISPLAY_VER_RES_MAX);

#elif defined(TOUCH_CTRL_GT911)
#include <TouchDrvGT911.hpp>
#include <Wire.h>
static TouchDrvGT911 touch;
static uint8_t touchLastRot = 0xFF;

// Drives RST through cfg.reset_cb when set (touch reset not a raw ESP32
// GPIO, e.g. behind an IO expander -- see DeviceTouch.reset_cb), else the
// raw pin_rst GPIO as before.
static void gt911WriteRst(const DeviceTouch &cfg, bool level) {
    if (cfg.reset_cb) cfg.reset_cb(level);
    else launcherGpioWrite(cfg.pin_rst, level);
}

static bool gt911ResetAndSync(const DeviceTouch &cfg, uint8_t i2c_addr) {
    if ((cfg.pin_rst < 0 && !cfg.reset_cb) || cfg.pin_irq < 0) return false;

    // Select the address during reset, then synchronize INT before the controller starts scanning.
    // 在复位期间选择地址，再同步 INT，使控制器开始触摸扫描。
    if (cfg.pin_rst >= 0) {
        gpio_hold_dis(static_cast<gpio_num_t>(cfg.pin_rst));
        launcherGpioOutput(cfg.pin_rst);
    }
    gpio_hold_dis(static_cast<gpio_num_t>(cfg.pin_irq));
    launcherGpioOutput(cfg.pin_irq);
    gt911WriteRst(cfg, LOW);
    launcherDelayMs(20);
    launcherGpioWrite(cfg.pin_irq, i2c_addr == 0x14 ? HIGH : LOW);
    launcherDelayMs(1);
    gt911WriteRst(cfg, HIGH);
    launcherDelayMs(10);
    launcherGpioWrite(cfg.pin_irq, LOW);
    launcherDelayMs(50);
    launcherGpioInput(cfg.pin_irq);
    launcherDelayMs(10);
    return true;
}

#elif defined(TOUCH_CTRL_CST8XX)
#include <TouchDrvCSTXXX.hpp>
#include <Wire.h>
static TouchDrvCSTXXX touch;
static uint8_t touchLastRot = 0xFF;

#elif defined(TOUCH_CTRL_FT6X36)
#include <TouchDrvFT6X36.hpp>
#include <Wire.h>
static TouchDrvFT6X36 touch;

#elif defined(TOUCH_CTRL_GT9895)
#include <TouchDrvGT9895.hpp>
#include <Wire.h>
static TouchDrvGT9895 touch;
static uint8_t touchLastRot = 0xFF;

#elif defined(TOUCH_CTRL_HI8561)
#include <TouchDrvHI8561.hpp>
#include <Wire.h>
static TouchDrvHI8561 touch;
static uint8_t touchLastRot = 0xFF;

#elif defined(TOUCH_CTRL_AXS5106L)
#include <Wire.h>
// AXS5106L (seeedstudio-esp32s3-touch-147). SensorLib has no driver for this
// chip and lib/SensorLib is a submodule, so the whole driver lives here -- it
// is one register read: a 14-byte report from 0x01, whose byte 1 is the touch
// count and whose points are 12-bit X/Y packed as low nibble + low byte.
// Coordinates come out in the panel's native (portrait) range already, so this
// reports them raw and rides the same host-side mirror/swap path as
// TOUCH_CTRL_FT6X36 instead of rotating them itself.
#define AXS5106L_ADDRESS 0x63
#define AXS5106L_DATA_REG 0x01
#define AXS5106L_REPORT_LEN 14

struct TouchDrvAXS5106L {
    TwoWire *wire = nullptr;
    int8_t irq = -1;
    uint32_t lastPoll = 0;

    bool readReport(uint8_t *buf) {
        if (!wire) return false;
        wire->beginTransmission(AXS5106L_ADDRESS);
        wire->write(AXS5106L_DATA_REG);
        if (wire->endTransmission() != 0) return false;
        if (wire->requestFrom((uint8_t)AXS5106L_ADDRESS, (size_t)AXS5106L_REPORT_LEN) < AXS5106L_REPORT_LEN)
            return false;
        for (uint8_t i = 0; i < AXS5106L_REPORT_LEN; ++i) buf[i] = (uint8_t)wire->read();
        return true;
    }

    bool getPoint(int16_t *x, int16_t *y, uint8_t) {
        // INT is an active-low hint only: some revisions of this module leave
        // it high even with a finger down, so a high INT only defers the read
        // to the ~60Hz poll below rather than skipping it (the vendor driver
        // falls back the same way).
        const uint32_t now = launcherMillis();
        if (irq >= 0 && launcherGpioRead(irq) != LOW && (uint32_t)(now - lastPoll) < 16) return false;
        lastPoll = now;

        uint8_t b[AXS5106L_REPORT_LEN];
        if (!readReport(b)) return false;
        if (b[1] == 0) return false; // no finger down
        *x = (int16_t)(((b[2] & 0x0F) << 8) | b[3]);
        *y = (int16_t)(((b[4] & 0x0F) << 8) | b[5]);
        return true;
    }

    void reset() {}
};
static TouchDrvAXS5106L touch;

#elif defined(TOUCH_CTRL_ST77922)
#include <Wire.h>
// ST77922 (lcdwiki-es3c35p). The touch block lives inside the display controller
// and is NOT FT6x36-compatible: register addresses are 16 bits wide (MSB first)
// and reads use a repeated start. SensorLib has no driver for it, so, like
// AXS5106L above, the whole driver lives here. Layout (from the vendor's
// esp_lcd_touch_st77922):
//   0x0010  info byte: bit 3 = "a coordinate report is available"
//   0x0014  8-byte report per touch: [valid:1|rsvd:1|x_h:6] x_l y_h y_l area intensity rsvd rsvd
// Coordinates are reported raw (panel-native portrait), so the host-side
// SwapXY/MirrorX/MirrorY path applies, same as FT6X36/AXS5106L.
#define ST77922_TOUCH_ADDRESS 0x55
#define ST77922_REG_FW_VERSION 0x0000
#define ST77922_REG_MAX_XY 0x0005 // max X (2 bytes), max Y (2 bytes), max touches (1 byte)
#define ST77922_REG_MAX_TOUCHES 0x0009
#define ST77922_MAX_TOUCHES 10 // upper bound for the on-stack report buffer
#define ST77922_REG_INFO 0x0010
#define ST77922_REG_REPORT 0x0014
#define ST77922_INFO_WITH_COORD 0x08
#define ST77922_REPORT_VALID 0x80

struct TouchDrvST77922 {
    TwoWire *wire = nullptr;
    int8_t irq = -1;
    uint8_t addr = ST77922_TOUCH_ADDRESS;
    uint32_t lastPoll = 0;

    bool readReg(uint16_t reg, uint8_t *buf, size_t len) {
        if (!wire) return false;
        wire->beginTransmission(addr);
        wire->write((uint8_t)(reg >> 8));
        wire->write((uint8_t)(reg & 0xFF));
        if (wire->endTransmission(false) != 0) return false; // repeated start, no STOP
        if (wire->requestFrom((uint8_t)addr, len) < len) return false;
        for (size_t i = 0; i < len; ++i) buf[i] = (uint8_t)wire->read();
        return true;
    }

    bool getPoint(int16_t *x, int16_t *y, uint8_t) {
        // INT is an active-low hint; poll at ~60Hz when it is not asserted so a
        // module that never pulls it low still works.
        const uint32_t now = launcherMillis();
        if (irq >= 0 && launcherGpioRead(irq) != LOW && (uint32_t)(now - lastPoll) < 16) return false;
        lastPoll = now;

        uint8_t info = 0;
        if (!readReg(ST77922_REG_INFO, &info, 1)) return false;
        if (!(info & ST77922_INFO_WITH_COORD)) return false;
        // Read the whole report block in one transfer, as the vendor driver does
        // (max-touches x 8 bytes): the controller does not refresh its report
        // buffer if only the first record is read, so a partial read leaves the
        // same stale point reported forever.
        uint8_t maxTouches = 0;
        if (!readReg(ST77922_REG_MAX_TOUCHES, &maxTouches, 1)) return false;
        if (maxTouches == 0 || maxTouches > ST77922_MAX_TOUCHES) maxTouches = ST77922_MAX_TOUCHES;
        uint8_t r[ST77922_MAX_TOUCHES * 8];
        if (!readReg(ST77922_REG_REPORT, r, (size_t)maxTouches * 8)) return false;
        int p = -1;
        for (uint8_t i = 0; i < maxTouches; ++i) {
            if (r[i * 8] & ST77922_REPORT_VALID) {
                p = i * 8;
                break;
            }
        }
        if (p < 0) return false;
        *x = (int16_t)(((r[p] & 0x3F) << 8) | r[p + 1]);
        *y = (int16_t)((r[p + 2] << 8) | r[p + 3]);
        return true;
    }

    void reset() {}
};
static TouchDrvST77922 touch;

#elif defined(TOUCH_CTRL_GT1151)
#include <Wire.h>
// GT1151 (espressif-korvo, ESP32-S3-LCD-EV-Board-SUB3). Same point registers
// as GT911, but SensorLib's GT911 probe insists on product ID 911 (this one
// reports "1158"), so the driver lives here. Layout (from Espressif's
// esp_lcd_touch_gt1151):
//   0x814E  status: bit 7 = sample ready, low nibble = touch count;
//           write 0 to release the buffer
//   0x814F  8-byte record per touch: id, x_l, x_h, y_l, y_h, size_l, size_h, rsvd
// Coordinates are panel-native, so the host-side swap/mirror path applies.
#define GT1151_ADDRESS 0x14
#define GT1151_REG_PRODUCT_ID 0x8140
#define GT1151_REG_STATUS 0x814E

struct TouchDrvGT1151 {
    TwoWire *wire = nullptr;
    uint8_t addr = GT1151_ADDRESS;

    bool readReg(uint16_t reg, uint8_t *buf, size_t len) {
        wire->beginTransmission(addr);
        wire->write((uint8_t)(reg >> 8));
        wire->write((uint8_t)(reg & 0xFF));
        if (wire->endTransmission(false) != 0) return false;
        if (wire->requestFrom((uint8_t)addr, len) < len) return false;
        for (size_t i = 0; i < len; ++i) buf[i] = (uint8_t)wire->read();
        return true;
    }

    void clearStatus() {
        wire->beginTransmission(addr);
        wire->write((uint8_t)(GT1151_REG_STATUS >> 8));
        wire->write((uint8_t)(GT1151_REG_STATUS & 0xFF));
        wire->write(0);
        wire->endTransmission();
    }

    bool getPoint(int16_t *x, int16_t *y, uint8_t) {
        uint8_t b[9];
        if (!readReg(GT1151_REG_STATUS, b, 1)) return false;
        // Bit 7 = a fresh sample is waiting; otherwise count/record are stale.
        // The chip republishes a tap's last frame once after the clear, so
        // callers should poll every cycle and debounce (see espressif-korvo).
        if (!(b[0] & 0x80)) return false;
        const uint8_t n = b[0] & 0x0F;
        if (n == 0 || n > 10) {
            if (b[0]) clearStatus();
            return false;
        }
        const bool ok = readReg(GT1151_REG_STATUS, b, sizeof(b));
        clearStatus();
        if (!ok) return false;
        *x = (int16_t)(b[2] | (b[3] << 8));
        *y = (int16_t)(b[4] | (b[5] << 8));
        return true;
    }

    void reset() {}
};
static TouchDrvGT1151 touch;

#elif defined(TOUCH_CTRL_SPD2010)
#include <Wire.h>
// SPD2010 (seeedstudio-watcher-w1a): the touch half of the display
// controller, fixed at 0x53. Not register-mapped: each access is a 2-byte
// address (or a 4-byte command) written in its own transaction, then a plain
// read. Every poll reads the status word at 0x0020 and walks the chip's state
// machine (from Espressif's esp_lcd_touch_spd2010): BIOS -> start CPU, CPU ->
// point mode + start, report pending -> read it at 0x0300, then drain and ack.
// Points are 12-bit, panel-native; weight 0 means the finger lifted. Reports
// only come while the finger moves, so a held finger keeps its last point
// until a lift report or 150ms of silence.
#define SPD2010_TOUCH_ADDRESS 0x53
#define SPD2010_TOUCH_PACKET 64 // 4-byte header + 10 points * 6

struct TouchDrvSPD2010 {
    TwoWire *wire = nullptr;
    uint32_t lastPoll = 0, lastReport = 0;
    bool down = false;
    int16_t lastX = 0, lastY = 0;

    bool send(const uint8_t *b, uint8_t len) {
        wire->beginTransmission(SPD2010_TOUCH_ADDRESS);
        wire->write(b, len);
        const bool ok = wire->endTransmission() == 0;
        delayMicroseconds(200);
        return ok;
    }

    bool cmd(uint8_t a, uint8_t c) {
        const uint8_t d[4] = {a, 0x00, c, 0x00};
        return send(d, 4);
    }

    bool read(uint8_t lo, uint8_t hi, uint8_t *buf, size_t len) {
        const uint8_t reg[2] = {lo, hi};
        if (!send(reg, 2)) return false;
        if (wire->requestFrom((uint8_t)SPD2010_TOUCH_ADDRESS, len) < len) return false;
        for (size_t i = 0; i < len; ++i) buf[i] = (uint8_t)wire->read();
        delayMicroseconds(200);
        return true;
    }

    void clearInt() { cmd(0x02, 0x01); }

    void poll() {
        uint8_t s[4];
        if (!read(0x20, 0x00, s, sizeof(s))) {
            static uint32_t e;
            if (launcherMillis() - e > 1000) { e = launcherMillis(); }
            return;
        }
        const uint16_t len = s[2] | (s[3] << 8);
        {
            static uint32_t last = 0xFFFFFFFF;
            uint32_t v = s[0] | s[1] << 8 | len << 16;
            if (v != last) { last = v; }
        }
        if (s[1] & 0x40) { // in BIOS
            clearInt();
            cmd(0x04, 0x01);      // CPU start
        } else if (s[1] & 0x20) { // in CPU, not reporting yet
            cmd(0x50, 0x00);      // point mode
            cmd(0x46, 0x00);      // touch start
            clearInt();
        } else if ((s[0] & 0x03) && len >= 5 && len <= SPD2010_TOUCH_PACKET) {
            uint8_t b[SPD2010_TOUCH_PACKET];
            if (!read(0x00, 0x03, b, len)) return;
            if ((s[0] & 0x01) && b[4] <= 0x0A && len >= 10) {
                lastReport = launcherMillis();
                down = b[8] != 0;
                lastX = (int16_t)(((b[7] & 0xF0) << 4) | b[5]);
                lastY = (int16_t)(((b[7] & 0x0F) << 8) | b[6]);
            }
            // Drain whatever else is queued, then ack (HDP status 0x82).
            for (uint8_t i = 0; i < 4; ++i) {
                uint8_t h[8];
                if (!read(0xFC, 0x02, h, sizeof(h))) break;
                if (h[5] == 0x82) {
                    clearInt();
                    break;
                }
                const uint16_t n = h[2] | (h[3] << 8);
                if (h[5] != 0x00 || n == 0 || n > SPD2010_TOUCH_PACKET) break;
                if (!read(0x00, 0x03, b, n)) break;
            }
        } else if (s[1] & 0x08) { // CPU running, nothing (or only aux) pending
            clearInt();
        }
    }

    bool getPoint(int16_t *x, int16_t *y, uint8_t) {
        const uint32_t now = launcherMillis();
        if ((uint32_t)(now - lastPoll) >= 16) {
            lastPoll = now;
            poll(); // may set lastReport later than now: compare against a fresh clock
            if (down && (uint32_t)(launcherMillis() - lastReport) > 150) down = false;
        }
        if (!down) return false;
        *x = lastX;
        *y = lastY;
        return true;
    }

    void reset() {}
};
static TouchDrvSPD2010 touch;
#endif

#if defined(TOUCH_CTRL_GT911) || defined(TOUCH_CTRL_CST8XX) || defined(TOUCH_CTRL_FT6X36) ||                 \
    defined(TOUCH_CTRL_GT9895) || defined(TOUCH_CTRL_HI8561) || defined(TOUCH_CTRL_AXS5106L) ||              \
    defined(TOUCH_CTRL_ST77922) || defined(TOUCH_CTRL_GT1151) || defined(TOUCH_CTRL_SPD2010)
#include <Wire.h>
static TwoWire &wireFor(const DeviceTouch &cfg) {
    return cfg.i2c_bus ? *static_cast<TwoWire *>(cfg.i2c_bus) : Wire;
}

// Pulses RST through cfg.reset_cb when the touch controller's reset line
// isn't a raw ESP32 GPIO (see DeviceTouch.reset_cb). No-op if unset -- the
// chip driver's own setPins()-based reset (raw pin_rst) handles that case.
static void touchResetPulse(const DeviceTouch &cfg) {
    if (!cfg.reset_cb) return;
    cfg.reset_cb(LOW);
    launcherDelayMs(10);
    cfg.reset_cb(HIGH);
    launcherDelayMs(50);
}
#endif

bool hal_touch_init(const DeviceTouch &cfg, uint8_t i2c_addr, bool xpt_shared_spi) {
#if defined(TOUCH_CTRL_XPT2046)
    (void)cfg;
    (void)i2c_addr;
    return xpt_shared_spi ? touch.begin(&SPI) : touch.begin();
#elif defined(TOUCH_CTRL_GT911)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    if (cfg.gt911_int_sync) {
        if (!gt911ResetAndSync(cfg, i2c_addr)) return false;

        // Preserve the synchronized state while SensorLib probes and reads the native resolution.
        // 在 SensorLib 探测芯片并读取原生分辨率期间保持已同步状态。
        touch.setPins(-1, -1);
        const bool ready = touch.begin(wireFor(cfg), i2c_addr);
        touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
        return ready;
    }
    // Not the int-sync path (no address-select dance needed): a reset_cb
    // still needs its own pulse here since SensorLib's begin() only knows
    // how to drive a raw pin_rst GPIO.
    if (cfg.reset_cb) {
        gt911WriteRst(cfg, LOW);
        launcherDelayMs(10);
        gt911WriteRst(cfg, HIGH);
        launcherDelayMs(50);
    }
    touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
    return touch.begin(wireFor(cfg), i2c_addr);
#elif defined(TOUCH_CTRL_CST8XX)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    touchResetPulse(cfg);
    touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
    if (cfg.cst8xx_model >= 0) touch.setTouchDrvModel(static_cast<TouchDrvType>(cfg.cst8xx_model));
    if (touch.begin(wireFor(cfg), i2c_addr, cfg.pin_sda, cfg.pin_scl)) return true;
    return touch.begin(wireFor(cfg), CST816_SLAVE_ADDRESS, cfg.pin_sda, cfg.pin_scl);
#elif defined(TOUCH_CTRL_FT6X36)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    touchResetPulse(cfg);
    touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
    // Most FT6X36-family boards answer on SensorLib's own default (0x38);
    // a few (e.g. the FT6336U on seeedstudio-sensecap) ship at 0x48 instead
    // -- try whatever the board passed in first, then fall back to the
    // family default so existing boards that never override it keep working.
    if (!touch.begin(wireFor(cfg), i2c_addr, cfg.pin_sda, cfg.pin_scl) &&
        !touch.begin(wireFor(cfg), FT6X36_SLAVE_ADDRESS, cfg.pin_sda, cfg.pin_scl))
        return false;
    launcherConsolePrintf("[FT6X36] model: %s\n", touch.getModelName());
    // hal_touch_read() polls (no IRQ line wired into the read path) -- every
    // SensorLib example for this chip calls this right after begin() for
    // that reason.
    touch.interruptPolling();
    return true;
#elif defined(TOUCH_CTRL_GT9895)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    touchResetPulse(cfg);
    touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
    if (!touch.begin(wireFor(cfg), i2c_addr, cfg.pin_sda, cfg.pin_scl)) return false;
    // Chip doesn't report its own native resolution -- only scale if the
    // board supplied one (see DeviceTouch.raw_width/raw_height).
    if (cfg.raw_width != 0 && cfg.raw_height != 0) touch.setResolution(cfg.raw_width, cfg.raw_height);
    return true;
#elif defined(TOUCH_CTRL_HI8561)
    (void)xpt_shared_spi;
    (void)i2c_addr; // fixed HI8561_SLAVE_ADDRESS, like FT6X36's fixed address
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    touchResetPulse(cfg);
    touch.setPins(cfg.reset_cb ? -1 : cfg.pin_rst, cfg.pin_irq);
    return touch.begin(wireFor(cfg), HI8561_SLAVE_ADDRESS, cfg.pin_sda, cfg.pin_scl);
#elif defined(TOUCH_CTRL_AXS5106L)
    (void)xpt_shared_spi;
    (void)i2c_addr; // fixed AXS5106L_ADDRESS, like FT6X36/HI8561's fixed address
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    // Boards whose touch RST is its own line still get the usual pulse; the
    // one board on this chip shares RST with the LCD and so leaves pin_rst at
    // -1, because pulsing it after the panel is up blanks the panel.
    touchResetPulse(cfg);
    if (cfg.pin_rst >= 0) {
        launcherGpioOutput(cfg.pin_rst);
        launcherGpioWrite(cfg.pin_rst, LOW);
        launcherDelayMs(200);
        launcherGpioWrite(cfg.pin_rst, HIGH);
        launcherDelayMs(300);
    }
    if (cfg.pin_irq >= 0) launcherGpioInputPullup(cfg.pin_irq);
    touch.wire = &wireFor(cfg);
    touch.irq = cfg.pin_irq;
    // Probe with a real register read: the chip doesn't ACK an empty write on
    // every revision, so beginTransmission/endTransmission alone would report
    // a working controller as missing.
    {
        uint8_t probe[AXS5106L_REPORT_LEN];
        return touch.readReport(probe);
    }
#elif defined(TOUCH_CTRL_ST77922)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    wireFor(cfg).setClock(400000);
    // The touch half of the ST77922 idles in reset on this board; the board's
    // _setup_gpio() releases that line (GPIO 48) before this runs, so pin_rst
    // stays -1 here and touchResetPulse() only handles an optional reset_cb.
    touchResetPulse(cfg);
    if (cfg.pin_irq >= 0) launcherGpioInputPullup(cfg.pin_irq);
    touch.wire = &wireFor(cfg);
    touch.irq = cfg.pin_irq;
    touch.addr = i2c_addr ? i2c_addr : ST77922_TOUCH_ADDRESS;
    // Probe with real register reads and report what the chip says about itself.
    {
        uint8_t ver = 0, info[5] = {0};
        if (!touch.readReg(ST77922_REG_FW_VERSION, &ver, 1) ||
            !touch.readReg(ST77922_REG_MAX_XY, info, sizeof(info))) {
            launcherConsolePrintf("[ST77922 touch] no answer at 0x%02X\n", touch.addr);
            return false;
        }
        launcherConsolePrintf(
            "[ST77922 touch] fw=%u maxX=%u maxY=%u maxTouches=%u\n",
            ver,
            (info[0] << 8) | info[1],
            (info[2] << 8) | info[3],
            info[4]
        );
        return true;
    }
#elif defined(TOUCH_CTRL_GT1151)
    (void)xpt_shared_spi;
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    touchResetPulse(cfg);
    touch.wire = &wireFor(cfg);
    // RST/INT may not be routed, so the strap address is unknown: try the
    // board's, then both Goodix defaults.
    const uint8_t addrs[] = {i2c_addr, GT1151_ADDRESS, 0x5D};
    for (uint8_t a : addrs) {
        uint8_t id[4];
        touch.addr = a;
        if (touch.readReg(GT1151_REG_PRODUCT_ID, id, sizeof(id))) {
            launcherConsolePrintf("[GT1151] id %.4s at 0x%02X\n", (const char *)id, a);
            return true;
        }
    }
    return false;
#elif defined(TOUCH_CTRL_SPD2010)
    (void)xpt_shared_spi;
    (void)i2c_addr; // fixed SPD2010_TOUCH_ADDRESS
    if (cfg.pin_sda >= 0 && cfg.pin_scl >= 0) wireFor(cfg).begin(cfg.pin_sda, cfg.pin_scl);
    // RST is shared with the panel (no separate line); only reset_cb applies.
    touchResetPulse(cfg);
    touch.wire = &wireFor(cfg);
    uint8_t s[4];
    return touch.read(0x20, 0x00, s, sizeof(s));
#else
    (void)cfg;
    (void)i2c_addr;
    (void)xpt_shared_spi;
    return false;
#endif
}

bool hal_touch_read(const DeviceTouch &cfg, LTouchPoint &out) {
#if defined(TOUCH_CTRL_XPT2046) || defined(TOUCH_CTRL_GT911) || defined(TOUCH_CTRL_CST8XX) ||                \
    defined(TOUCH_CTRL_FT6X36) || defined(TOUCH_CTRL_GT9895) || defined(TOUCH_CTRL_HI8561) ||                \
    defined(TOUCH_CTRL_AXS5106L) || defined(TOUCH_CTRL_ST77922) || defined(TOUCH_CTRL_GT1151) ||             \
    defined(TOUCH_CTRL_SPD2010)
    uint8_t r = rotation & 0x03;
    int16_t screenW, screenH;
    panelSize(screenW, screenH);
#endif

    // XPT2046/FT6X36/AXS5106L give a raw, unrotated point -- the mirror/swap
    // math below is applied on the host side. GT911/CST8xx hand rotation to
    // the driver itself instead (setSwapXY/setMirrorXY), see the other half of
    // this function.
#if defined(TOUCH_CTRL_XPT2046)
    if (!touch.touched()) return false;
    auto p = touch.getPointScaled();
    int16_t x = p.x, y = p.y;
#elif defined(TOUCH_CTRL_FT6X36) || defined(TOUCH_CTRL_AXS5106L) || defined(TOUCH_CTRL_ST77922) ||           \
    defined(TOUCH_CTRL_GT1151) || defined(TOUCH_CTRL_SPD2010)
    int16_t x = 0, y = 0;
    if (!touch.getPoint(&x, &y, 1)) return false;
#endif
#if defined(TOUCH_CTRL_XPT2046) || defined(TOUCH_CTRL_FT6X36) || defined(TOUCH_CTRL_AXS5106L) ||             \
    defined(TOUCH_CTRL_ST77922) || defined(TOUCH_CTRL_GT1151) || defined(TOUCH_CTRL_SPD2010)
    if (cfg.SwapXY[r]) {
        int16_t t = x;
        x = y;
        y = t;
    }
    if (cfg.MirrorX[r]) x = screenW - x;
    if (cfg.MirrorY[r]) y = screenH - y;
    out.x = x;
    out.y = y;
    out.pressed = true;
#if !defined(TOUCH_CTRL_XPT2046)
    touch.reset();
#endif
    return true;
#elif defined(TOUCH_CTRL_GT911) || defined(TOUCH_CTRL_CST8XX) || defined(TOUCH_CTRL_GT9895) ||               \
    defined(TOUCH_CTRL_HI8561)
    if (touchLastRot != r) {
#if defined(TOUCH_CTRL_GT9895) || defined(TOUCH_CTRL_GT911)
        // The digitizer grid may differ from the panel -- if the board gave
        // us its native resolution, use it to scale instead of just clamping
        // (see DeviceTouch.raw_width/raw_height). SensorLib swaps before it
        // scales, so the native size has to be swapped along.
        if (cfg.raw_width != 0 && cfg.raw_height != 0) {
            if (cfg.SwapXY[r]) touch.setResolution(cfg.raw_height, cfg.raw_width);
            else touch.setResolution(cfg.raw_width, cfg.raw_height);
            touch.setTargetResolution(screenW, screenH);
        } else touch.setMaxCoordinates(screenW, screenH);
#else
        touch.setMaxCoordinates(screenW, screenH);
#endif
        touch.setSwapXY(cfg.SwapXY[r]);
        touch.setMirrorXY(cfg.MirrorX[r], cfg.MirrorY[r]);
        touchLastRot = r;
    }
    int16_t x = 0, y = 0;
    if (!touch.getPoint(&x, &y, 1)) return false;
    out.x = x;
    out.y = y;
    out.pressed = true;
    touch.reset();
    return true;
#else
    (void)cfg;
    (void)out;
    return false;
#endif
}

bool hal_touch_read_raw(LTouchPoint &out) {
#if defined(TOUCH_CTRL_XPT2046)
    if (!touch.touched()) return false;
    auto p = touch.getPointScaled();
    out.x = p.x;
    out.y = p.y;
    out.pressed = true;
    return true;
#elif defined(TOUCH_CTRL_GT911) || defined(TOUCH_CTRL_CST8XX) || defined(TOUCH_CTRL_FT6X36) ||               \
    defined(TOUCH_CTRL_GT9895) || defined(TOUCH_CTRL_HI8561) || defined(TOUCH_CTRL_AXS5106L) ||              \
    defined(TOUCH_CTRL_ST77922) || defined(TOUCH_CTRL_GT1151) || defined(TOUCH_CTRL_SPD2010)
    int16_t x = 0, y = 0;
    if (!touch.getPoint(&x, &y, 1)) return false;
    out.x = x;
    out.y = y;
    out.pressed = true;
    touch.reset();
    return true;
#else
    (void)out;
    return false;
#endif
}

bool hal_touch_get_resolution(uint16_t &width, uint16_t &height) {
#if defined(TOUCH_CTRL_GT911) || defined(TOUCH_CTRL_CST8XX) || defined(TOUCH_CTRL_GT9895) ||                 \
    defined(TOUCH_CTRL_HI8561)
    width = touch.getResolutionX();
    height = touch.getResolutionY();
    return width != 0 && height != 0;
#else
    (void)width;
    (void)height;
    return false;
#endif
}

bool hal_touch_apply(const LTouchPoint &t, bool wakeUp) {
    if (wakeUp) {
        if (!wakeUpScreen()) AnyKeyPress = true;
        else return false;
    } else {
        AnyKeyPress = true;
    }

    // A footer touch is exactly one navigation key; publishing the point as well
    // could also hit whatever the next screen draws there.
    if (touchHeatMap(t)) return true;
    touchPoint.x = t.x;
    touchPoint.y = t.y;
    touchPoint.pressed = true;
    return true;
}

void hal_touch_set_home_button(int16_t x, int16_t y, void (*cb)(void *user_data), void *user_data) {
#if defined(TOUCH_CTRL_CST8XX) || defined(TOUCH_CTRL_GT911)
    touch.setCenterButtonCoordinate(x, y);
    touch.setHomeButtonCallback(cb, user_data);
#else
    (void)x;
    (void)y;
    (void)cb;
    (void)user_data;
#endif
}

void hal_touch_disable_auto_sleep() {
#if defined(TOUCH_CTRL_CST8XX)
    touch.disableAutoSleep();
#endif
}

void hal_touch_set_threshold(uint8_t value) {
#if defined(TOUCH_CTRL_FT6X36)
    touch.setThreshold(value);
#else
    (void)value;
#endif
}
