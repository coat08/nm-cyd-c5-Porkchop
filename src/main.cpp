// m5porkchop - NM-CYD-C5 Port
// Main entry point
// by 0ct0 - ported to NM-CYD-C5 (ESP32-C5)

#include <M5Cardputer.h>
#include <M5Unified.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "core/porkchop.h"
#include "core/config.h"
#include "core/xp.h"
#include "core/sdlog.h"
#include "core/wifi_utils.h"
#include "core/heap_policy.h"
#include "core/heap_health.h"
#include "core/network_recon.h"
#include "ui/display.h"
#include "gps/gps.h"
#include "piglet/avatar.h"
#include "piglet/mood.h"
#include "modes/oink.h"
#include "modes/warhog.h"
#include "audio/sfx.h"

Porkchop porkchop;

static void preInitWiFiDriverEarly() {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true, false);
    WiFi.setSleep(false);
    delay(HeapPolicy::kWiFiModeDelayMs);
}

static void setupHeapLayout() {
    size_t beforeFree = ESP.getFreeHeap();
    size_t beforeLargest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    Serial.printf("[BOOT] Pre-fence heap: free=%u largest=%u\n",
                  (unsigned)beforeFree, (unsigned)beforeLargest);

    static constexpr size_t kFenceSize = 80000;
    void* fence = heap_caps_malloc(kFenceSize, MALLOC_CAP_8BIT);
    if (fence) {
        Serial.printf("[BOOT] Fence allocated: %u bytes at %p\n",
                      (unsigned)kFenceSize, fence);
    } else {
        Serial.println("[BOOT] WARNING: Fence allocation failed, falling back to direct init");
    }

    preInitWiFiDriverEarly();

    if (fence) {
        heap_caps_free(fence);
    }

    size_t afterFree = ESP.getFreeHeap();
    size_t afterLargest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    Serial.printf("[BOOT] Post-fence heap: free=%u largest=%u\n",
                  (unsigned)afterFree, (unsigned)afterLargest);
}

void setup() {
    Serial.begin(115200);
    delay(100);
    Serial.println("\n=== PORKCHOP C5 STARTING ===");

    // Ensure SD card is deselected BEFORE any SPI bus activity
    // (GPIO 10 defaults to input, could float LOW and let the SD card
    //  interpret TFT init traffic as SD commands, confusing its state.)
    pinMode(10, OUTPUT);
    digitalWrite(10, HIGH);

    // Init CYD hardware via compat layer
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setBrightness(255);

    pinMode(0, INPUT_PULLUP);

    setupHeapLayout();

    if (!Config::init()) {
        Serial.println("[MAIN] Config init failed, using defaults");
    }

    SDLog::init();
    HeapHealth::loadPreviousSession();

    Display::init();

    SFX::init();

    Display::showBootSplash();

    Display::setBrightness(Config::personality().brightness * 255 / 100);

    Avatar::init();
    Mood::init();

    if (Config::gps().enabled) {
        GPS::init(Config::gps().rxPin, Config::gps().txPin, Config::gps().baudRate);
    }

    OinkMode::init();
    WarhogMode::init();
    porkchop.init();

    Serial.println("=== PORKCHOP C5 READY ===");
    Serial.printf("Piglet: %s\n", Config::personality().name);

    Serial.printf("[DBG-HEAP] After init: free=%u largest=%u\n",
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    NetworkRecon::start();

    HeapHealth::resetPeaks(true);
}

void loop() {
    M5Cardputer.update();

    static uint32_t lastHeapLog = 0;
    if (millis() - lastHeapLog > 5000) {
        lastHeapLog = millis();
        Serial.printf("[DBG-HEAP-LOOP] free=%u largest=%u minFree=%u\n",
                      (unsigned)ESP.getFreeHeap(),
                      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                      (unsigned)ESP.getMinFreeHeap());
    }

    HeapHealth::persistWatermarks();

    {
        static bool bakedActive = false;
        static uint32_t bakedStartMs = 0;
        static uint32_t bakedDurationMs = 0;
        static bool bakedTriggered = false;
        static uint32_t lastBakedCheck = 0;

        if (bakedActive) {
            if (millis() - bakedStartMs >= bakedDurationMs) {
                bakedActive = false;
            } else {
                yield();
                return;
            }
        }

        if (!bakedTriggered && XP::hasUnlockable(3) && millis() - lastBakedCheck > 1000) {
            lastBakedCheck = millis();
            time_t now = time(nullptr);
            if (now > 1600000000) {
                int8_t tzOffset = Config::gps().timezoneOffset;
                now += (int32_t)tzOffset * 3600;
                struct tm timeinfo;
                gmtime_r(&now, &timeinfo);
                if ((timeinfo.tm_hour == 4 || timeinfo.tm_hour == 16) && timeinfo.tm_min == 20) {
                    bakedActive = true;
                    bakedStartMs = millis();
                    bakedDurationMs = random(120000, 420001);
                    bakedTriggered = true;
                }
            }
        }
    }

    if (Config::gps().enabled) {
        GPS::update();
    }

    Mood::update();
    porkchop.update();
    Display::update();
}
