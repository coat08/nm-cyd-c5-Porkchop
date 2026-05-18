#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <vector>

// ============================================================================
// NM-CYD-C5 Hardware Definitions
// ============================================================================
#define CYD_DISPLAY_W  320
#define CYD_DISPLAY_H  240
#define CYD_BL_PIN     25
#define CYD_LDR_PIN    34
#define CYD_SPEAKER_PIN 26
#define CYD_BOOT_PIN   0

// RGB LED (CYD: active LOW, common anode)
#define CYD_LED_R      4
#define CYD_LED_G      16
#define CYD_LED_B      17

// ============================================================================
// Display Compatibility: Wrap TFT_eSPI with M5.Display-like API
// ============================================================================
extern TFT_eSPI tft;

// Font aliases for M5GFX compatibility
namespace fonts {
    extern uint8_t Font0;
    extern uint8_t Font1;
    extern uint8_t Font2;
    extern uint8_t Font4;
    extern uint8_t Font6;
    extern uint8_t Font7;
    extern uint8_t Font8;
}

// ============================================================================
// M5Canvas → TFT_eSprite compatibility
// ============================================================================
class M5Canvas : public TFT_eSprite {
public:
    M5Canvas() : TFT_eSprite(&tft) {}
    explicit M5Canvas(TFT_eSprite* parent) : TFT_eSprite(parent) {}
    explicit M5Canvas(TFT_eSPI* t) : TFT_eSprite(t) {}

    void setColorDepth(uint8_t depth) {
        // TFT_eSprite color depth is set in createSprite
        // No-op for compatibility, depth is handled by createSprite
    }

    void setFont(const uint8_t* font) {
        // Map M5GFX font pointers to TFT_eSPI font indices.
        // Font0..Font8 are just sentinel addresses; use default GLCD font.
        (void)font;
        setTextFont(1);
    }

    // M5GFX uses different text datum enum values than TFT_eSPI
    // M5GFX: TL_DATUM=0, TC_DATUM=1, TR_DATUM=2, ML_DATUM=3, ... 
    // TFT_eSPI: same values! They're compatible.
};

// Text datum constants (compatible with both M5GFX and TFT_eSPI)
#define TL_DATUM    0
#define TC_DATUM    1
#define TR_DATUM    2
#define ML_DATUM    3
#define MC_DATUM    4
#define MR_DATUM    5
#define BL_DATUM    6
#define BC_DATUM    7
#define BR_DATUM    8
#define L_BASELINE  9
#define C_BASELINE  10
#define R_BASELINE  11

#define top_left        TL_DATUM
#define top_center      TC_DATUM
#define top_right       TR_DATUM
#define middle_left     ML_DATUM
#define middle_center   MC_DATUM
#define middle_right    MR_DATUM
#define bottom_left     BL_DATUM
#define bottom_center   BC_DATUM
#define bottom_right    BR_DATUM

// ============================================================================
// Power Management (CYD has no battery - provide stubs)
// ============================================================================
class PowerClass {
public:
    int getBatteryLevel() { return 100; }
    float getBatteryVoltage() { return 5.0f; }
    bool isCharging() {
        return false;  // NM-CYD-C5 has no battery charging detection
    }
    int getVBUSVoltage() { return 5000; }
};

// ============================================================================
// Speaker (use ledc on ESP32-C5)
// ============================================================================
class SpeakerClass {
public:
    void begin() {}
    void stop() {
        ledcWrite(CYD_SPEAKER_PIN, 0);
        ledcDetach(CYD_SPEAKER_PIN);
    }
    void tone(uint16_t freq, uint32_t duration) {
        if (freq == 0) {
            ledcWrite(CYD_SPEAKER_PIN, 0);
            return;
        }
        ledcDetach(CYD_SPEAKER_PIN);
        ledcAttach(CYD_SPEAKER_PIN, freq, 8);
        ledcWrite(CYD_SPEAKER_PIN, 128);
        if (duration > 0) {
            delay(duration);
            ledcWrite(CYD_SPEAKER_PIN, 0);
        }
    }
    bool isPlaying() { return false; }
};

// ============================================================================
// RTC (CYD has no external RTC - use ESP32 system time)
// ============================================================================
struct DateTime {
    struct Date {
        uint16_t year;
        uint8_t month;
        uint8_t day;
    } date;
    struct Time {
        uint8_t hours;
        uint8_t minutes;
        uint8_t seconds;
    } time;
};

class RtcClass {
public:
    DateTime getDateTime() {
        time_t now = time(nullptr);
        struct tm* t = gmtime(&now);
        DateTime dt;
        dt.date.year = t->tm_year + 1900;
        dt.date.month = t->tm_mon + 1;
        dt.date.day = t->tm_mday;
        dt.time.hours = t->tm_hour;
        dt.time.minutes = t->tm_min;
        dt.time.seconds = t->tm_sec;
        return dt;
    }
};

// ============================================================================
// IMU (CYD has no IMU)
// ============================================================================
class ImuClass {
public:
    bool begin() { return false; }
    void getAccel(float* ax, float* ay, float* az) {
        *ax = 0; *ay = 0; *az = 9.8f;
    }
};

// ============================================================================
// M5 Unified namespace
// ============================================================================
class M5Display {
public:
    TFT_eSPI& display = tft;

    void setRotation(uint8_t r) { tft.setRotation(r); }
    void setColorDepth(uint8_t) {}
    void fillScreen(uint16_t c) { tft.fillScreen(c); }
    void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { tft.fillRect(x, y, w, h, c); }
    void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { tft.drawRect(x, y, w, h, c); }
    void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { tft.drawCircle(x, y, r, c); }
    void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { tft.fillCircle(x, y, r, c); }
    void drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) { tft.drawTriangle(x0, y0, x1, y1, x2, y2, c); }
    void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) { tft.fillTriangle(x0, y0, x1, y1, x2, y2, c); }
    void drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { tft.drawRoundRect(x, y, w, h, r, c); }
    void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { tft.fillRoundRect(x, y, w, h, r, c); }
    void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t c) { tft.drawFastHLine(x, y, w, c); }
    void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t c) { tft.drawFastVLine(x, y, h, c); }
    void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c) { tft.drawLine(x0, y0, x1, y1, c); }
    void drawPixel(int32_t x, int32_t y, uint32_t c) { tft.drawPixel(x, y, c); }
    void drawString(const char* s, int32_t x, int32_t y) { tft.drawString(s, x, y); }
    void drawString(const String& s, int32_t x, int32_t y) { tft.drawString(s, x, y); }
    void setTextColor(uint16_t fg) { tft.setTextColor(fg); }
    void setTextColor(uint16_t fg, uint16_t bg) { tft.setTextColor(fg, bg); }
    void setTextSize(uint8_t s) { tft.setTextSize(s); }
    void setTextDatum(uint8_t d) { tft.setTextDatum(d); }
    void setCursor(int32_t x, int32_t y) { tft.setCursor(x, y); }
    void setFont(const void* f) { tft.setFreeFont((const GFXfont*)f); }
    void setFont(const uint8_t* f) { (void)f; tft.setTextFont(1); }
    void print(const char* s) { tft.print(s); }
    void println(const char* s) { tft.println(s); }
    int32_t textWidth(const char* s) { return tft.textWidth(s); }
    int32_t textWidth(const String& s) { return tft.textWidth(s); }
    void startWrite() { tft.startWrite(); }
    void endWrite() { tft.endWrite(); }
    void setBrightness(uint8_t b) {
        static bool bl_attached = false;
        if (!bl_attached) {
            ledcAttach(CYD_BL_PIN, 5000, 8);
            bl_attached = true;
        }
        ledcWrite(CYD_BL_PIN, b);
    }
    int32_t width() { return tft.width(); }
    int32_t height() { return tft.height(); }
    void readRectRGB(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t* data) {
        tft.readRectRGB(x, y, w, h, data);
    }
    void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data) {
        tft.pushImage(x, y, w, h, data);
    }
    void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t* data) {
        tft.pushImage(x, y, w, h, (uint16_t*)data);
    }
    uint8_t readcommand8(uint8_t cmd, uint32_t index = 0) {
        return tft.readcommand8(cmd, index);
    }
};

// ============================================================================
// Main M5 object
// ============================================================================
struct M5Config {
    uint8_t dummy;
};

class M5Manager {
public:
    M5Display Display;
    PowerClass Power;
    SpeakerClass Speaker;
    RtcClass Rtc;
    ImuClass Imu;

    M5Config config() { return M5Config(); }

    void begin() {
        begin(true);
    }

    void begin(bool enableLCD) {
        Serial.begin(115200);
        tft.init();
        tft.setRotation(1); // Landscape
        tft.fillScreen(TFT_BLACK);
        tft.setTextColor(TFT_WHITE, TFT_BLACK);
        tft.setTextSize(1);

        // Backlight PWM is set up on first setBrightness() call

        pinMode(CYD_BOOT_PIN, INPUT_PULLUP);
    }

    void update() {
        // No-op for CYD
    }

    int getBoard() { return 0; } // Not a Cardputer - disables ADV-only features
};

extern M5Manager M5;

// ============================================================================
// board_t constants (minimal)
// ============================================================================
namespace m5 {
    enum board_t : uint8_t {
        board_M5Cardputer = 30,
        board_M5CardputerADV = 32,
        board_M5StackCoreS3 = 33,
    };

    class Power_Class {
    public:
        enum is_charging_t : uint8_t {
            is_charging = 1,
            is_not_charging = 0,
            charge_unknown = 2
        };
    };
}
