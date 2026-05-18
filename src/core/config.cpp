// src/core/config.cpp
// Configuration management implementation - NM-CYD-C5

#include "config.h"
#include "sdlog.h"
#include "sd_layout.h"
#include <SD.h>
#include <SPIFFS.h>
#include <SPI.h>
#include <TFT_eSPI.h>
extern TFT_eSPI tft;

// ---- NM-CYD-C5 microSD wiring (shared SPI bus) ----
// ESP32-C5:
//   microSD Socket  CS   MOSI  CLK   MISO
//                  G10  G7    G6    G2
// Shared bus with display (CS=G23, DC=G0) and touch (CS=G1)

static constexpr int SD_CS_PIN   = CYDPins::SD_CS;    // 10
static constexpr int SD_MOSI_PIN = CYDPins::SD_MOSI;   // 7
static constexpr int SD_MISO_PIN = CYDPins::SD_MISO;   // 2
static constexpr int SD_SCK_PIN  = CYDPins::SD_SCK;    // 6

// Use global SPI bus (shared with display/touch on NM-CYD-C5)
static SPIClass& sdSPI = SPI;
static bool sdSpiBegun = false;

// Static member initialization
GPSConfig Config::gpsConfig;
MLConfig Config::mlConfig;
WiFiConfig Config::wifiConfig;
BLEConfig Config::bleConfig;
PersonalityConfig Config::personalityConfig;
bool Config::initialized = false;
static bool sdAvailable = false;

// Binary config blob
static constexpr uint32_t CONFIG_MAGIC   = 0x504F524B;  // 'PORK'
static constexpr uint16_t CONFIG_VERSION = 1;
#define CONFIG_BIN_FILE "/porkchop.dat"

static const char* configBinPathSD() {
    return SDLayout::usingNewLayout()
        ? "/m5porkchop/config/porkchop.dat"
        : "/porkchop.dat";
}

struct __attribute__((packed)) ConfigBlob {
    uint32_t magic;
    uint16_t version;
    uint16_t blobSize;

    uint8_t  gpsEnabled;
    uint8_t  gpsSource;
    uint8_t  gpsRxPin;
    uint8_t  gpsTxPin;
    uint32_t gpsBaudRate;
    uint16_t gpsUpdateInterval;
    uint16_t gpsSleepTimeMs;
    uint8_t  gpsPowerSave;
    int8_t   gpsTimezoneOffset;

    uint16_t channelHopInterval;
    uint16_t spectrumHopInterval;
    uint16_t lockTime;
    uint8_t  enableDeauth;
    uint8_t  randomizeMAC;
    int8_t   spectrumMinRssi;
    int8_t   attackMinRssi;
    uint8_t  spectrumTopN;
    uint16_t spectrumStaleMs;
    uint8_t  spectrumCollapseSsid;
    uint8_t  spectrumTiltEnabled;
    char     otaSSID[33];
    char     otaPassword[65];
    uint8_t  autoConnect;
    char     wpaSecKey[33];
    char     wigleApiName[65];
    char     wigleApiToken[65];

    uint16_t burstInterval;
    uint16_t advDuration;

    uint8_t  mlEnabled;
    uint8_t  mlCollectionMode;
    char     mlModelPath[64];
    float    mlConfidenceThreshold;
    float    mlRogueApThreshold;
    float    mlVulnScorerThreshold;
    uint8_t  mlAutoUpdate;
    char     mlUpdateUrl[128];
};

static void populateBlob(ConfigBlob& b, const GPSConfig& gps, const WiFiConfig& wifi,
                          const BLEConfig& ble, const MLConfig& ml) {
    memset(&b, 0, sizeof(b));
    b.magic    = CONFIG_MAGIC;
    b.version  = CONFIG_VERSION;
    b.blobSize = sizeof(ConfigBlob);

    b.gpsEnabled        = gps.enabled ? 1 : 0;
    b.gpsSource         = static_cast<uint8_t>(gps.source);
    b.gpsRxPin          = gps.rxPin;
    b.gpsTxPin          = gps.txPin;
    b.gpsBaudRate       = gps.baudRate;
    b.gpsUpdateInterval = gps.updateInterval;
    b.gpsSleepTimeMs    = gps.sleepTimeMs;
    b.gpsPowerSave      = gps.powerSave ? 1 : 0;
    b.gpsTimezoneOffset = gps.timezoneOffset;

    b.channelHopInterval   = wifi.channelHopInterval;
    b.spectrumHopInterval  = wifi.spectrumHopInterval;
    b.lockTime             = wifi.lockTime;
    b.enableDeauth         = wifi.enableDeauth ? 1 : 0;
    b.randomizeMAC         = wifi.randomizeMAC ? 1 : 0;
    b.spectrumMinRssi      = wifi.spectrumMinRssi;
    b.attackMinRssi        = wifi.attackMinRssi;
    b.spectrumTopN         = wifi.spectrumTopN;
    b.spectrumStaleMs      = wifi.spectrumStaleMs;
    b.spectrumCollapseSsid = wifi.spectrumCollapseSsid ? 1 : 0;
    b.spectrumTiltEnabled  = wifi.spectrumTiltEnabled ? 1 : 0;
    strncpy(b.otaSSID,       wifi.otaSSID,       sizeof(b.otaSSID) - 1);
    strncpy(b.otaPassword,   wifi.otaPassword,   sizeof(b.otaPassword) - 1);
    b.autoConnect = wifi.autoConnect ? 1 : 0;
    strncpy(b.wpaSecKey,     wifi.wpaSecKey,     sizeof(b.wpaSecKey) - 1);
    strncpy(b.wigleApiName,  wifi.wigleApiName,  sizeof(b.wigleApiName) - 1);
    strncpy(b.wigleApiToken, wifi.wigleApiToken, sizeof(b.wigleApiToken) - 1);

    b.burstInterval = ble.burstInterval;
    b.advDuration   = ble.advDuration;

    b.mlEnabled              = ml.enabled ? 1 : 0;
    b.mlCollectionMode       = static_cast<uint8_t>(ml.collectionMode);
    strncpy(b.mlModelPath, ml.modelPath, sizeof(b.mlModelPath) - 1);
    b.mlConfidenceThreshold  = ml.confidenceThreshold;
    b.mlRogueApThreshold     = ml.rogueApThreshold;
    b.mlVulnScorerThreshold  = ml.vulnScorerThreshold;
    b.mlAutoUpdate           = ml.autoUpdate ? 1 : 0;
    strncpy(b.mlUpdateUrl, ml.updateUrl, sizeof(b.mlUpdateUrl) - 1);
}

static bool writeBlobTo(fs::FS& fs, const char* path, const ConfigBlob& b) {
    File file = fs.open(path, FILE_WRITE);
    if (!file) {
        Serial.printf("[CONFIG] writeBlobTo: failed to open '%s'\n", path);
        return false;
    }
    size_t written = file.write((const uint8_t*)&b, sizeof(b));
    file.close();
    Serial.printf("[CONFIG] writeBlobTo: %u/%u bytes -> '%s'\n",
                  written, sizeof(b), path);
    return written == sizeof(b);
}

static bool readBlobFrom(fs::FS& fs, const char* path, ConfigBlob& b) {
    File file = fs.open(path, FILE_READ);
    if (!file) return false;

    size_t fileSize = file.size();
    if (fileSize < 8) { file.close(); return false; }

    size_t readSize = (fileSize < sizeof(b)) ? fileSize : sizeof(b);
    memset(&b, 0, sizeof(b));
    size_t got = file.read((uint8_t*)&b, readSize);
    file.close();

    if (got < 8 || b.magic != CONFIG_MAGIC) return false;
    Serial.printf("[CONFIG] readBlobFrom: '%s' v%u, %u bytes\n", path, b.version, got);
    return true;
}

static void extractBlob(const ConfigBlob& b, GPSConfig& gps, WiFiConfig& wifi,
                         BLEConfig& ble, MLConfig& ml) {
    gps.enabled        = b.gpsEnabled != 0;
    gps.source         = static_cast<GPSSource>(b.gpsSource);
    gps.rxPin          = b.gpsRxPin;
    gps.txPin          = b.gpsTxPin;
    gps.baudRate       = b.gpsBaudRate;
    gps.updateInterval = b.gpsUpdateInterval;
    gps.sleepTimeMs    = b.gpsSleepTimeMs;
    gps.powerSave      = b.gpsPowerSave != 0;
    gps.timezoneOffset = b.gpsTimezoneOffset;

    if (gps.source == GPSSource::GROVE) {
        gps.rxPin = CYDPins::GPS_RX; // 4
        gps.txPin = CYDPins::GPS_TX; // 5
    } else if (gps.source == GPSSource::CUSTOM) {
        // Keep user-set pins
    }

    wifi.channelHopInterval   = b.channelHopInterval;
    wifi.spectrumHopInterval  = b.spectrumHopInterval;
    wifi.lockTime             = b.lockTime;
    wifi.enableDeauth         = b.enableDeauth != 0;
    wifi.randomizeMAC         = b.randomizeMAC != 0;
    wifi.spectrumMinRssi      = b.spectrumMinRssi;
    wifi.attackMinRssi        = b.attackMinRssi;
    wifi.spectrumTopN         = b.spectrumTopN;
    wifi.spectrumStaleMs      = b.spectrumStaleMs;
    wifi.spectrumCollapseSsid = b.spectrumCollapseSsid != 0;
    wifi.spectrumTiltEnabled  = b.spectrumTiltEnabled != 0;
    strncpy(wifi.otaSSID,       b.otaSSID,       sizeof(wifi.otaSSID) - 1);
    wifi.otaSSID[sizeof(wifi.otaSSID) - 1] = '\0';
    strncpy(wifi.otaPassword,   b.otaPassword,   sizeof(wifi.otaPassword) - 1);
    wifi.otaPassword[sizeof(wifi.otaPassword) - 1] = '\0';
    wifi.autoConnect = b.autoConnect != 0;
    strncpy(wifi.wpaSecKey,     b.wpaSecKey,     sizeof(wifi.wpaSecKey) - 1);
    wifi.wpaSecKey[sizeof(wifi.wpaSecKey) - 1] = '\0';
    strncpy(wifi.wigleApiName,  b.wigleApiName,  sizeof(wifi.wigleApiName) - 1);
    wifi.wigleApiName[sizeof(wifi.wigleApiName) - 1] = '\0';
    strncpy(wifi.wigleApiToken, b.wigleApiToken, sizeof(wifi.wigleApiToken) - 1);
    wifi.wigleApiToken[sizeof(wifi.wigleApiToken) - 1] = '\0';

    ble.burstInterval = b.burstInterval;
    ble.advDuration   = b.advDuration;

    ml.enabled              = b.mlEnabled != 0;
    ml.collectionMode       = static_cast<MLCollectionMode>(b.mlCollectionMode);
    strncpy(ml.modelPath, b.mlModelPath, sizeof(ml.modelPath) - 1);
    ml.modelPath[sizeof(ml.modelPath) - 1] = '\0';
    ml.confidenceThreshold  = b.mlConfidenceThreshold;
    ml.rogueApThreshold     = b.mlRogueApThreshold;
    ml.vulnScorerThreshold  = b.mlVulnScorerThreshold;
    ml.autoUpdate           = b.mlAutoUpdate != 0;
    strncpy(ml.updateUrl, b.mlUpdateUrl, sizeof(ml.updateUrl) - 1);
    ml.updateUrl[sizeof(ml.updateUrl) - 1] = '\0';
}

static uint16_t clampU16(uint32_t value, uint16_t minVal, uint16_t maxVal) {
    if (value < minVal) return minVal;
    if (value > maxVal) return maxVal;
    return static_cast<uint16_t>(value);
}

static int8_t clampI8(int value, int8_t minVal, int8_t maxVal) {
    if (value < minVal) return minVal;
    if (value > maxVal) return maxVal;
    return static_cast<int8_t>(value);
}

static void sanitizeWiFiConfig(WiFiConfig& cfg) {
    cfg.channelHopInterval = clampU16(cfg.channelHopInterval, 50, 2000);
    cfg.spectrumHopInterval = clampU16(cfg.spectrumHopInterval, 50, 2000);
    cfg.spectrumMinRssi = clampI8(cfg.spectrumMinRssi, -95, -30);
    cfg.attackMinRssi = clampI8(cfg.attackMinRssi, -90, -50);
    if (cfg.spectrumTopN > 100) cfg.spectrumTopN = 100;
    cfg.spectrumStaleMs = clampU16(cfg.spectrumStaleMs, 1000, 20000);
}

static void ensureSdSpiReady() {
    // Always run before every SD.begin() attempt.

    // 1. End any in-progress TFT transaction
    tft.endWrite();

    // 2. Deassert ALL SPI devices so none of them can drive MISO.
    //    XPT2046 (touch) on GPIO 1 is the most likely culprit — it holds
    //    MISO at 0x98 when its CS is asserted or improperly idled.
    pinMode(CYDPins::TOUCH_CS_PIN_, OUTPUT);
    digitalWrite(CYDPins::TOUCH_CS_PIN_, HIGH);
    pinMode(CYDPins::TFT_CS_PIN, OUTPUT);
    digitalWrite(CYDPins::TFT_CS_PIN, HIGH);
    pinMode(SD_CS_PIN, OUTPUT);
    digitalWrite(SD_CS_PIN, HIGH);
    delay(10);

    // 3. Send dummy clocks with touch CS HIGH to flush XPT2046 output
    //    and release MISO from whatever state the touch driver left it in.
    sdSPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    for (int i = 0; i < 8; i++) sdSPI.transfer(0xFF);
    sdSPI.endTransaction();
    delay(5);

    // 4. Now send 80 idle clocks with SD CS HIGH (SD spec power-up sequence)
    sdSPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    for (int i = 0; i < 80; i++) sdSPI.transfer(0xFF);
    sdSPI.endTransaction();
    sdSpiBegun = true;
    delay(10);

    // 5. Probe: assert SD CS, send CMD0, check response
    sdSPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    digitalWrite(SD_CS_PIN, HIGH);
    for (int i = 0; i < 20; i++) sdSPI.transfer(0xFF);
    digitalWrite(SD_CS_PIN, LOW);
    for (int i = 0; i < 10; i++) sdSPI.transfer(0xFF);

    uint32_t start = millis();
    uint8_t r;
    do { r = sdSPI.transfer(0xFF); } while (r == 0xFF && (millis() - start) < 500);
    log_e("SD_PROBE: sdWait=0x%02X", r);

    sdSPI.transfer(0x40); sdSPI.transfer(0x00);
    sdSPI.transfer(0x00); sdSPI.transfer(0x00);
    sdSPI.transfer(0x00); sdSPI.transfer(0x95);

    for (int i = 0; i < 9; i++) {
        r = sdSPI.transfer(0xFF);
        if (!(r & 0x80)) break;
    }
    log_e("SD_PROBE: CMD0=0x%02X", r);

    uint8_t e[4];
    for (int i = 0; i < 4; i++) e[i] = sdSPI.transfer(0xFF);
    log_e("SD_PROBE: extra=0x%02X 0x%02X 0x%02X 0x%02X", e[0], e[1], e[2], e[3]);

    digitalWrite(SD_CS_PIN, HIGH);
    sdSPI.endTransaction();
    ets_printf("SD_PROBE: CMD0=0x%02X\n", r);
}

bool Config::init() {
    if (!SPIFFS.begin(false)) {
        Serial.println("[CONFIG] SPIFFS mount failed, attempting format...");
        if (!SPIFFS.begin(true)) {
            Serial.println("[CONFIG] SPIFFS format failed! Personality settings will not persist.");
        } else {
            Serial.println("[CONFIG] SPIFFS formatted and mounted OK");
        }
    }

    delay(50);
    ensureSdSpiReady();

    sdAvailable = false;
    const int maxRetries = 6;
    const uint32_t speeds[] = {
        25000000,
        20000000,
        10000000,
        8000000,
        4000000,
        1000000
    };

    for (int attempt = 0; attempt < maxRetries && !sdAvailable; attempt++) {
        uint32_t speed = speeds[attempt];
        Serial.printf("[CONFIG] SD init attempt %d/%d at %luMHz\n",
                      attempt + 1, maxRetries, speed / 1000000);

        if (attempt > 0) {
            SD.end();
            delay(50);
            ensureSdSpiReady();
        }

        if (SD.begin(SD_CS_PIN, sdSPI, speed)) {
            Serial.printf("[CONFIG] SD card mounted at %luMHz\n", speed / 1000000);
            sdAvailable = true;
        }
    }

    if (!sdAvailable) {
        SDLayout::setUseNewLayout(false);
        Serial.println("[CONFIG] SD card init failed after retries, using SPIFFS");
    } else {
        SDLayout::migrateIfNeeded();
        SDLayout::ensureDirs();
        SDLog::log("CFG", "SD card mounted OK");
    }

    if (!loadPersonality()) {
        Serial.println("[CONFIG] Creating default personality");
        createDefaultPersonality();
        savePersonalityToSPIFFS();
    }

    if (!load()) {
        Serial.println("[CONFIG] Creating default config");
        createDefaultConfig();
        save();
    }

    if (loadWpaSecKeyFromFile()) {
        Serial.println("[CONFIG] WPA-SEC key loaded from file");
    }
    if (loadWigleKeyFromFile()) {
        Serial.println("[CONFIG] WiGLE API keys loaded from file");
    }
    if (importCredsFromJsonConf()) {
        Serial.println("[CONFIG] Credentials imported from porkchop.conf");
    }
    if (loadWifiFromJsonFile()) {
        // wifi.json handled inside
    }

    initialized = true;
    return true;
}

bool Config::isSDAvailable() {
    return sdAvailable;
}

void Config::prepareCapLoraGpio() {
    // No-op: CapLoRa module not present on CYD
}

void Config::prepareSDBus() {
    ensureSdSpiReady();
}

SPIClass& Config::sdSpi() {
    return sdSPI;
}

int Config::sdCsPin() {
    return SD_CS_PIN;
}

bool Config::reinitSD() {
    if (sdAvailable && SD.exists("/")) {
        return true;
    }

    Serial.println("[CONFIG] SD access lost, attempting re-initialization...");
    bool wasSdAvailable = sdAvailable;
    bool wasNewLayout = SDLayout::usingNewLayout();

    SD.end();
    delay(80);
    ensureSdSpiReady();

    sdAvailable = false;
    const int maxRetries = 6;
    const uint32_t speeds[] = {
        25000000,
        20000000,
        10000000,
        8000000,
        4000000,
        1000000
    };

    for (int attempt = 0; attempt < maxRetries && !sdAvailable; attempt++) {
        uint32_t speed = speeds[attempt];
        SD.end();
        delay(50);
        ensureSdSpiReady();
        if (SD.begin(SD_CS_PIN, sdSPI, speed)) {
            sdAvailable = true;
        }
    }

    if (sdAvailable) {
        if (SD.exists(SDLayout::migrationMarkerPath())) {
            SDLayout::setUseNewLayout(true);
        } else if (wasNewLayout) {
            SDLayout::setUseNewLayout(true);
        }
        SDLayout::ensureDirs();
        SDLog::log("CFG", "SD card re-initialized OK");
    } else {
        sdAvailable = wasSdAvailable;
        SDLayout::setUseNewLayout(wasNewLayout);
    }

    return sdAvailable;
}

bool Config::loadFrom(fs::FS& fs, const char* path) {
    File file = fs.open(path, FILE_READ);
    if (!file) return false;

    size_t fileSize = file.size();
    if (fileSize == 0) { file.close(); return false; }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, file);
    file.close();

    if (err) return false;
    return applyJson(doc);
}

bool Config::applyJson(const JsonDocument& doc) {
    if (doc["gps"].is<JsonObject>()) {
        gpsConfig.enabled = doc["gps"]["enabled"] | true;
        gpsConfig.source = static_cast<GPSSource>(doc["gps"]["gpsSource"] | 0);
        gpsConfig.rxPin = CYDPins::GPS_RX; // 4
        gpsConfig.txPin = CYDPins::GPS_TX; // 5
        gpsConfig.baudRate = doc["gps"]["baudRate"] | 115200;
        gpsConfig.updateInterval = doc["gps"]["updateInterval"] | 5;
        gpsConfig.sleepTimeMs = doc["gps"]["sleepTimeMs"] | 5000;
        gpsConfig.powerSave = doc["gps"]["powerSave"] | true;
        gpsConfig.timezoneOffset = doc["gps"]["timezoneOffset"] | 0;
    }

    if (doc["ml"].is<JsonObject>()) {
        mlConfig.enabled = doc["ml"]["enabled"] | true;
        mlConfig.collectionMode = static_cast<MLCollectionMode>(doc["ml"]["collectionMode"] | 0);
        const char* mp = doc["ml"]["modelPath"] | "/m5porkchop/models/porkchop_model.bin";
        strncpy(mlConfig.modelPath, mp, sizeof(mlConfig.modelPath) - 1);
        mlConfig.modelPath[sizeof(mlConfig.modelPath) - 1] = '\0';
        mlConfig.confidenceThreshold = doc["ml"]["confidenceThreshold"] | 0.7f;
        mlConfig.rogueApThreshold = doc["ml"]["rogueApThreshold"] | 0.8f;
        mlConfig.vulnScorerThreshold = doc["ml"]["vulnScorerThreshold"] | 0.6f;
        mlConfig.autoUpdate = doc["ml"]["autoUpdate"] | false;
        const char* uu = doc["ml"]["updateUrl"] | "";
        strncpy(mlConfig.updateUrl, uu, sizeof(mlConfig.updateUrl) - 1);
        mlConfig.updateUrl[sizeof(mlConfig.updateUrl) - 1] = '\0';
    }

    if (doc["wifi"].is<JsonObject>()) {
        int hopInterval = doc["wifi"]["channelHopInterval"] | 150;
        wifiConfig.channelHopInterval = clampU16(hopInterval, 50, 2000);
        int spectrumHop = doc["wifi"]["spectrumHopInterval"] | 150;
        wifiConfig.spectrumHopInterval = clampU16(spectrumHop, 50, 2000);
        wifiConfig.lockTime = doc["wifi"]["lockTime"] | 12000;
        wifiConfig.enableDeauth = doc["wifi"]["enableDeauth"] | true;
        wifiConfig.randomizeMAC = doc["wifi"]["randomizeMAC"] | true;
        int attackRssi = doc["wifi"]["attackMinRssi"] | -70;
        wifiConfig.attackMinRssi = clampI8(attackRssi, -90, -50);
        int minRssi = doc["wifi"]["spectrumMinRssi"] | -95;
        wifiConfig.spectrumMinRssi = clampI8(minRssi, -95, -30);
        int topN = doc["wifi"]["spectrumTopN"] | 0;
        if (topN < 0) topN = 0;
        if (topN > 100) topN = 100;
        wifiConfig.spectrumTopN = static_cast<uint8_t>(topN);
        int staleMs = doc["wifi"]["spectrumStaleMs"] | 5000;
        wifiConfig.spectrumStaleMs = clampU16(staleMs, 1000, 20000);
        wifiConfig.spectrumCollapseSsid = doc["wifi"]["spectrumCollapseSsid"] | false;
        wifiConfig.spectrumTiltEnabled = doc["wifi"]["spectrumTiltEnabled"] | false;
        const char* ssid = doc["wifi"]["otaSSID"] | "";
        strncpy(wifiConfig.otaSSID, ssid, sizeof(wifiConfig.otaSSID) - 1);
        wifiConfig.otaSSID[sizeof(wifiConfig.otaSSID) - 1] = '\0';
        const char* password = doc["wifi"]["otaPassword"] | "";
        strncpy(wifiConfig.otaPassword, password, sizeof(wifiConfig.otaPassword) - 1);
        wifiConfig.otaPassword[sizeof(wifiConfig.otaPassword) - 1] = '\0';
        wifiConfig.autoConnect = doc["wifi"]["autoConnect"] | false;
        const char* key = doc["wifi"]["wpaSecKey"] | "";
        strncpy(wifiConfig.wpaSecKey, key, sizeof(wifiConfig.wpaSecKey) - 1);
        wifiConfig.wpaSecKey[sizeof(wifiConfig.wpaSecKey) - 1] = '\0';
        const char* apiName = doc["wifi"]["wigleApiName"] | "";
        strncpy(wifiConfig.wigleApiName, apiName, sizeof(wifiConfig.wigleApiName) - 1);
        wifiConfig.wigleApiName[sizeof(wifiConfig.wigleApiName) - 1] = '\0';
        const char* apiToken = doc["wifi"]["wigleApiToken"] | "";
        strncpy(wifiConfig.wigleApiToken, apiToken, sizeof(wifiConfig.wigleApiToken) - 1);
        wifiConfig.wigleApiToken[sizeof(wifiConfig.wigleApiToken) - 1] = '\0';
    }
    sanitizeWiFiConfig(wifiConfig);

    if (doc["ble"].is<JsonObject>()) {
        bleConfig.burstInterval = doc["ble"]["burstInterval"] | 200;
        bleConfig.advDuration = doc["ble"]["advDuration"] | 100;
    }

    return true;
}

bool Config::load() {
    ConfigBlob blob;

    if (sdAvailable && readBlobFrom((fs::FS&)SD, configBinPathSD(), blob)) {
        extractBlob(blob, gpsConfig, wifiConfig, bleConfig, mlConfig);
        sanitizeWiFiConfig(wifiConfig);
        writeBlobTo((fs::FS&)SPIFFS, CONFIG_BIN_FILE, blob);
        return true;
    }

    if (sdAvailable && SDLayout::usingNewLayout()) {
        if (readBlobFrom((fs::FS&)SD, "/porkchop.dat", blob)) {
            extractBlob(blob, gpsConfig, wifiConfig, bleConfig, mlConfig);
            sanitizeWiFiConfig(wifiConfig);
            writeBlobTo((fs::FS&)SD, configBinPathSD(), blob);
            writeBlobTo((fs::FS&)SPIFFS, CONFIG_BIN_FILE, blob);
            SD.remove("/porkchop.dat");
            return true;
        }
    }

    if (readBlobFrom((fs::FS&)SPIFFS, CONFIG_BIN_FILE, blob)) {
        extractBlob(blob, gpsConfig, wifiConfig, bleConfig, mlConfig);
        sanitizeWiFiConfig(wifiConfig);
        return true;
    }

    if (sdAvailable) {
        const char* sdPath = SDLayout::configPathSD();
        if (loadFrom((fs::FS&)SD, sdPath)) {
            save();
            SD.remove(sdPath);
            return true;
        }
        if (SDLayout::usingNewLayout()) {
            const char* legacyPath = SDLayout::legacyConfigPath();
            if (loadFrom((fs::FS&)SD, legacyPath)) {
                save();
                SD.remove(legacyPath);
                return true;
            }
        }
    }

    if (loadFrom((fs::FS&)SPIFFS, CONFIG_FILE)) {
        save();
        SPIFFS.remove(CONFIG_FILE);
        return true;
    }

    return false;
}

bool Config::loadPersonality() {
    File file = SPIFFS.open(PERSONALITY_FILE, FILE_READ);
    if (!file) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, file);
    file.close();

    if (err) return false;

    const char* name = doc["name"] | "Porkchop";
    strncpy(personalityConfig.name, name, sizeof(personalityConfig.name) - 1);
    personalityConfig.name[sizeof(personalityConfig.name) - 1] = '\0';

    const char* callsign = doc["callsign"] | "";
    strncpy(personalityConfig.callsign, callsign, sizeof(personalityConfig.callsign) - 1);
    personalityConfig.callsign[sizeof(personalityConfig.callsign) - 1] = '\0';

    personalityConfig.mood = doc["mood"] | 50;
    personalityConfig.experience = doc["experience"] | 0;
    personalityConfig.curiosity = doc["curiosity"] | 0.7f;
    personalityConfig.aggression = doc["aggression"] | 0.3f;
    personalityConfig.patience = doc["patience"] | 0.5f;
    personalityConfig.soundEnabled = doc["soundEnabled"] | true;
    personalityConfig.brightness = doc["brightness"] | 100;
    personalityConfig.dimLevel = doc["dimLevel"] | 20;
    personalityConfig.dimTimeout = doc["dimTimeout"] | 30;
    personalityConfig.themeIndex = doc["themeIndex"] | 0;
    uint8_t g0Action = doc["g0Action"] | static_cast<uint8_t>(G0Action::SCREEN_TOGGLE);
    if (g0Action >= G0_ACTION_COUNT) g0Action = static_cast<uint8_t>(G0Action::SCREEN_TOGGLE);
    personalityConfig.g0Action = static_cast<G0Action>(g0Action);
    uint8_t bootMode = doc["bootMode"] | static_cast<uint8_t>(BootMode::IDLE);
    if (bootMode >= BOOT_MODE_COUNT) bootMode = static_cast<uint8_t>(BootMode::IDLE);
    personalityConfig.bootMode = static_cast<BootMode>(bootMode);

    return true;
}

void Config::savePersonalityToSPIFFS() {
    JsonDocument doc;
    doc["name"] = personalityConfig.name;
    doc["callsign"] = personalityConfig.callsign;
    doc["mood"] = personalityConfig.mood;
    doc["experience"] = personalityConfig.experience;
    doc["curiosity"] = personalityConfig.curiosity;
    doc["aggression"] = personalityConfig.aggression;
    doc["patience"] = personalityConfig.patience;
    doc["soundEnabled"] = personalityConfig.soundEnabled;
    doc["brightness"] = personalityConfig.brightness;
    doc["dimLevel"] = personalityConfig.dimLevel;
    doc["dimTimeout"] = personalityConfig.dimTimeout;
    doc["themeIndex"] = personalityConfig.themeIndex;
    doc["g0Action"] = static_cast<uint8_t>(personalityConfig.g0Action);
    doc["bootMode"] = static_cast<uint8_t>(personalityConfig.bootMode);

    File file = SPIFFS.open(PERSONALITY_FILE, FILE_WRITE);
    if (file) {
        serializeJsonPretty(doc, file);
        file.close();
    }
}

bool Config::save() {
    ConfigBlob blob;
    populateBlob(blob, gpsConfig, wifiConfig, bleConfig, mlConfig);

    bool ok = false;
    if (sdAvailable) {
        ok = writeBlobTo((fs::FS&)SD, configBinPathSD(), blob);
    }

    bool spiffsOk = writeBlobTo((fs::FS&)SPIFFS, CONFIG_BIN_FILE, blob);
    if (!sdAvailable) ok = spiffsOk;

    return ok;
}

bool Config::createDefaultConfig() {
    gpsConfig = GPSConfig();
    mlConfig = MLConfig();
    wifiConfig = WiFiConfig();
    sanitizeWiFiConfig(wifiConfig);
    bleConfig = BLEConfig();
    return true;
}

bool Config::createDefaultPersonality() {
    strncpy(personalityConfig.name, "Porkchop", sizeof(personalityConfig.name) - 1);
    personalityConfig.name[sizeof(personalityConfig.name) - 1] = '\0';
    personalityConfig.mood = 50;
    personalityConfig.experience = 0;
    personalityConfig.curiosity = 0.7f;
    personalityConfig.aggression = 0.3f;
    personalityConfig.patience = 0.5f;
    personalityConfig.soundEnabled = true;
    personalityConfig.g0Action = G0Action::SCREEN_TOGGLE;
    personalityConfig.bootMode = BootMode::IDLE;
    return true;
}

void Config::setGPS(const GPSConfig& cfg) {
    gpsConfig = cfg;
    save();
}

void Config::setML(const MLConfig& cfg) {
    mlConfig = cfg;
    save();
}

void Config::setWiFi(const WiFiConfig& cfg) {
    wifiConfig = cfg;
    sanitizeWiFiConfig(wifiConfig);
    save();
}

void Config::setBLE(const BLEConfig& cfg) {
    bleConfig = cfg;
    save();
}

void Config::setPersonality(const PersonalityConfig& cfg) {
    personalityConfig = cfg;
    savePersonalityToSPIFFS();
}

bool Config::loadWpaSecKeyFromFile() {
    const char* keyFile = SDLayout::wpasecKeyPath();
    const char* legacyKeyFile = SDLayout::legacyWpasecKeyPath();

    if (!sdAvailable) return false;
    if (!SD.exists(keyFile) && SD.exists(legacyKeyFile)) keyFile = legacyKeyFile;
    if (!SD.exists(keyFile)) return false;

    File f = SD.open(keyFile, FILE_READ);
    if (!f) return false;

    char key[64];
    size_t keyLen = f.readBytesUntil('\n', key, sizeof(key) - 1);
    key[keyLen] = '\0';
    f.close();
    while (keyLen > 0 && (key[keyLen - 1] == '\r' || key[keyLen - 1] == ' ')) key[--keyLen] = '\0';

    if (keyLen != 32) return false;
    for (int i = 0; i < 32; i++) if (!isxdigit(key[i])) return false;

    strncpy(wifiConfig.wpaSecKey, key, sizeof(wifiConfig.wpaSecKey) - 1);
    wifiConfig.wpaSecKey[sizeof(wifiConfig.wpaSecKey) - 1] = '\0';
    save();
    SD.remove(keyFile);
    return true;
}

bool Config::loadWigleKeyFromFile() {
    const char* keyFile = SDLayout::wigleKeyPath();
    const char* legacyKeyFile = SDLayout::legacyWigleKeyPath();

    if (!sdAvailable) return false;
    if (!SD.exists(keyFile) && SD.exists(legacyKeyFile)) keyFile = legacyKeyFile;
    if (!SD.exists(keyFile)) return false;

    File f = SD.open(keyFile, FILE_READ);
    if (!f) return false;

    char content[160];
    size_t cLen = f.readBytesUntil('\n', content, sizeof(content) - 1);
    content[cLen] = '\0';
    f.close();
    while (cLen > 0 && (content[cLen - 1] == '\r' || content[cLen - 1] == ' ')) content[--cLen] = '\0';

    char* colonPos = strchr(content, ':');
    if (!colonPos || colonPos == content) return false;

    *colonPos = '\0';
    const char* apiName = content;
    const char* apiToken = colonPos + 1;
    while (*apiToken == ' ') apiToken++;

    if (apiName[0] == '\0' || apiToken[0] == '\0') return false;

    strncpy(wifiConfig.wigleApiName, apiName, sizeof(wifiConfig.wigleApiName) - 1);
    wifiConfig.wigleApiName[sizeof(wifiConfig.wigleApiName) - 1] = '\0';
    strncpy(wifiConfig.wigleApiToken, apiToken, sizeof(wifiConfig.wigleApiToken) - 1);
    wifiConfig.wigleApiToken[sizeof(wifiConfig.wigleApiToken) - 1] = '\0';
    save();
    SD.remove(keyFile);
    return true;
}

bool Config::loadWifiFromJsonFile() {
    if (!sdAvailable) return false;

    const char* paths[] = {
        "/m5porkchop/config/wifi.json",
        "/wifi.json"
    };

    for (auto path : paths) {
        if (!SD.exists(path)) continue;

        File file = SD.open(path, FILE_READ);
        if (!file) continue;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, file);
        file.close();
        if (err) {
            Serial.printf("[CONFIG] wifi.json parse error: %s\n", err.c_str());
            continue;
        }

        bool changed = false;
        if (doc["ssid"].is<const char*>()) {
            const char* ssid = doc["ssid"];
            if (ssid[0] != '\0') {
                strncpy(wifiConfig.otaSSID, ssid, sizeof(wifiConfig.otaSSID) - 1);
                wifiConfig.otaSSID[sizeof(wifiConfig.otaSSID) - 1] = '\0';
                changed = true;
            }
        }
        if (doc["password"].is<const char*>()) {
            const char* password = doc["password"];
            if (password[0] != '\0') {
                strncpy(wifiConfig.otaPassword, password, sizeof(wifiConfig.otaPassword) - 1);
                wifiConfig.otaPassword[sizeof(wifiConfig.otaPassword) - 1] = '\0';
                changed = true;
            }
        }

        if (changed) {
            save();
            Serial.printf("[CONFIG] WiFi credentials loaded from %s\n", path);
        }
        return true; // file was found, even if nothing changed
    }
    return false;
}

bool Config::importCredsFromJsonConf() {
    if (!sdAvailable) return false;

    const char* confPath = SDLayout::configPathSD();
    if (!SD.exists(confPath)) {
        if (SDLayout::usingNewLayout()) {
            confPath = SDLayout::legacyConfigPath();
            if (!SD.exists(confPath)) return false;
        } else {
            return false;
        }
    }

    File file = SD.open(confPath, FILE_READ);
    if (!file) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, file);
    file.close();
    if (err) return false;
    if (!doc["wifi"].is<JsonObject>()) return false;

    bool merged = false;
    const char* key = doc["wifi"]["wpaSecKey"] | "";
    if (key[0] != '\0') {
        strncpy(wifiConfig.wpaSecKey, key, sizeof(wifiConfig.wpaSecKey) - 1);
        wifiConfig.wpaSecKey[sizeof(wifiConfig.wpaSecKey) - 1] = '\0';
        merged = true;
    }
    const char* apiName = doc["wifi"]["wigleApiName"] | "";
    if (apiName[0] != '\0') {
        strncpy(wifiConfig.wigleApiName, apiName, sizeof(wifiConfig.wigleApiName) - 1);
        wifiConfig.wigleApiName[sizeof(wifiConfig.wigleApiName) - 1] = '\0';
        merged = true;
    }
    const char* apiToken = doc["wifi"]["wigleApiToken"] | "";
    if (apiToken[0] != '\0') {
        strncpy(wifiConfig.wigleApiToken, apiToken, sizeof(wifiConfig.wigleApiToken) - 1);
        wifiConfig.wigleApiToken[sizeof(wifiConfig.wigleApiToken) - 1] = '\0';
        merged = true;
    }

    if (merged) save();
    SD.remove(confPath);
    return merged;
}
