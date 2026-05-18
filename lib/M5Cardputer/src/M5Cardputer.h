#pragma once

#include <Arduino.h>
#include <M5Unified.h>

// KEY_BACKSPACE is named KEY_BACKSP on ESP32-C5 Arduino core
#ifndef KEY_BACKSPACE
#define KEY_BACKSPACE KEY_BACKSP
#endif

// ============================================================================
// NM-CYD-C5 Input: Touch Screen (XPT2046) + G0 Button
// ============================================================================
// The CYD has no keyboard. Input comes from:
// 1. Touch screen (resistive, XPT2046) 
// 2. BOOT button (GPIO 0 / G0)
// 3. Touch provides directional/menu navigation

// Touch calibration values (calibrated per-device)
#define CYD_TOUCH_MIN_X 200
#define CYD_TOUCH_MAX_X 3800
#define CYD_TOUCH_MIN_Y 200
#define CYD_TOUCH_MAX_Y 3800

// Touch gesture detection thresholds
#define CYD_TOUCH_TAP_MAX_MS   800
#define CYD_TOUCH_DEBOUNCE_MS  80

// Keyboard key scancode aliases (mapped to CYD touch gestures)
#define KEY_ENTER  10
#define KEY_BACKSP 8
#define KEY_ESC    27
#define KEY_UP     11
#define KEY_DOWN   12
#define KEY_LEFT   13
#define KEY_RIGHT  14
#define KEY_SPACE  32
#define KEY_TAB    9

// ============================================================================
// Touch Input Manager (replaces keyboard)
// ============================================================================
class Keyboard_Class {
public:
    struct KeysState {
        String word;
        bool del;
        bool func;
        bool enter;
        char char_string[8];
    };
};

class CYDKeyboard {
public:
    CYDKeyboard() : _changed(false), _pressed(false), _lastTouchX(0), _lastTouchY(0),
                    _touchStartX(0), _touchStartY(0), _touchStartTime(0),
                    _lastTapTime(0), _lastKey(0), _inGesture(false),
                    _keyboardActive(false), _keyboardShift(false), _kbTouchX(-1), _kbTouchY(-1),
                    _rawTouchX(0), _rawTouchY(0), _rawStartX(0), _rawStartY(0) {
    }

    void update();
    bool isChange() { bool c = _changed; _changed = false; return c; }
    bool isPressed() { return _pressed; }
    bool isKeyPressed(char c) { return _lastKey == c; }
    void clearKeyState() { _changed = false; _pressed = false; _lastKey = 0; }

    Keyboard_Class::KeysState keysState() {
        Keyboard_Class::KeysState ks = {};
        ks.enter = (_lastKey == KEY_ENTER);
        ks.del = (_lastKey == KEY_BACKSP);
        if (_lastKey > 0) {
            ks.word = String((char)_lastKey);
            ks.char_string[0] = _lastKey;
            ks.char_string[1] = 0;
        }
        return ks;
    }

    static constexpr int ZONE_COLS = 3;
    static constexpr int ZONE_ROWS = 3;

    uint8_t getLastKey() { return _lastKey; }
    bool isKeyboardActive() { return _keyboardActive; }
    void activateKeyboard() { _keyboardActive = true; _keyboardShift = false; clearKeyState(); }
    void deactivateKeyboard() { _keyboardActive = false; clearKeyState(); }
    void drawKeyboard();

private:
    bool _changed;
    bool _pressed;
    int _lastTouchX, _lastTouchY;
    int _touchStartX, _touchStartY;
    uint32_t _touchStartTime;
    uint32_t _lastTapTime;
    uint8_t _lastKey;
    bool _inGesture;

    bool _keyboardActive;
    bool _keyboardShift;
    int _kbTouchX, _kbTouchY;
    uint16_t _rawTouchX, _rawTouchY;
    uint16_t _rawStartX, _rawStartY;

    void handleTap();
    uint8_t zoneToKey(int x, int y);
    bool readTouch(int& x, int& y);

    int kbKeyAt(int x, int y);
    bool kbHandleTouch(int x, int y);

    static constexpr int KB_Y0 = 18;
    static constexpr int KB_ROW_H = 42;
    static constexpr int KB_ROWS = 4;
    static constexpr int KB_ACTION_Y = 200;
    static constexpr int KB_ACTION_H = 36;
    static constexpr int KB_W = 320;
    static constexpr int KB_H = 240;

    static const char* KB_ROW_STRINGS[4];
};

// ============================================================================
// M5Cardputer API (touch-based input for CYD)
// ============================================================================
class M5CardputerClass {
public:
    CYDKeyboard Keyboard;
    M5Display& Display;

    M5CardputerClass() : Display(M5.Display) {}

    void begin(bool enableKeyboard = true) {
        M5.begin();
        pinMode(CYD_BOOT_PIN, INPUT_PULLUP);
    }

    void begin(M5Config cfg, bool enableKeyboard = true) {
        M5.begin();
        pinMode(CYD_BOOT_PIN, INPUT_PULLUP);
    }

    void update() {
        M5.update();
        Keyboard.update();

        // Check G0 button (GPIO 0 = BOOT button on CYD)
        static bool lastG0 = HIGH;
        bool g0 = digitalRead(CYD_BOOT_PIN);
        if (lastG0 == HIGH && g0 == LOW) {
            _lastG0Key = KEY_ENTER;
            _g0Pressed = true;
        } else if (lastG0 == LOW && g0 == HIGH) {
            _g0Pressed = false;
        }
        lastG0 = g0;
    }

    bool isG0Pressed() { bool p = _g0Pressed; _g0Pressed = false; return p; }
    uint8_t getG0Key() { uint8_t k = _lastG0Key; _lastG0Key = 0; return k; }

private:
    bool _g0Pressed;
    uint8_t _lastG0Key;
};

extern M5CardputerClass M5Cardputer;

// ============================================================================
// Touch ISR handler
// ============================================================================
// XPT2046 touch screen pins on NM-CYD-C5 (shared SPI bus):
//   CS:  GPIO 1
//   IRQ: GPIO 0 (shared with BOOT button!)
//   SPI: SCK=6, MISO=2, MOSI=7 (shared with display + SD)
#define TOUCH_CS_PIN 1
#define TOUCH_SPI_CLOCK 2500000

static bool touchCSInit = false;

static void initTouchCS() {
    if (!touchCSInit) {
        pinMode(TOUCH_CS_PIN, OUTPUT);
        digitalWrite(TOUCH_CS_PIN, HIGH);
        touchCSInit = true;
    }
}

static uint16_t readTouchADC(uint8_t cmd) {
    initTouchCS();
    tft.endWrite();  // Cleanly end any TFT transaction, deselect TFT
    SPIClass& tsi = tft.getSPIinstance();
    tsi.beginTransaction(SPISettings(TOUCH_SPI_CLOCK, MSBFIRST, SPI_MODE0));
    digitalWrite(TOUCH_CS_PIN, LOW);
    tsi.transfer(cmd);
    uint16_t val = tsi.transfer16(0);
    digitalWrite(TOUCH_CS_PIN, HIGH);
    tsi.endTransaction();
    return (val >> 3) & 0xFFF;
}

// Oversampled read: discard first sample, average remaining
static uint16_t readTouchADCOversampled(uint8_t cmd, int samples = 3) {
    uint32_t sum = 0;
    for (int i = 0; i < samples; i++) {
        uint16_t v = readTouchADC(cmd);
        if (i > 0) sum += v;
    }
    return sum / (samples - 1);
}

inline bool CYDKeyboard::readTouch(int& x, int& y) {
    uint16_t rawX = readTouchADCOversampled(0x90);
    uint16_t rawY = readTouchADCOversampled(0xD0);

    // Accept any non-extreme values (0 and 4095 mean not touched)
    if (rawX < 100 || rawY < 100 || rawX > 4000 || rawY > 4000) {
        return false;
    }

    _rawTouchX = rawX;
    _rawTouchY = rawY;

    // Map raw ADC to screen coords using full 12-bit range
    x = map(rawX, 200, 3800, 0, 320);
    y = map(rawY, 200, 3800, 0, 240);
    x = constrain(x, 0, 319);
    y = constrain(y, 0, 239);

    return true;
}

inline void CYDKeyboard::update() {
    int x, y;
    bool touching = readTouch(x, y);

    _changed = false;

    if (touching && !_inGesture) {
        _touchStartX = x;
        _touchStartY = y;
        _touchStartTime = millis();
        _rawStartX = _rawTouchX;
        _rawStartY = _rawTouchY;
        _inGesture = true;
    }

    if (_inGesture && !touching) {
        uint32_t elapsed = millis() - _touchStartTime;
        if (elapsed < CYD_TOUCH_TAP_MAX_MS) {
            _lastTouchX = _touchStartX;
            _lastTouchY = _touchStartY;
            handleTap();
        }
        _inGesture = false;
        _pressed = false;
    }
}

inline void CYDKeyboard::handleTap() {
    uint8_t key = zoneToKey(_lastTouchX, _lastTouchY);

    // Debounce: suppress repeated same-key taps within debounce window
    if (key == _lastKey && millis() - _lastTapTime < CYD_TOUCH_DEBOUNCE_MS) {
        return;
    }

    _lastKey = key;
    _lastTapTime = millis();
    _changed = true;
}

inline uint8_t CYDKeyboard::zoneToKey(int x, int y) {
    // 3-zone horizontal layout with corner overrides:
    //
    //   TOP-LEFT corner (x<107, y<60):  ESC — go back
    //   BOTTOM-RIGHT corner (x>213, y>180):  TAB — menu
    //   LEFT third  (x < 107):  UP   — scroll up / previous item
    //   CENTER third (107-213):  ENTER — select / confirm
    //   RIGHT third (x > 213):  DOWN  — scroll down / next item

    if (x < 107 && y > 180) return KEY_ESC;
    if (x > 213 && y < 60) return KEY_TAB;

    if (x < 107) return KEY_UP;
    if (x < 213) return KEY_ENTER;
    return KEY_DOWN;
}

extern M5CardputerClass M5Cardputer;
