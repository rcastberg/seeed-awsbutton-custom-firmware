// MQTT report with Home Assistant discovery: three press triggers and a few diagnostic sensors.
// Discovery and state are retained; press events never are. Everything is acknowledged by the broker.
#pragma once
#include <WiFi.h>

#include "battery.h"
#include "log.h"
#include "mqtt.h"
#include "settings.h"
#include "version.h"

static String jsonEscape(const char *in) {
    String out;
    for (; *in; in++) {
        if (*in == '"' || *in == '\\') out += '\\';
        if ((uint8_t)*in >= 0x20) out += *in;
    }
    return out;
}

static bool publishText(Mqtt &m, const String &topic, const String &payload, bool retained) {
    bool ok = mqttPublish(m, topic.c_str(), payload.c_str(), retained);
    if (!ok) logLine("publish not acknowledged: %s\r\n", topic.c_str());
    return ok;
}

// Sends this wake's log (and that of an earlier failure) as retained messages. Needs Wi-Fi up.
inline bool publishLog(const Settings &s) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char id[24];
    snprintf(id, sizeof(id), "awsbutton_%02x%02x", mac[4], mac[5]);
    String base = String("awsbutton/") + (id + 10);
    IPAddress broker;
    if (!WiFi.hostByName(s.mqttHost, broker)) return false;
    Mqtt m;
    bool ok = mqttConnect(m, (uint32_t)broker, (uint16_t)s.mqttPort, id, s.mqttUser, s.mqttPassword) == 0;
    if (ok) {
        ok = publishText(m, base + "/log", String("firmware ") + firmwareVersion + "\n" + logText, true);
        String failed = failedLog();
        if (failed.length() && publishText(m, base + "/log_failed", failed, true)) clearFailedLog();
    }
    mqttClose(m);
    return ok;
}

// press: "single", "double", "long" or NULL for a plain report. confirmed() runs as soon as the broker has the
// press (or, without one, the state), so the light does not wait for the rest. true when all was acknowledged.
inline bool sendReport(const Settings &s, const char *press, const char *wake, uint32_t pinMv,
                       void (*confirmed)()) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char id[24];
    snprintf(id, sizeof(id), "awsbutton_%02x%02x", mac[4], mac[5]);
    String base = String("awsbutton/") + (id + 10);
    String actionTopic = base + "/action";
    String stateTopic = base + "/state";

    IPAddress broker;
    if (!WiFi.hostByName(s.mqttHost, broker)) {
        logLine("cannot resolve %s\r\n", s.mqttHost);
        return false;
    }
    Mqtt m;
    int result = mqttConnect(m, (uint32_t)broker, (uint16_t)s.mqttPort, id, s.mqttUser, s.mqttPassword);
    if (result != 0) {
        // -2: no TCP connection (address or firewall). 4 or 5: login refused.
        logLine("MQTT connect to %s:%lu failed, state %d\r\n", s.mqttHost, (unsigned long)s.mqttPort, result);
        mqttClose(m);
        return false;
    }
    logLine("broker connected\r\n");

    // the press goes first, it is what someone is waiting for
    bool ok = true;
    if (press) {
        ok = publishText(m, actionTopic, press, false);
        logLine("press %s\r\n", ok ? "confirmed" : "NOT confirmed");
        if (ok && confirmed) confirmed();
    }

    String device = String("\"device\":{\"identifiers\":[\"") + id + "\"],\"name\":\"" + jsonEscape(s.deviceName) +
                    "\",\"manufacturer\":\"Seeed Studio\",\"model\":\"IoT Button for AWS\",\"sw_version\":\"" +
                    firmwareVersion + "\"}";

    const char *presses[][2] = {{"single", "button_short_press"},
                                {"double", "button_double_press"},
                                {"long", "button_long_press"}};
    for (int i = 0; i < 3; i++) {
        ok &= publishText(m, String("homeassistant/device_automation/") + id + "/" + presses[i][0] + "/config",
                          String("{\"automation_type\":\"trigger\",\"type\":\"") + presses[i][1] +
                              "\",\"subtype\":\"button_1\",\"topic\":\"" + actionTopic + "\",\"payload\":\"" +
                              presses[i][0] + "\"," + device + "}",
                          true);
    }

    // key, name, extra JSON
    const char *sensors[][3] = {
        {"battery", "Battery", "\"unit_of_measurement\":\"%\",\"device_class\":\"battery\","},
        {"battery_mv", "Battery voltage", "\"unit_of_measurement\":\"mV\",\"device_class\":\"voltage\","},
        {"battery_pin_mv", "Battery pin voltage", "\"unit_of_measurement\":\"mV\",\"device_class\":\"voltage\","},
        {"rssi", "Wi-Fi signal", "\"unit_of_measurement\":\"dBm\",\"device_class\":\"signal_strength\","},
        {"wake", "Last wake", ""}};
    for (unsigned i = 0; i < sizeof(sensors) / sizeof(sensors[0]); i++) {
        ok &= publishText(m, String("homeassistant/sensor/") + id + "/" + sensors[i][0] + "/config",
                          String("{\"name\":\"") + sensors[i][1] + "\",\"unique_id\":\"" + id + "_" + sensors[i][0] +
                              "\",\"state_topic\":\"" + stateTopic + "\",\"value_template\":\"{{ value_json." +
                              sensors[i][0] + " }}\"," + sensors[i][2] + "\"entity_category\":\"diagnostic\"," +
                              device + "}",
                          true);
    }

    bool stateSent = publishText(m, stateTopic,
                                 String("{\"battery\":") + String(batteryPercent(pinMv)) + ",\"battery_mv\":" +
                                     String((unsigned long)batteryMillivolts(pinMv)) + ",\"battery_pin_mv\":" +
                                     String((unsigned long)pinMv) + ",\"rssi\":" +
                                     String((long)WiFi.RSSI()) + ",\"wake\":\"" + wake + "\"}",
                                 true);
    if (stateSent && !press && confirmed) confirmed();
    ok &= stateSent;
    mqttClose(m);
    logLine("report done\r\n");
    return ok;
}
