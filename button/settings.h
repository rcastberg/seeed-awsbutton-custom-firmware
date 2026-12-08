// Settings in one flash sector, clear of both firmware slots.
#pragma once
#include <Arduino.h>
#include <FlashMemory.h>

const unsigned int SETTINGS_ADDRESS = 0x300000;
const uint32_t SETTINGS_MAGIC_V1 = 0x314E5442;  // "BTN1": Wi-Fi only
const uint32_t SETTINGS_MAGIC_V2 = 0x324E5442;  // "BTN2": no channel option or fixed address
const uint32_t SETTINGS_MAGIC = 0x334E5442;     // "BTN3"
const uint32_t DEFAULT_REPORT_MINUTES = 360;
const uint32_t MIN_REPORT_MINUTES = 1;
const uint32_t MAX_REPORT_MINUTES = 1440;
const uint32_t DEFAULT_MQTT_PORT = 1883;
const char DEFAULT_DEVICE_NAME[] = "AWS Button";

const uint32_t FLAG_OPTIMIZE_CHANNEL = 1;  // try the channel of the last connection first
const uint32_t FLAG_DEBUG_LOG = 2;         // send the log over MQTT

struct Settings {
    uint32_t magic;
    char ssid[33];
    char password[65];
    uint32_t reportMinutes;
    char mqttHost[64];
    uint32_t mqttPort;
    char mqttUser[33];
    char mqttPassword[65];
    char deviceName[33];
    char adminPassword[64];  // chosen at first setup: settings page and setup network
    uint32_t flags;            // FLAG_*
    char fixedIp[16];          // empty: DHCP
    char netmask[16];
    char gateway[16];
    char dns[16];              // empty: the gateway
    uint32_t checksum;  // must stay last
};

struct SettingsV2 {
    uint32_t magic;
    char ssid[33];
    char password[65];
    uint32_t reportMinutes;
    char mqttHost[64];
    uint32_t mqttPort;
    char mqttUser[33];
    char mqttPassword[65];
    char deviceName[33];
    char adminPassword[64];
    uint32_t checksum;
};
static_assert(offsetof(SettingsV2, adminPassword) == offsetof(Settings, adminPassword), "old settings layout");

struct SettingsV1 {
    uint32_t magic;
    char ssid[33];
    char password[65];
    uint32_t reportMinutes;
    uint32_t checksum;
};

inline uint32_t fnv1a(const void *data, size_t length) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; i++) hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

inline void settingsDefaults(Settings &s) {
    memset(&s, 0, sizeof(s));
    s.magic = SETTINGS_MAGIC;
    s.reportMinutes = DEFAULT_REPORT_MINUTES;
    s.mqttPort = DEFAULT_MQTT_PORT;
    s.flags = FLAG_OPTIMIZE_CHANNEL;
    strncpy(s.deviceName, DEFAULT_DEVICE_NAME, sizeof(s.deviceName) - 1);
}

// false (and defaults) when nothing valid is stored
inline bool settingsLoad(Settings &s) {
    FlashMemory.begin(SETTINGS_ADDRESS, 0x1000);
    FlashMemory.read();
    memcpy(&s, FlashMemory.buf, sizeof(s));
    if (s.magic == SETTINGS_MAGIC && s.checksum == fnv1a(&s, offsetof(Settings, checksum)) && s.ssid[0]) return true;

    // everything carries over from the second format
    SettingsV2 two;
    memcpy(&two, FlashMemory.buf, sizeof(two));
    if (two.magic == SETTINGS_MAGIC_V2 && two.checksum == fnv1a(&two, offsetof(SettingsV2, checksum)) && two.ssid[0]) {
        settingsDefaults(s);
        memcpy(&s, &two, offsetof(SettingsV2, adminPassword) + sizeof(two.adminPassword));
        s.magic = SETTINGS_MAGIC;
        return true;
    }

    // carry the Wi-Fi settings over from the first format
    SettingsV1 old;
    memcpy(&old, FlashMemory.buf, sizeof(old));
    settingsDefaults(s);
    if (old.magic == SETTINGS_MAGIC_V1 && old.checksum == fnv1a(&old, offsetof(SettingsV1, checksum)) && old.ssid[0]) {
        memcpy(s.ssid, old.ssid, sizeof(s.ssid));
        memcpy(s.password, old.password, sizeof(s.password));
        s.reportMinutes = old.reportMinutes;
        return true;
    }
    return false;
}

inline void settingsErase() {
    FlashMemory.begin(SETTINGS_ADDRESS, 0x1000);
    memset(FlashMemory.buf, 0xFF, 0x1000);
    FlashMemory.update();
}

inline bool settingsSave(Settings &s) {
    s.magic = SETTINGS_MAGIC;
    s.checksum = fnv1a(&s, offsetof(Settings, checksum));
    FlashMemory.begin(SETTINGS_ADDRESS, 0x1000);
    memset(FlashMemory.buf, 0xFF, 0x1000);
    memcpy(FlashMemory.buf, &s, sizeof(s));
    FlashMemory.update();
    Settings check;
    FlashMemory.read();
    memcpy(&check, FlashMemory.buf, sizeof(check));
    return memcmp(&check, &s, sizeof(s)) == 0;
}
