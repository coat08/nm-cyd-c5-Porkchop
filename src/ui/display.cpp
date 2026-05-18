// Display management - NM-CYD-C5 (320x240, TFT_eSPI)

#include "display.h"
#include <M5Cardputer.h>
#include <SD.h>
#include <stdarg.h>
#include <time.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include "../core/porkchop.h"
#include "../core/config.h"
#include "../core/xp.h"
#include "../core/challenges.h"
#include "../audio/sfx.h"
#include "../build_info.h"
#include "../piglet/mood.h"
#include "../piglet/avatar.h"
#include "../piglet/weather.h"
#include "../modes/oink.h"
#include "../modes/donoham.h"
#include "../modes/warhog.h"
#include "../modes/piggyblues.h"
#include "../modes/spectrum.h"
#include "../modes/pigsync_client.h"
#include "../modes/pigsync_protocol.h"
#include "../modes/bacon.h"
#include "../modes/charging.h"
#include "../gps/gps.h"
#include "../web/fileserver.h"
#include "menu.h"
#include "settings_menu.h"
#include "captures_menu.h"
#include "crash_viewer.h"
#include "diagnostics_menu.h"
#include "achievements_menu.h"
#include "swine_stats.h"
#include "boar_bros_menu.h"
#include "../core/sd_layout.h"
#include "wigle_menu.h"
#include "unlockables_menu.h"
#include "bounty_status_menu.h"
#include "sd_format_menu.h"
#include "../core/heap_health.h"

const PorkTheme THEMES[THEME_COUNT] = {
    {"P1NK",      0xF92A, 0x0000},
    {"CYB3R",     0x07E0, 0x0000},
    {"PCMDR64",   0xDED5, 0x4A4A},
    {"MSD0SEXE",  0xFFE0, 0x001F},
    {"AMB3R",     0xFDA0, 0x0000},
    {"BL00D",     0xF800, 0x0000},
    {"GH0ST",     0xFFFF, 0x0000},
    {"N0STR0M0",  0x4A4A, 0x0000},
    {"PAP3R",     0x0000, 0xFFFF},
    {"BUBBLEGUM", 0x0000, 0xF92A},
    {"M1NT",      0x0000, 0x07E0},
    {"SUNBURN",   0x0000, 0xFDA0},
    {"L1TTL3M1XY", 0x0360, 0x95AA},
    {"B4NSH33",   0x27E0, 0x0000},
    {"M1XYL1TTL3", 0x95AA, 0x0360},
};

uint16_t getColorFG() {
    uint8_t idx = Config::personality().themeIndex;
    if (idx >= THEME_COUNT) idx = 0;
    return THEMES[idx].fg;
}

uint16_t getColorBG() {
    uint8_t idx = Config::personality().themeIndex;
    if (idx >= THEME_COUNT) idx = 0;
    return THEMES[idx].bg;
}

static void getSystemTimeString(char* out, size_t len) {
    if (!out || len == 0) return;
    time_t now = time(nullptr);
    if (now < 1600000000) {
        snprintf(out, len, "--:--");
        return;
    }
    int8_t tzOffset = Config::gps().timezoneOffset;
    now += (int32_t)tzOffset * 3600;
    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);
    snprintf(out, len, "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
}

static portMUX_TYPE displayMux = portMUX_INITIALIZER_UNLOCKED;

static void drawHeartIcon(M5Canvas& canvas, int x, int y, uint16_t color) {
    canvas.fillCircle(x + 2, y + 2, 2, color);
    canvas.fillCircle(x + 6, y + 2, 2, color);
    canvas.fillTriangle(x, y + 3, x + 8, y + 3, x + 4, y + 6, color);
}

static void drawTopBarHeapHealth(M5Canvas& topBar) {
    topBar.fillSprite(COLOR_FG);
    topBar.setTextColor(COLOR_BG);
    topBar.setTextSize(1);
    topBar.setTextDatum(top_left);

    char levelStr[8];
    snprintf(levelStr, sizeof(levelStr), "L%d", XP::getLevel());
    const char* title = XP::getTitle();

    const char* status = HeapHealth::isToastImproved() ? "HEALTH IMPROVED" : "HEALTH DROPPED";
    char msgBuf[48];
    snprintf(msgBuf, sizeof(msgBuf), "%s %c%u%%", status,
             HeapHealth::isToastImproved() ? '+' : '-', HeapHealth::getToastDelta());

    int levelW = topBar.textWidth(levelStr);
    int titleX = 2 + levelW + 4;

    const int heartW = 9;
    const int heartGap = 4;
    int heartX = DISPLAY_W - 2 - heartW;
    int msgRightX = heartX - heartGap;

    int maxTitleW = msgRightX - titleX - 6;
    if (maxTitleW < 0) maxTitleW = 0;

    int titleW = topBar.textWidth(title);
    if (titleW <= maxTitleW) {
        topBar.drawString(title, titleX, 3);
    } else {
        char titleBuf[24];
        size_t titleLen = strlen(title);
        if (titleLen > sizeof(titleBuf) - 3) titleLen = sizeof(titleBuf) - 3;
        size_t len = titleLen;
        while (len > 3) {
            memcpy(titleBuf, title, len);
            titleBuf[len] = '\0';
            if (topBar.textWidth(titleBuf) + topBar.textWidth("..") <= maxTitleW) break;
            len--;
        }
        if (len < titleLen) {
            strcpy(titleBuf + len, "..");
        }
        topBar.drawString(titleBuf, titleX, 3);
    }

    topBar.drawString(levelStr, 2, 3);
    topBar.setTextDatum(top_right);
    topBar.drawString(msgBuf, msgRightX, 3);
    drawHeartIcon(topBar, heartX, 3, COLOR_BG);
}

M5Canvas Display::topBar(&tft);
M5Canvas Display::mainCanvas(&tft);
M5Canvas Display::bottomBar(&tft);
bool Display::gpsStatus = false;
bool Display::wifiStatus = false;
bool Display::mlStatus = false;
uint32_t Display::lastActivityTime = 0;
bool Display::dimmed = false;
bool Display::screenForcedOff = false;
bool Display::snapping = false;
char Display::toastMessage[160] = {0};
uint32_t Display::toastStartTime = 0;
uint32_t Display::toastDurationMs = 2000;
bool Display::toastActive = false;
char Display::topBarMessage[96] = {0};
uint32_t Display::topBarMessageStart = 0;
uint32_t Display::topBarMessageDuration = 0;
bool Display::topBarMessageTwoLineActive = false;
char Display::bottomOverlay[96] = {0};
volatile bool Display::pendingTopBarMessage = false;
char Display::pendingTopBarMessageBuf[96] = {0};
uint32_t Display::pendingTopBarDurationMs = 0;

bool Display::uploadInProgress = false;
uint8_t Display::uploadProgress = 0;
char Display::uploadStatus[64] = {0};
uint32_t Display::uploadStartTime = 0;

static char lootSSID[20] = {0};

void Display::showLoot(const String& ssid) {
    if (ssid.length() == 0) {
        lootSSID[0] = '\0';
        return;
    }
    strncpy(lootSSID, ssid.c_str(), sizeof(lootSSID) - 1);
    lootSSID[sizeof(lootSSID) - 1] = '\0';
}

extern Porkchop porkchop;

void Display::init() {
    M5.Display.setRotation(1);

    M5.Display.fillScreen(COLOR_BG);
    M5.Display.setTextColor(COLOR_FG);

    topBar.createSprite(DISPLAY_W, TOP_BAR_H);
    mainCanvas.createSprite(DISPLAY_W, MAIN_H);
    bottomBar.createSprite(DISPLAY_W, BOTTOM_BAR_H);

    topBar.setTextSize(1);
    mainCanvas.setTextSize(1);
    bottomBar.setTextSize(1);

    lastActivityTime = millis();
    dimmed = false;
    screenForcedOff = false;

    Weather::init();

    Serial.println("[DISPLAY] Initialized (NM-CYD-C5, 320x240)");
}

void Display::setBrightness(uint8_t b) {
    static bool bl_attached = false;
    if (!bl_attached) {
        ledcAttach(CYD_BL_PIN, 5000, 8);
        bl_attached = true;
    }
    ledcWrite(CYD_BL_PIN, b);
}

void Display::update() {
    char pendingMsg[96];
    uint32_t pendingDuration = 0;
    bool hasPending = false;
    portENTER_CRITICAL(&displayMux);
    if (pendingTopBarMessage) {
        strncpy(pendingMsg, pendingTopBarMessageBuf, sizeof(pendingMsg) - 1);
        pendingMsg[sizeof(pendingMsg) - 1] = '\0';
        pendingDuration = pendingTopBarDurationMs;
        pendingTopBarMessage = false;
        hasPending = true;
    }
    portEXIT_CRITICAL(&displayMux);
    if (hasPending) {
        setTopBarMessage(pendingMsg, pendingDuration);
    }

    HeapHealth::update();
    updateDimming();

    bool barsHidden = SdFormatMenu::areBarsHidden() || ChargingMode::areBarsHidden();

    if (!barsHidden) {
        drawTopBar();
    } else {
        topBar.fillSprite(COLOR_BG);
        bottomBar.fillSprite(COLOR_BG);
    }

    PorkchopMode mode = porkchop.getMode();
    bool useAvatarWeather = (mode == PorkchopMode::IDLE ||
        mode == PorkchopMode::OINK_MODE ||
        mode == PorkchopMode::DNH_MODE ||
        mode == PorkchopMode::WARHOG_MODE ||
        mode == PorkchopMode::PIGGYBLUES_MODE ||
        mode == PorkchopMode::BACON_MODE);

    uint16_t bgColor = COLOR_BG;
    if (useAvatarWeather) {
        Weather::setMoodLevel(Mood::getEffectiveHappiness());
        Weather::update();
        Avatar::setThunderFlash(Weather::isThunderFlashing());
        bgColor = Weather::isThunderFlashing() ? COLOR_FG : COLOR_BG;
    } else {
        Avatar::setThunderFlash(false);
    }
    mainCanvas.fillSprite(bgColor);
    mainCanvas.setTextColor(COLOR_FG);
    mainCanvas.setTextDatum(TL_DATUM);
    mainCanvas.setFont(&fonts::Font0);

    switch (mode) {
        case PorkchopMode::IDLE:
            Avatar::draw(mainCanvas);
            Weather::drawClouds(mainCanvas, COLOR_FG);
            Weather::draw(mainCanvas, COLOR_FG, COLOR_BG);
            Mood::draw(mainCanvas);
            break;

        case PorkchopMode::OINK_MODE:
        case PorkchopMode::DNH_MODE:
        case PorkchopMode::WARHOG_MODE:
        case PorkchopMode::PIGGYBLUES_MODE:
            Avatar::draw(mainCanvas);
            Weather::drawClouds(mainCanvas, COLOR_FG);
            Weather::draw(mainCanvas, COLOR_FG, COLOR_BG);
            Mood::draw(mainCanvas);
            break;

        case PorkchopMode::PIGSYNC_DEVICE_SELECT:
            drawPigSyncDeviceSelect(mainCanvas);
            break;

        case PorkchopMode::SPECTRUM_MODE:
            SpectrumMode::draw(mainCanvas);
            break;

        case PorkchopMode::MENU:
            Menu::update();
            Menu::draw(mainCanvas);
            break;

        case PorkchopMode::SETTINGS:
            SettingsMenu::update();
            SettingsMenu::draw(mainCanvas);
            break;

        case PorkchopMode::CAPTURES:
            CapturesMenu::draw(mainCanvas);
            break;

        case PorkchopMode::ACHIEVEMENTS:
            AchievementsMenu::draw(mainCanvas);
            break;

        case PorkchopMode::ABOUT:
            drawAboutScreen(mainCanvas);
            break;

        case PorkchopMode::FILE_TRANSFER:
            drawFileTransferScreen(mainCanvas);
            break;

        case PorkchopMode::CRASH_VIEWER:
            CrashViewer::draw(mainCanvas);
            break;

        case PorkchopMode::DIAGNOSTICS:
            DiagnosticsMenu::draw(mainCanvas);
            break;

        case PorkchopMode::SWINE_STATS:
            SwineStats::draw(mainCanvas);
            break;

        case PorkchopMode::BOAR_BROS:
            BoarBrosMenu::draw(mainCanvas);
            break;

        case PorkchopMode::WIGLE_MENU:
            WigleMenu::draw(mainCanvas);
            break;

        case PorkchopMode::UNLOCKABLES:
            UnlockablesMenu::draw(mainCanvas);
            break;

        case PorkchopMode::BOUNTY_STATUS:
            BountyStatusMenu::draw(mainCanvas);
            break;

        case PorkchopMode::BACON_MODE:
            BaconMode::draw(mainCanvas);
            break;

        case PorkchopMode::SD_FORMAT:
            SdFormatMenu::draw(mainCanvas);
            break;

        case PorkchopMode::CHARGING:
            ChargingMode::draw(mainCanvas);
            break;
    }

    if (toastActive && (millis() - toastStartTime < toastDurationMs)) {
        int lineCount = 1;
        for (size_t i = 0; toastMessage[i] != '\0'; i++) {
            if (toastMessage[i] == '\n') lineCount++;
        }

        int lineH = 12;
        int boxW = DISPLAY_W - 40;
        int boxH = 12 + lineCount * lineH;
        int boxX = (DISPLAY_W - boxW) / 2;
        int boxY = (MAIN_H - boxH) / 2;

        mainCanvas.fillRoundRect(boxX - 2, boxY - 2, boxW + 4, boxH + 4, 8, COLOR_BG);
        mainCanvas.fillRoundRect(boxX, boxY, boxW, boxH, 8, COLOR_FG);

        mainCanvas.setTextColor(COLOR_BG, COLOR_FG);
        mainCanvas.setTextSize(1);
        mainCanvas.setFont(&fonts::Font0);
        mainCanvas.setTextDatum(TC_DATUM);

        char buf[128];
        if (sizeof(buf) > strlen(toastMessage)) {
            strncpy(buf, toastMessage, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';

            int y = boxY + 6;
            char* line = strtok(buf, "\n");
            while (line) {
                mainCanvas.drawString(line, DISPLAY_W / 2, y);
                y += lineH;
                line = strtok(nullptr, "\n");
            }
        }
        mainCanvas.setTextDatum(TL_DATUM);
    } else if (toastActive) {
        toastActive = false;
    }

    if (!barsHidden) {
        drawBottomBar();
    }
    pushAll();
}

void Display::requestTopBarMessage(const char* message, uint32_t durationMs) {
    if (!message) return;
    portENTER_CRITICAL(&displayMux);
    strncpy(pendingTopBarMessageBuf, message, sizeof(pendingTopBarMessageBuf) - 1);
    pendingTopBarMessageBuf[sizeof(pendingTopBarMessageBuf) - 1] = '\0';
    pendingTopBarDurationMs = durationMs;
    pendingTopBarMessage = true;
    portEXIT_CRITICAL(&displayMux);
}

void Display::clear() {
    topBar.fillSprite(COLOR_BG);
    mainCanvas.fillSprite(COLOR_BG);
    bottomBar.fillSprite(COLOR_BG);
    pushAll();
}

void Display::pushAll() {
    M5.Display.startWrite();
    topBar.pushSprite(0, 0);
    mainCanvas.pushSprite(0, TOP_BAR_H);
    bottomBar.pushSprite(0, DISPLAY_H - BOTTOM_BAR_H);
    M5.Display.endWrite();

    if (topBarMessageTwoLineActive) {
        drawTopBarMessageTwoLineDirect();
    }
}

void Display::drawTopBar() {
    topBarMessageTwoLineActive = false;

    if (topBarMessage[0] != '\0') {
        if (topBarMessageDuration > 0 && (millis() - topBarMessageStart) > topBarMessageDuration) {
            topBarMessage[0] = '\0';
        } else if (strchr(topBarMessage, '\n')) {
            topBarMessageTwoLineActive = true;
            topBar.fillSprite(COLOR_FG);
            return;
        }
    }

    // Standard top bar rendering follows...
    // Same logic as original but with DISPLAY_W=320, DISPLAY_H=240
    // Reference: original display.cpp lines 486-760
    // For brevity, copied below with dimension updates

    // Check for XP notification (5 sec after gain)
    static uint32_t xpNotificationTime = 0;
    static uint32_t lastXP = 0;
    uint32_t currentXP = XP::getXP();
    if (currentXP != lastXP) {
        xpNotificationTime = millis();
        lastXP = currentXP;
    }

    bool showXP = (xpNotificationTime > 0 && (millis() - xpNotificationTime) < 5000);

    // Draw health bar
    bool showHealth = HeapHealth::isWarningActive();
    if (showHealth) {
        drawTopBarHeapHealth(topBar);
        return;
    }

    topBar.fillSprite(COLOR_BG);

    static uint32_t lastBattCheck = 0;
    static int lastBattLevel = 100;

    if (millis() - lastBattCheck > 5000) {
        lastBattCheck = millis();
        lastBattLevel = M5.Power.getBatteryLevel();
    }

    char timeStr[6] = "--:--";
    getSystemTimeString(timeStr, sizeof(timeStr));

    char levelStr[8];
    snprintf(levelStr, sizeof(levelStr), "%s", XP::getTitle());
    char lvlNum[4];
    snprintf(lvlNum, sizeof(lvlNum), "L%d", XP::getLevel());

    topBar.setTextDatum(top_left);
    topBar.setTextColor(COLOR_FG, COLOR_BG);
    topBar.setTextSize(1);

    topBar.drawString(lvlNum, 2, 2);
    topBar.drawString(levelStr, 2 + topBar.textWidth(lvlNum) + 4, 2);

    // PWNED banner (shown for 60s after capture)
    static uint32_t pwnedTime = 0;
    if (lootSSID[0] != '\0') {
        if (pwnedTime == 0) pwnedTime = millis();
        if (millis() - pwnedTime < 60000) {
            char pwnedBuf[40];
            snprintf(pwnedBuf, sizeof(pwnedBuf), "PWNED: %.16s", lootSSID);
            topBar.setTextDatum(top_center);
            topBar.setTextColor(TFT_RED, COLOR_BG);
            topBar.drawString(pwnedBuf, DISPLAY_W / 2, 2);
            topBar.setTextColor(COLOR_FG, COLOR_BG);
        } else {
            lootSSID[0] = '\0';
            pwnedTime = 0;
        }
    }

    topBar.setTextDatum(top_right);
    topBar.drawString(timeStr, DISPLAY_W - 52, 2);

    // Battery
    int battW = 26;
    int battX = DISPLAY_W - 22;
    int battY = 4;
    int battH = 8;
    topBar.drawRect(battX, battY, battW, battH, COLOR_FG);
    topBar.drawFastVLine(battX + battW, battY + 2, 4, COLOR_FG);
    int fillW = (lastBattLevel * (battW - 2)) / 100;
    if (fillW > 0) topBar.fillRect(battX + 1, battY + 1, fillW, battH - 2, COLOR_FG);

    // GPS / WiFi / ML status dots
    int dotX = DISPLAY_W - 62;
    int dotY = 6;
    int dotR = 3;

    if (gpsStatus) { topBar.fillCircle(dotX, dotY, dotR, TFT_GREEN); }
    else { topBar.drawCircle(dotX, dotY, dotR, COLOR_FG); }
    dotX += 8;

    if (wifiStatus) { topBar.fillCircle(dotX, dotY, dotR, TFT_GREEN); }
    else { topBar.drawCircle(dotX, dotY, dotR, COLOR_FG); }
    dotX += 8;

    if (mlStatus) { topBar.fillCircle(dotX, dotY, dotR, TFT_GREEN); }
    else { topBar.drawCircle(dotX, dotY, dotR, COLOR_FG); }
}

void Display::drawBottomBar() {
    PorkchopMode mode = porkchop.getMode();

    if (mode == PorkchopMode::PIGSYNC_DEVICE_SELECT) {
        bottomBar.fillSprite(COLOR_BG);
        bottomBar.setTextColor(COLOR_FG);
    } else {
        bottomBar.fillSprite(COLOR_FG);
        bottomBar.setTextColor(COLOR_BG);
    }
    bottomBar.setTextSize(1);
    bottomBar.setTextDatum(top_left);

    if (bottomOverlay[0] != '\0') {
        bottomBar.setTextDatum(top_center);
        bottomBar.drawString(bottomOverlay, DISPLAY_W / 2, 3);
        return;
    }

    char statsBuf[96] = {0};
    const char* statsStr = "";
    bool showHealthBar = false;

    if (mode == PorkchopMode::WARHOG_MODE) {
        uint32_t unique = WarhogMode::getTotalNetworks();
        uint32_t saved = WarhogMode::getSavedCount();
        uint32_t distM = XP::getSession().distanceM;
        GPSData gps = GPS::getData();
        char buf[64];
        if (GPS::hasFix()) {
            if (distM >= 1000) {
                snprintf(buf, sizeof(buf), "U:%03lu S:%03lu D:%.1fKM [%.2f,%.2f]",
                         unique, saved, distM / 1000.0, gps.latitude, gps.longitude);
            } else {
                snprintf(buf, sizeof(buf), "U:%03lu S:%03lu D:%luM [%.2f,%.2f]",
                         unique, saved, distM, gps.latitude, gps.longitude);
            }
        } else {
            snprintf(buf, sizeof(buf), "U:%03lu S:%03lu D:%luM GPS:%02dSAT",
                     unique, saved, distM, gps.satellites);
        }
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::CAPTURES) {
        statsStr = CapturesMenu::getSelectedBSSID();
    } else if (mode == PorkchopMode::SETTINGS) {
        statsStr = SettingsMenu::getSelectedDescription();
    } else if (mode == PorkchopMode::MENU) {
        statsStr = Menu::getSelectedDescription();
    } else if (mode == PorkchopMode::CRASH_VIEWER) {
        CrashViewer::getStatusLine(statsBuf, sizeof(statsBuf));
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::DIAGNOSTICS) {
        statsStr = "[ENT]SAVE [R]WIFI [H]HEAP [G]GC";
    } else if (mode == PorkchopMode::SD_FORMAT) {
        statsStr = "ENTER=SELECT  BKSP=EXIT";
    } else if (mode == PorkchopMode::OINK_MODE) {
        uint16_t netCount = OinkMode::getNetworkCount();
        uint16_t hsCount = OinkMode::getCompleteHandshakeCount();
        uint32_t deauthCount = OinkMode::getDeauthCount();
        uint8_t channel = OinkMode::getChannel();
        uint16_t broCount = OinkMode::getExcludedCount();
        uint16_t filteredCount = OinkMode::getFilteredCount();
        bool locking = OinkMode::isLocking();
        char buf[64];

        if (locking) {
            const char* targetSSID = OinkMode::getTargetSSID();
            uint8_t clients = OinkMode::getTargetClientCount();
            bool hidden = OinkMode::isTargetHidden();
            if (hidden || targetSSID[0] == '\0') {
                snprintf(buf, sizeof(buf), "LOCK:[GHOST] C:%02d CH:%02d", clients, channel);
            } else {
                char ssidShort[19];
                strncpy(ssidShort, targetSSID, 18);
                ssidShort[18] = '\0';
                for (int i = 0; ssidShort[i]; i++) ssidShort[i] = toupper(ssidShort[i]);
                snprintf(buf, sizeof(buf), "LOCK:%s C:%02d CH:%02d", ssidShort, clients, channel);
            }
        } else {
            if (broCount > 0 && filteredCount > 0) {
                snprintf(buf, sizeof(buf), "N:%03d HS:%02d D:%04lu CH:%02d BRO:%02d F:%03d", netCount, hsCount, deauthCount, channel, broCount, filteredCount);
            } else if (broCount > 0) {
                snprintf(buf, sizeof(buf), "N:%03d HS:%02d D:%04lu CH:%02d BRO:%02d", netCount, hsCount, deauthCount, channel, broCount);
            } else if (filteredCount > 0) {
                snprintf(buf, sizeof(buf), "N:%03d HS:%02d D:%04lu CH:%02d F:%03d", netCount, hsCount, deauthCount, channel, filteredCount);
            } else {
                snprintf(buf, sizeof(buf), "N:%03d HS:%02d D:%04lu CH:%02d", netCount, hsCount, deauthCount, channel);
            }
        }
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::BACON_MODE) {
        uint32_t sessionTime = BaconMode::getSessionTime();
        char buf[64];
        snprintf(buf, sizeof(buf), "%02lu:%02lu USSID FATHERSHIP CH:06",
                sessionTime / 60, sessionTime % 60);
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::DNH_MODE) {
        uint16_t netCount = DoNoHamMode::getNetworkCount();
        uint16_t pmkidCount = DoNoHamMode::getPMKIDCount();
        uint16_t hsCount = DoNoHamMode::getHandshakeCount();
        uint8_t channel = DoNoHamMode::getCurrentChannel();
        char buf[48];
        snprintf(buf, sizeof(buf), "N:%03d P:%02d HS:%02d CH:%02d", netCount, pmkidCount, hsCount, channel);
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::PIGGYBLUES_MODE) {
        uint32_t total = PiggyBluesMode::getTotalPackets();
        uint32_t apple = PiggyBluesMode::getAppleCount();
        uint32_t android = PiggyBluesMode::getAndroidCount();
        uint32_t samsung = PiggyBluesMode::getSamsungCount();
        uint32_t windows = PiggyBluesMode::getWindowsCount();
        char buf[48];
        snprintf(buf, sizeof(buf), "TX:%lu A:%lu G:%lu S:%lu W:%lu", total, apple, android, samsung, windows);
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::SPECTRUM_MODE) {
        SpectrumMode::getSelectedInfo(statsBuf, sizeof(statsBuf));
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::BOAR_BROS) {
        statsStr = "[D] DELETE";
    } else if (mode == PorkchopMode::BOUNTY_STATUS) {
        BountyStatusMenu::getSelectedInfo(statsBuf, sizeof(statsBuf));
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::WIGLE_MENU) {
        WigleMenu::getSelectedInfo(statsBuf, sizeof(statsBuf));
        statsStr = statsBuf;
    } else if (mode == PorkchopMode::IDLE) {
        uint16_t netCount = porkchop.getNetworkCount();
        char buf[24];
        snprintf(buf, sizeof(buf), "N:%03d", netCount);
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
        showHealthBar = true;
    } else if (mode == PorkchopMode::PIGSYNC_DEVICE_SELECT) {
        statsStr = "ENTER=CALL UP/DN=SELECT ESC=EXIT";
    } else {
        uint16_t netCount = porkchop.getNetworkCount();
        char buf[32];
        snprintf(buf, sizeof(buf), "N:%03d", netCount);
        strncpy(statsBuf, buf, sizeof(statsBuf) - 1);
        statsBuf[sizeof(statsBuf) - 1] = '\0';
        statsStr = statsBuf;
        showHealthBar = true;
    }

    bottomBar.drawString(statsStr ? statsStr : "", 2, 3);

    if (showHealthBar) {
        int pct = HeapHealth::getDisplayPercent();
        const int barW = 80;
        const int barH = 6;
        const int barY = 4;
        const int gap = 4;
        int barX = (DISPLAY_W - barW) / 2;
        const int heartW = 9;
        int heartX = barX - gap - heartW;
        int heartY = 3;
        drawHeartIcon(bottomBar, heartX, heartY, COLOR_BG);
        bottomBar.drawRect(barX, barY, barW, barH, COLOR_BG);
        int fillW = (barW - 2) * pct / 100;
        if (fillW > 0) {
            bottomBar.fillRect(barX + 1, barY + 1, fillW, barH - 2, COLOR_BG);
        }
        char pctBuf[8];
        snprintf(pctBuf, sizeof(pctBuf), "%3d%%", pct);
        bottomBar.setTextDatum(top_left);
        bottomBar.drawString(pctBuf, barX + barW + gap, 3);
    }

    bottomBar.setTextDatum(top_right);
    if (mode == PorkchopMode::PIGSYNC_DEVICE_SELECT) {
        char chBuf[12];
        uint8_t ch = PigSyncMode::getDataChannel();
        snprintf(chBuf, sizeof(chBuf), "CH:%02d", ch);
        bottomBar.drawString(chBuf, DISPLAY_W - 2, 3);
    } else if (mode == PorkchopMode::MENU ||
               mode == PorkchopMode::SETTINGS ||
               mode == PorkchopMode::CAPTURES ||
               mode == PorkchopMode::ACHIEVEMENTS ||
               mode == PorkchopMode::ABOUT ||
               mode == PorkchopMode::FILE_TRANSFER ||
               mode == PorkchopMode::CRASH_VIEWER ||
               mode == PorkchopMode::DIAGNOSTICS ||
               mode == PorkchopMode::SWINE_STATS ||
               mode == PorkchopMode::BOAR_BROS ||
               mode == PorkchopMode::WIGLE_MENU ||
               mode == PorkchopMode::UNLOCKABLES ||
               mode == PorkchopMode::BOUNTY_STATUS ||
               mode == PorkchopMode::SD_FORMAT ||
               mode == PorkchopMode::OINK_MODE ||
               mode == PorkchopMode::DNH_MODE) {
    } else {
        uint32_t uptime = porkchop.getUptime();
        uint16_t mins = uptime / 60;
        uint16_t secs = uptime % 60;
        char uptimeBuf[12];
        snprintf(uptimeBuf, sizeof(uptimeBuf), "%u:%02u", mins, secs);
        bottomBar.drawString(uptimeBuf, DISPLAY_W - 2, 3);
    }
}

void Display::drawTopBarMessageTwoLineDirect() {
    M5.Display.startWrite();
    M5.Display.setTextColor(getColorBG(), getColorFG());
    M5.Display.setTextDatum(top_center);

    char line1[48], line2[48];
    line1[0] = line2[0] = '\0';
    char* newline = strchr(topBarMessage, '\n');
    if (newline) {
        size_t l1 = newline - topBarMessage;
        if (l1 > sizeof(line1) - 1) l1 = sizeof(line1) - 1;
        memcpy(line1, topBarMessage, l1);
        line1[l1] = '\0';
        strncpy(line2, newline + 1, sizeof(line2) - 1);
        line2[sizeof(line2) - 1] = '\0';
    }

    M5.Display.setFont(&fonts::Font0);
    M5.Display.setTextSize(1);
    if (line1[0]) M5.Display.drawString(line1, DISPLAY_W / 2, 2);
    if (line2[0]) M5.Display.drawString(line2, DISPLAY_W / 2, TOP_BAR_H / 2 + 2);
    M5.Display.endWrite();
}

void Display::showBootSplash() {
    M5.Display.fillScreen(COLOR_BG);
    M5.Display.setTextColor(COLOR_FG);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(4);
    M5.Display.drawString("OINK", DISPLAY_W / 2, DISPLAY_H / 2 - 20);
    M5.Display.drawString("OINK", DISPLAY_W / 2, DISPLAY_H / 2 + 20);
    SFX::play(SFX::BOOT);

    uint32_t start = millis();
    while ((millis() - start) < 800) { SFX::update(); delay(20); yield(); }

    M5.Display.fillScreen(COLOR_BG);
    M5.Display.setTextSize(3);
    M5.Display.drawString("MY NAME IS", DISPLAY_W / 2, DISPLAY_H / 2);
    start = millis();
    while ((millis() - start) < 800) { SFX::update(); delay(20); yield(); }

    M5.Display.fillScreen(COLOR_BG);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(3);
    M5.Display.drawString("PORKCHOP", DISPLAY_W / 2, DISPLAY_H / 2 - 15);
    M5.Display.setTextSize(1);
    M5.Display.drawString("BASICALLY YOU, BUT AS AN ASCII PIG.", DISPLAY_W / 2, DISPLAY_H / 2 + 20);
    M5.Display.drawString("IDENTITY CRISIS EDITION.", DISPLAY_W / 2, DISPLAY_H / 2 + 35);
    start = millis();
    while ((millis() - start) < 1200) { SFX::update(); delay(20); yield(); }

    const char* cs = Config::personality().callsign;
    if (cs[0] != '\0') {
        M5.Display.fillScreen(COLOR_BG);
        M5.Display.setTextDatum(middle_center);
        M5.Display.setTextSize(2);
        M5.Display.drawString("WELCOME BACK", DISPLAY_W / 2, DISPLAY_H / 2 - 15);
        M5.Display.setTextSize(3);
        M5.Display.drawString(cs, DISPLAY_W / 2, DISPLAY_H / 2 + 15);
        start = millis();
        while ((millis() - start) < 1000) { SFX::update(); delay(20); yield(); }
    }

    M5.Display.setTextDatum(top_left);
    M5.Display.setTextSize(1);
}

void Display::showProgress(const String& title, uint8_t percent) {
    showProgress(title.c_str(), percent);
}

void Display::showProgress(const char* title, uint8_t percent) {
    mainCanvas.fillSprite(COLOR_BG);
    mainCanvas.setTextColor(COLOR_FG);

    mainCanvas.setTextDatum(top_center);
    mainCanvas.setTextSize(2);
    mainCanvas.drawString(title ? title : "", DISPLAY_W / 2, 20);

    int barW = DISPLAY_W - 40;
    int barH = 10;
    int barX = 20;
    int barY = 50;
    mainCanvas.drawRoundRect(barX, barY, barW, barH, 3, COLOR_FG);
    if (percent > 0) {
        int fillW = (barW - 4) * percent / 100;
        if (fillW > 0) mainCanvas.fillRect(barX + 2, barY + 2, fillW, barH - 4, COLOR_FG);
    }

    char pct[8];
    snprintf(pct, sizeof(pct), "%d%%", percent);
    mainCanvas.setTextDatum(top_center);
    mainCanvas.setTextSize(1);
    mainCanvas.drawString(pct, DISPLAY_W / 2, barY + barH + 10);

    pushAll();
}

void Display::showInfoBox(const String& title, const String& line1,
                          const String& line2, bool blocking) {
    drawTopBar();
    mainCanvas.fillSprite(COLOR_BG);
    mainCanvas.setTextColor(COLOR_FG);
    mainCanvas.setTextDatum(top_center);

    int y = 10;
    mainCanvas.setTextSize(2);
    mainCanvas.drawString(title, DISPLAY_W / 2, y);
    y += 22;

    mainCanvas.setTextSize(1);
    mainCanvas.drawString(line1, DISPLAY_W / 2, y);
    y += 14;

    if (line2.length() > 0) {
        mainCanvas.drawString(line2, DISPLAY_W / 2, y);
        y += 14;
    }

    if (blocking) {
        mainCanvas.drawString("[ENTER to continue]", DISPLAY_W / 2, MAIN_H - 20);
        pushAll();

        uint32_t lastUpdate = millis();
        while (true) {
            M5Cardputer.update();
            if (M5Cardputer.Keyboard.isChange()) {
                auto keys = M5Cardputer.Keyboard.keysState();
                if (keys.enter) break;
            }
            if (M5Cardputer.isG0Pressed()) break;
            if (millis() - lastUpdate > 50) {
                SFX::update();
                lastUpdate = millis();
            }
            delay(20);
            yield();
        }
    } else {
        pushAll();
    }
}

bool Display::showConfirmBox(const String& title, const String& message) {
    drawTopBar();
    mainCanvas.fillSprite(COLOR_BG);
    mainCanvas.setTextColor(COLOR_FG);
    mainCanvas.setTextDatum(top_center);

    mainCanvas.setTextSize(2);
    mainCanvas.drawString(title, DISPLAY_W / 2, 10);

    mainCanvas.setTextSize(1);
    mainCanvas.drawString(message, DISPLAY_W / 2, 40);

    mainCanvas.drawString("[Y]es / [N]o", DISPLAY_W / 2, MAIN_H - 20);
    pushAll();

    while (true) {
        M5Cardputer.update();
        if (M5Cardputer.Keyboard.isChange()) {
            auto keys = M5Cardputer.Keyboard.keysState();
            if (keys.enter) return true;
            if (M5Cardputer.Keyboard.isKeyPressed('y') || M5Cardputer.Keyboard.isKeyPressed('Y')) return true;
            if (M5Cardputer.Keyboard.isKeyPressed('n') || M5Cardputer.Keyboard.isKeyPressed('N') ||
                M5Cardputer.Keyboard.isKeyPressed(KEY_BACKSPACE)) return false;
        }
        if (M5Cardputer.isG0Pressed()) return true;
        SFX::update();
        delay(20);
        yield();
    }
}

void Display::showToast(const String& message, uint32_t durationMs) {
    showToast(message.c_str(), durationMs);
}

void Display::showToast(const char* message, uint32_t durationMs) {
    if (!message) return;
    strncpy(toastMessage, message, sizeof(toastMessage) - 1);
    toastMessage[sizeof(toastMessage) - 1] = '\0';
    toastStartTime = millis();
    toastDurationMs = durationMs;
    toastActive = true;
}

void Display::notify(NoticeKind kind, const String& message,
                     uint32_t durationMs, NoticeChannel channel) {
    if (channel == NoticeChannel::TOAST || channel == NoticeChannel::AUTO) {
        showToast(message, durationMs > 0 ? durationMs : 3000);
    } else {
        setTopBarMessage(message, durationMs > 0 ? durationMs : 3000);
    }
}

void Display::showLevelUp(uint8_t oldLevel, uint8_t newLevel) {
    for (int i = 0; i < 4; i++) {
        mainCanvas.fillSprite(COLOR_BG);
        mainCanvas.setTextColor(COLOR_FG);
        mainCanvas.setTextDatum(middle_center);
        mainCanvas.setTextSize(3);
        char buf[32];
        snprintf(buf, sizeof(buf), "L%d -> L%d!", oldLevel, newLevel);
        mainCanvas.drawString(buf, DISPLAY_W / 2, MAIN_H / 2);
        pushAll();
        delay(300);
        mainCanvas.fillSprite(COLOR_BG);
        pushAll();
        delay(150);
    }
    showToast("LEVEL UP!", 3000);
}

void Display::drawPigSyncDeviceSelect(M5Canvas& canvas) {
    canvas.fillSprite(COLOR_BG);
    canvas.setTextColor(COLOR_FG);
    canvas.setTextDatum(top_center);
    canvas.setTextSize(2);
    canvas.drawString("PIGSYNC", DISPLAY_W / 2, 5);
    canvas.setTextSize(1);
    canvas.drawString("Searching for Sirloin...", DISPLAY_W / 2, 30);
}

void Display::showClassPromotion(const char* oldClass, const char* newClass) {
    mainCanvas.fillSprite(COLOR_FG);
    mainCanvas.setTextColor(COLOR_BG);
    mainCanvas.setTextDatum(middle_center);
    mainCanvas.setTextSize(2);
    mainCanvas.drawString("PROMOTION!", DISPLAY_W / 2, MAIN_H / 2 - 30);
    mainCanvas.setTextSize(1);
    char buf[64];
    snprintf(buf, sizeof(buf), "%s ->", oldClass);
    mainCanvas.drawString(buf, DISPLAY_W / 2, MAIN_H / 2);
    snprintf(buf, sizeof(buf), "%s!", newClass);
    mainCanvas.drawString(buf, DISPLAY_W / 2, MAIN_H / 2 + 16);
    pushAll();
    delay(2000);
}

void Display::showChallenges() {
    drawTopBar();
    mainCanvas.fillSprite(COLOR_BG);
    mainCanvas.setTextColor(COLOR_FG);
    mainCanvas.setTextDatum(top_center);
    mainCanvas.setTextSize(2);
    mainCanvas.drawString("PIG DEMANDS", DISPLAY_W / 2, 5);

    Challenges::draw(mainCanvas);

    mainCanvas.setTextSize(1);
    mainCanvas.drawString("[ENTER/ESC to close]", DISPLAY_W / 2, MAIN_H - 12);
    pushAll();

    uint32_t lastUpdate = millis();
    while (true) {
        M5Cardputer.update();
        if (M5Cardputer.Keyboard.isChange()) {
            auto keys = M5Cardputer.Keyboard.keysState();
            if (keys.enter || M5Cardputer.Keyboard.isKeyPressed(KEY_BACKSPACE)) break;
        }
        if (M5Cardputer.isG0Pressed()) break;
        if (millis() - lastUpdate > 50) {
            SFX::update();
            lastUpdate = millis();
        }
        delay(20);
        yield();
    }
}

void Display::flashSiren(uint8_t cycles) {
    // RGB LED on CYD: active LOW, common anode
    for (int i = 0; i < cycles; i++) {
        digitalWrite(CYD_LED_R, LOW);
        digitalWrite(CYD_LED_G, HIGH);
        digitalWrite(CYD_LED_B, HIGH);
        delay(100);
        digitalWrite(CYD_LED_R, HIGH);
        digitalWrite(CYD_LED_G, HIGH);
        digitalWrite(CYD_LED_B, LOW);
        delay(100);
    }
    digitalWrite(CYD_LED_R, HIGH);
    digitalWrite(CYD_LED_G, HIGH);
    digitalWrite(CYD_LED_B, HIGH);
}

void Display::setLED(uint8_t r, uint8_t g, uint8_t b) {
    // Active LOW: invert
    digitalWrite(CYD_LED_R, r > 0 ? LOW : HIGH);
    digitalWrite(CYD_LED_G, g > 0 ? LOW : HIGH);
    digitalWrite(CYD_LED_B, b > 0 ? LOW : HIGH);
}

void Display::setTopBarMessage(const String& message, uint32_t durationMs) {
    setTopBarMessage(message.c_str(), durationMs);
}

void Display::setTopBarMessage(const char* message, uint32_t durationMs) {
    if (!message) return;
    strncpy(topBarMessage, message, sizeof(topBarMessage) - 1);
    topBarMessage[sizeof(topBarMessage) - 1] = '\0';
    topBarMessageStart = millis();
    topBarMessageDuration = durationMs;
}

void Display::clearTopBarMessage() {
    topBarMessage[0] = '\0';
    topBarMessageDuration = 0;
}

void Display::setUploadProgress(bool inProgress, uint8_t progress, const char* status) {
    uploadInProgress = inProgress;
    uploadProgress = progress;
    if (status) {
        strncpy(uploadStatus, status, sizeof(uploadStatus) - 1);
        uploadStatus[sizeof(uploadStatus) - 1] = '\0';
    }
}

void Display::clearUploadProgress() {
    uploadInProgress = false;
    uploadProgress = 0;
    uploadStatus[0] = '\0';
}

bool Display::shouldShowUploadProgress() {
    return uploadInProgress;
}

void Display::drawUploadProgress(M5Canvas& topBar) {
    (void)topBar;
    drawUploadProgressDirect();
}

void Display::drawUploadProgressDirect() {
    M5.Display.startWrite();
    M5.Display.setTextDatum(top_left);
    M5.Display.setTextColor(TFT_WHITE, COLOR_BG);
    M5.Display.setTextSize(1);
    M5.Display.drawString(uploadStatus, 2, TOP_BAR_H + 2);

    int barW = DISPLAY_W - 4;
    int barH = 6;
    int barY = TOP_BAR_H + 14;
    M5.Display.drawRoundRect(2, barY, barW, barH, 2, TFT_WHITE);
    if (uploadProgress > 0) {
        int fillW = (barW - 4) * uploadProgress / 100;
        if (fillW > 0) M5.Display.fillRect(4, barY + 2, fillW, barH - 4, TFT_GREEN);
    }
    M5.Display.endWrite();
}

void Display::setBottomOverlay(const String& message) {
    strncpy(bottomOverlay, message.c_str(), sizeof(bottomOverlay) - 1);
    bottomOverlay[sizeof(bottomOverlay) - 1] = '\0';
}

void Display::clearBottomOverlay() {
    bottomOverlay[0] = '\0';
}

void Display::setGPSStatus(bool hasFix) { gpsStatus = hasFix; }
void Display::setWiFiStatus(bool connected) { wifiStatus = connected; }
void Display::setMLStatus(bool active) { mlStatus = active; }

void Display::resetDimTimer() {
    lastActivityTime = millis();
    if (dimmed) {
        dimmed = false;
        uint8_t b = Config::personality().brightness * 255 / 100;
        setBrightness(b);
    }
}

void Display::updateDimming() {
    if (screenForcedOff) {
        setBrightness(0);
        return;
    }

    uint16_t timeout = Config::personality().dimTimeout;
    if (timeout == 0) return;

    if (!dimmed && (millis() - lastActivityTime) > (uint32_t)timeout * 1000) {
        dimmed = true;
        uint8_t dimLevel = Config::personality().dimLevel;
        uint8_t b = dimLevel * 255 / 100;
        setBrightness(b);
    }
}

void Display::toggleScreenPower() {
    if (screenForcedOff) {
        screenForcedOff = false;
        uint8_t b = Config::personality().brightness * 255 / 100;
        setBrightness(b);
    } else {
        screenForcedOff = true;
        setBrightness(0);
    }
}

bool Display::takeScreenshot() {
    if (!SD.cardType() || snapping) return false;

    snapping = true;

    char path[64];
    snprintf(path, sizeof(path), "/m5porkchop/screenshots/screen_%lu.bmp", millis());

    File f = SD.open(path, FILE_WRITE);
    if (!f) {
        snapping = false;
        return false;
    }

    uint16_t w = DISPLAY_W;
    uint16_t h = DISPLAY_H;

    // BMP header
    uint8_t bmpHeader[54] = {0};
    bmpHeader[0] = 'B';
    bmpHeader[1] = 'M';
    uint32_t fileSize = 54 + w * h * 2;
    memcpy(bmpHeader + 2, &fileSize, 4);
    bmpHeader[10] = 54;
    bmpHeader[14] = 40;
    uint32_t headerSize = 40;
    memcpy(bmpHeader + 18, &w, 4);
    memcpy(bmpHeader + 22, &h, 4);
    bmpHeader[26] = 1;
    bmpHeader[28] = 16;
    bmpHeader[30] = 3; // BI_BITFIELDS

    f.write(bmpHeader, 54);

    // Color masks for 16-bit RGB565
    uint32_t rMask = 0xF800;
    uint32_t gMask = 0x07E0;
    uint32_t bMask = 0x001F;
    f.write((uint8_t*)&rMask, 4);
    f.write((uint8_t*)&gMask, 4);
    f.write((uint8_t*)&bMask, 4);

    // Read pixels row by row (bottom-up BMP)
    uint16_t* line = (uint16_t*)heap_caps_malloc(w * 2, MALLOC_CAP_8BIT);
    if (line) {
        for (int y = h - 1; y >= 0; y--) {
            M5.Display.readRectRGB(0, y, w, 1, (uint8_t*)line);
            f.write((uint8_t*)line, w * 2);
        }
        heap_caps_free(line);
    }

    f.close();
    snapping = false;
    return true;
}

// About screen content
void Display::drawAboutScreen(M5Canvas& canvas) {
    canvas.fillSprite(COLOR_BG);
    canvas.setTextColor(COLOR_FG);
    canvas.setTextDatum(top_left);
    canvas.setTextSize(1);

    int y = 5;
    canvas.drawString("M5PORKCHOP v" BUILD_VERSION, 5, y); y += 12;
    canvas.drawString("NM-CYD-C5 Port", 5, y); y += 12;
    canvas.drawString("Build: " BUILD_TIME, 5, y); y += 12;
    canvas.drawString("Commit: " BUILD_COMMIT, 5, y); y += 12;

    y += 8;
    canvas.drawString("by 0ct0, ported to CYD-C5", 5, y); y += 12;
    canvas.drawString("ESP32-C5 @ 240MHz", 5, y); y += 12;
    canvas.drawString("16MB Flash + 8MB PSRAM", 5, y); y += 12;
    canvas.drawString("Wi-Fi 6 + BLE 5.3", 5, y); y += 12;

    y += 8;
    canvas.setTextDatum(top_center);
    canvas.setTextSize(1);
    canvas.drawString("[ENTER] for secrets", DISPLAY_W / 2, MAIN_H - 15);
}

// File transfer screen
void Display::drawFileTransferScreen(M5Canvas& canvas) {
    canvas.fillSprite(COLOR_BG);
    canvas.setTextColor(COLOR_FG);
    canvas.setTextDatum(top_center);
    canvas.setTextSize(2);
    canvas.drawString("FILE TRANSFER", DISPLAY_W / 2, 10);
    canvas.setTextSize(1);
    canvas.drawString("Web UI active", DISPLAY_W / 2, 40);
    canvas.drawString("porkchop.local", DISPLAY_W / 2, 55);

    char ip[16] = "0.0.0.0";
    if (WiFi.status() == WL_CONNECTED) {
        strncpy(ip, WiFi.localIP().toString().c_str(), sizeof(ip) - 1);
        ip[sizeof(ip) - 1] = '\0';
    }
    canvas.drawString(ip, DISPLAY_W / 2, 75);
    canvas.drawString("[ENTER/ESC to exit]", DISPLAY_W / 2, MAIN_H - 15);
}

// Settings screen
void Display::drawSettingsScreen(M5Canvas& canvas) {
    canvas.fillSprite(COLOR_BG);
    canvas.setTextColor(COLOR_FG);
    canvas.setTextDatum(top_center);
    canvas.setTextSize(2);
    canvas.drawString("SETTINGS", DISPLAY_W / 2, 10);
}

void Display::drawModeInfo(M5Canvas& canvas, PorkchopMode mode) {
    (void)canvas;
    (void)mode;
}

void Display::onAboutEnterPressed() {}
void Display::resetAboutState() {}
