// Display management for NM-CYD-C5 (320x240)
#pragma once

#include <M5Unified.h>

enum class PorkchopMode : uint8_t;

// Display layout constants for NM-CYD-C5 320x240
#define DISPLAY_W 320
#define DISPLAY_H 240
#define TOP_BAR_H 16
#define BOTTOM_BAR_H 16
#define MAIN_H (DISPLAY_H - TOP_BAR_H - BOTTOM_BAR_H)

struct PorkTheme {
    const char* name;
    uint16_t fg;
    uint16_t bg;
};

enum class NoticeKind : uint8_t {
    REWARD,
    STATUS,
    WARNING,
    ERROR
};

enum class NoticeChannel : uint8_t {
    AUTO,
    TOAST,
    TOP_BAR
};

static const uint8_t THEME_COUNT = 15;
extern const PorkTheme THEMES[THEME_COUNT];

uint16_t getColorFG();
uint16_t getColorBG();

#define COLOR_BG getColorBG()
#define COLOR_FG getColorFG()
#define COLOR_ACCENT COLOR_FG
#define COLOR_WARNING COLOR_FG
#define COLOR_DANGER COLOR_FG
#define COLOR_SUCCESS COLOR_FG

class Display {
public:
    static void init();
    static void update();
    static void clear();

    static bool uploadInProgress;
    static uint8_t uploadProgress;
    static char uploadStatus[64];
    static uint32_t uploadStartTime;
    static void setUploadProgress(bool inProgress, uint8_t progress, const char* status);
    static void clearUploadProgress();
    static bool shouldShowUploadProgress();
    static void drawUploadProgress(M5Canvas& topBar);
    static void drawUploadProgressDirect();

    static void setTopBarMessage(const String& message, uint32_t durationMs = 0);
    static void setTopBarMessage(const char* message, uint32_t durationMs = 0);
    static void clearTopBarMessage();
    static void requestTopBarMessage(const char* message, uint32_t durationMs = 0);

    static M5Canvas& getTopBar() { return topBar; }
    static M5Canvas& getMain() { return mainCanvas; }
    static M5Canvas& getBottomBar() { return bottomBar; }

    static void pushAll();
    static void showBootSplash();
    static void showInfoBox(const String& title, const String& line1,
                           const String& line2 = "", bool blocking = true);
    static bool showConfirmBox(const String& title, const String& message);
    static void showProgress(const String& title, uint8_t percent);
    static void showProgress(const char* title, uint8_t percent);
    static void showToast(const String& message, uint32_t durationMs = 2000);
    static void showToast(const char* message, uint32_t durationMs = 2000);
    static void notify(NoticeKind kind, const String& message,
                       uint32_t durationMs = 0,
                       NoticeChannel channel = NoticeChannel::AUTO);
    static void showLevelUp(uint8_t oldLevel, uint8_t newLevel);

    static void drawPigSyncDeviceSelect(M5Canvas& canvas);
    static void showClassPromotion(const char* oldClass, const char* newClass);
    static void showChallenges();

    // LED effects (RGB GPIO 4,16,17)
    static void flashSiren(uint8_t cycles = 3);
    static void setLED(uint8_t r, uint8_t g, uint8_t b);

    static void showLoot(const String& ssid);

    static void setBottomOverlay(const String& message);
    static void clearBottomOverlay();

    static void setGPSStatus(bool hasFix);
    static void setWiFiStatus(bool connected);
    static void setMLStatus(bool active);

    static void resetDimTimer();
    static void updateDimming();
    static bool isDimmed() { return dimmed; }
    static void toggleScreenPower();
    static void setBrightness(uint8_t b);

    static bool takeScreenshot();
    static bool isSnapping() { return snapping; }

private:
    static M5Canvas topBar;
    static M5Canvas mainCanvas;
    static M5Canvas bottomBar;

    static bool gpsStatus;
    static bool wifiStatus;
    static bool mlStatus;

    static uint32_t lastActivityTime;
    static bool dimmed;
    static bool screenForcedOff;

    static bool snapping;

    static char toastMessage[160];
    static uint32_t toastStartTime;
    static uint32_t toastDurationMs;
    static bool toastActive;
    static char topBarMessage[96];
    static uint32_t topBarMessageStart;
    static uint32_t topBarMessageDuration;
    static bool topBarMessageTwoLineActive;

    static char bottomOverlay[96];
    static volatile bool pendingTopBarMessage;
    static char pendingTopBarMessageBuf[96];
    static uint32_t pendingTopBarDurationMs;

    static void drawTopBar();
    static void drawBottomBar();
    static void drawTopBarMessageTwoLineDirect();
    static void drawModeInfo(M5Canvas& canvas, PorkchopMode mode);
    static void drawSettingsScreen(M5Canvas& canvas);
    static void drawAboutScreen(M5Canvas& canvas);
    static void drawFileTransferScreen(M5Canvas& canvas);

public:
    static void onAboutEnterPressed();
    static void resetAboutState();
};
