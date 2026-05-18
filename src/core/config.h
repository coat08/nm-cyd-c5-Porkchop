// Configuration management - NM-CYD-C5
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <SPI.h>

#define CONFIG_FILE "/porkchop.conf"
#define PERSONALITY_FILE "/personality.json"

// GPS module source selection
enum class GPSSource : uint8_t {
    GROVE = 0,
    CAP_LORA = 1,
    CUSTOM = 2
};

static constexpr uint8_t GPS_SOURCE_COUNT = 3;

// NM-CYD-C5 Pin Definitions
// GPS via LP-UART on P5 header: RX=GPIO4, TX=GPIO5
// SD Card (shared SPI): CS=GPIO10
// Display (shared SPI): CS=GPIO23, DC=GPIO0
// Touch (shared SPI): CS=GPIO1
// Shared SPI bus: SCK=GPIO6, MISO=GPIO2, MOSI=GPIO7

// CapLoRa pin stubs (not available on CYD - GPIO4/GPS TX is used for RGB LED)
namespace CapLoraPins {
    static constexpr uint8_t GPS_RX = 4;
    static constexpr uint8_t GPS_TX = 5;
}

namespace CYDPins {
    static constexpr uint8_t SD_CS      = 10;
    static constexpr uint8_t SD_MOSI    = 7;
    static constexpr uint8_t SD_MISO    = 2;
    static constexpr uint8_t SD_SCK     = 6;

    static constexpr uint8_t TFT_CS_PIN  = 23;
    static constexpr uint8_t TFT_DC_PIN  = 24;
    static constexpr uint8_t TFT_BL_PIN  = 25;

    static constexpr uint8_t TOUCH_CS_PIN_ = 1;

    static constexpr uint8_t GPS_RX     = 4;
    static constexpr uint8_t GPS_TX     = 5;

    static constexpr uint8_t LED_R      = 4;
    static constexpr uint8_t LED_G      = 16;
    static constexpr uint8_t LED_B      = 17;

    static constexpr uint8_t LDR_PIN    = 34;
    static constexpr uint8_t SPEAKER_PIN = 26;
    static constexpr uint8_t BOOT_PIN   = 0;
}

// GPS power management settings
struct GPSConfig {
    bool enabled = true;
    GPSSource source = GPSSource::GROVE;
    uint8_t rxPin = CYDPins::GPS_RX;
    uint8_t txPin = CYDPins::GPS_TX;
    uint32_t baudRate = 115200;
    uint16_t updateInterval = 5;
    uint16_t sleepTimeMs = 5000;
    bool powerSave = true;
    int8_t timezoneOffset = 0;
};

enum class MLCollectionMode : uint8_t {
    BASIC = 0,
    ENHANCED = 1
};

enum class G0Action : uint8_t {
    SCREEN_TOGGLE = 0,
    OINK,
    DNOHAM,
    SPECTRUM,
    PIGSYNC,
    IDLE
};

static constexpr uint8_t G0_ACTION_COUNT = 6;

enum class BootMode : uint8_t {
    IDLE = 0,
    OINK,
    DNOHAM,
    WARHOG
};

static constexpr uint8_t BOOT_MODE_COUNT = 4;

struct MLConfig {
    bool enabled = true;
    MLCollectionMode collectionMode = MLCollectionMode::ENHANCED;
    char modelPath[64] = "/m5porkchop/models/porkchop_model.bin";
    float confidenceThreshold = 0.7f;
    float rogueApThreshold = 0.8f;
    float vulnScorerThreshold = 0.6f;
    bool autoUpdate = false;
    char updateUrl[128] = "";
};

struct WiFiConfig {
    uint16_t channelHopInterval = 150;
    uint16_t spectrumHopInterval = 150;
    uint16_t lockTime = 12000;
    bool enableDeauth = true;
    bool randomizeMAC = true;
    int8_t spectrumMinRssi = -95;
    int8_t attackMinRssi = -70;
    uint8_t spectrumTopN = 0;
    uint16_t spectrumStaleMs = 5000;
    bool spectrumCollapseSsid = false;
    bool spectrumTiltEnabled = false;
    char otaSSID[33];
    char otaPassword[65];
    bool autoConnect = false;
    char wpaSecKey[33];
    char wigleApiName[65];
    char wigleApiToken[65];
};

struct BLEConfig {
    uint16_t burstInterval = 200;
    uint16_t advDuration = 100;
};

struct PersonalityConfig {
    char name[32] = "Porkchop";
    char callsign[16] = "";
    int mood = 50;
    uint32_t experience = 0;
    float curiosity = 0.7f;
    float aggression = 0.3f;
    float patience = 0.5f;
    bool soundEnabled = true;
    uint8_t brightness = 80;
    uint8_t dimLevel = 20;
    uint16_t dimTimeout = 30;
    uint8_t themeIndex = 0;
    G0Action g0Action = G0Action::SCREEN_TOGGLE;
    BootMode bootMode = BootMode::IDLE;
};

class Config {
public:
    static bool init();
    static bool save();
    static bool load();
    static bool loadPersonality();
    static bool isSDAvailable();
    static bool reinitSD();
    static bool loadWpaSecKeyFromFile();
    static bool loadWigleKeyFromFile();
    static void prepareSDBus();
    static SPIClass& sdSpi();
    static int sdCsPin();

    static GPSConfig& gps() { return gpsConfig; }
    static MLConfig& ml() { return mlConfig; }
    static WiFiConfig& wifi() { return wifiConfig; }
    static BLEConfig& ble() { return bleConfig; }
    static PersonalityConfig& personality() { return personalityConfig; }

    static void setGPS(const GPSConfig& cfg);
    static void setML(const MLConfig& cfg);
    static void setWiFi(const WiFiConfig& cfg);
    static void setBLE(const BLEConfig& cfg);
    static void setPersonality(const PersonalityConfig& cfg);
    static void prepareCapLoraGpio();

private:
    static GPSConfig gpsConfig;
    static MLConfig mlConfig;
    static WiFiConfig wifiConfig;
    static BLEConfig bleConfig;
    static PersonalityConfig personalityConfig;
    static bool initialized;

    static bool createDefaultConfig();
    static bool createDefaultPersonality();
    static void savePersonalityToSPIFFS();
    static bool loadFrom(fs::FS& fs, const char* path);
    static bool applyJson(const JsonDocument& doc);
    static bool importCredsFromJsonConf();
    static bool loadWifiFromJsonFile();
};
