// Joining the stored Wi-Fi: optionally the last channel first, optionally with a fixed address.
#pragma once
#include <WiFi.h>
#include <wifi_conf.h>
#include <wifi_drv.h>

#include "log.h"
#include "settings.h"

// Its own sector: remembering a channel must never put the settings at risk.
const unsigned int CHANNEL_ADDRESS = 0x301000;
const uint32_t CHANNEL_MAGIC = 0x314E4843;  // "CHN1"

struct ChannelMemory {
    uint32_t magic;
    uint32_t ssidHash;
    uint32_t channel;
    uint32_t checksum;
};

inline uint32_t rememberedChannel(const char *ssid) {
    FlashMemory.begin(CHANNEL_ADDRESS, 0x1000);
    FlashMemory.read();
    ChannelMemory m;
    memcpy(&m, FlashMemory.buf, sizeof(m));
    bool valid = m.magic == CHANNEL_MAGIC && m.checksum == fnv1a(&m, offsetof(ChannelMemory, checksum)) &&
                 m.ssidHash == fnv1a(ssid, strlen(ssid)) && m.channel >= 1 && m.channel <= 177;
    return valid ? m.channel : 0;
}

inline void rememberChannel(const char *ssid, uint32_t channel) {
    ChannelMemory m = {CHANNEL_MAGIC, fnv1a(ssid, strlen(ssid)), channel, 0};
    m.checksum = fnv1a(&m, offsetof(ChannelMemory, checksum));
    FlashMemory.begin(CHANNEL_ADDRESS, 0x1000);
    memset(FlashMemory.buf, 0xFF, 0x1000);
    memcpy(FlashMemory.buf, &m, sizeof(m));
    FlashMemory.update();
}

inline bool parseAddress(const char *text, IPAddress &out) {
    int part[4];
    char extra;
    if (sscanf(text, "%d.%d.%d.%d%c", &part[0], &part[1], &part[2], &part[3], &extra) != 4) return false;
    for (int i = 0; i < 4; i++) {
        if (part[i] < 0 || part[i] > 255) return false;
    }
    out = IPAddress(part[0], part[1], part[2], part[3]);
    return true;
}

// fixedAddress is false for the settings page, so a mistyped address cannot lock anyone out
inline bool joinWifi(Settings &s, bool fixedAddress) {
    unsigned long start = millis();
    WiFiDrv::wifiDriverInit();
    IPAddress ip, mask, gateway, dns;
    if (fixedAddress && parseAddress(s.fixedIp, ip) && parseAddress(s.netmask, mask) &&
        parseAddress(s.gateway, gateway)) {
        if (!parseAddress(s.dns, dns)) dns = gateway;
        WiFi.config(ip, dns, gateway, mask);
    }
    uint32_t channel = (s.flags & FLAG_OPTIMIZE_CHANNEL) ? rememberedChannel(s.ssid) : 0;
    logLine("radio ready\r\n");

    for (int attempt = channel ? 0 : 1; attempt <= 2; attempt++) {
        if (attempt == 0) {
            uint8_t list = (uint8_t)channel;
            uint8_t config = PSCAN_ENABLE | PSCAN_FAST_SURVEY;
            wifi_set_pscan_chan(&list, &config, 1);
            logLine("joining '%s' on channel %lu\r\n", s.ssid, (unsigned long)channel);
        } else {
            logLine("joining '%s', full scan, attempt %d\r\n", s.ssid, attempt);
        }
        int status = s.password[0] ? WiFi.begin(s.ssid, (const char *)s.password) : WiFi.begin(s.ssid);
        if (status == WL_CONNECTED) {
            logLine("joined, %lu ms after starting\r\n", millis() - start);
            int now = 0;
            if ((s.flags & FLAG_OPTIMIZE_CHANNEL) && wifi_get_channel(&now) == 0 && now > 0 && (uint32_t)now != channel) {
                rememberChannel(s.ssid, now);
            }
            return true;
        }
        if (attempt) delay(1000);
    }
    return false;
}
