// MQTT report with Home Assistant discovery: three press triggers and a few diagnostic sensors.
// Discovery and state are retained; press events never are.
#pragma once
#include <PubSubClient.h>
#include <WiFi.h>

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

static bool publishText(PubSubClient &mqtt, const String &topic, const String &payload, bool retained) {
    bool ok = mqtt.publish(topic.c_str(), payload.c_str(), retained);
    if (!ok) printf("publish failed: %s\r\n", topic.c_str());
    return ok;
}

// press: "single", "double", "long" or NULL for a plain report. true when everything was sent.
inline bool sendReport(const Settings &s, const char *press, const char *wake, uint32_t batteryMv) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char id[24];
    snprintf(id, sizeof(id), "awsbutton_%02x%02x", mac[4], mac[5]);
    String base = String("awsbutton/") + (id + 10);
    String actionTopic = base + "/action";
    String stateTopic = base + "/state";

    static WiFiClient net;
    static PubSubClient mqtt(net);
    mqtt.setBufferSize(768);
    mqtt.setSocketTimeout(5);
    mqtt.setServer(s.mqttHost, (uint16_t)s.mqttPort);
    bool connected = s.mqttUser[0] ? mqtt.connect(id, s.mqttUser, s.mqttPassword) : mqtt.connect(id);
    if (!connected) {
        // -2: no TCP connection (address or firewall). 4 or 5: login refused.
        printf("MQTT connect to %s:%lu failed, state %d\r\n", s.mqttHost, (unsigned long)s.mqttPort, mqtt.state());
        return false;
    }

    // the press goes first, it is what someone is waiting for
    bool ok = true;
    if (press) ok &= publishText(mqtt, actionTopic, press, false);

    String device = String("\"device\":{\"identifiers\":[\"") + id + "\"],\"name\":\"" + jsonEscape(s.deviceName) +
                    "\",\"manufacturer\":\"Seeed Studio\",\"model\":\"IoT Button for AWS\",\"sw_version\":\"" + firmwareVersion + "\"}";

    const char *presses[][2] = {{"single", "button_short_press"},
                                {"double", "button_double_press"},
                                {"long", "button_long_press"}};
    for (int i = 0; i < 3; i++) {
        ok &= publishText(mqtt, String("homeassistant/device_automation/") + id + "/" + presses[i][0] + "/config",
                          String("{\"automation_type\":\"trigger\",\"type\":\"") + presses[i][1] +
                              "\",\"subtype\":\"button_1\",\"topic\":\"" + actionTopic + "\",\"payload\":\"" +
                              presses[i][0] + "\"," + device + "}",
                          true);
    }

    // key, name, extra JSON
    const char *sensors[][3] = {
        {"battery_pin_mv", "Battery pin voltage", "\"unit_of_measurement\":\"mV\",\"device_class\":\"voltage\","},
        {"rssi", "Wi-Fi signal", "\"unit_of_measurement\":\"dBm\",\"device_class\":\"signal_strength\","},
        {"wake", "Last wake", ""}};
    for (int i = 0; i < 3; i++) {
        ok &= publishText(mqtt, String("homeassistant/sensor/") + id + "/" + sensors[i][0] + "/config",
                          String("{\"name\":\"") + sensors[i][1] + "\",\"unique_id\":\"" + id + "_" + sensors[i][0] +
                              "\",\"state_topic\":\"" + stateTopic + "\",\"value_template\":\"{{ value_json." +
                              sensors[i][0] + " }}\"," + sensors[i][2] + "\"entity_category\":\"diagnostic\"," +
                              device + "}",
                          true);
    }

    ok &= publishText(mqtt, stateTopic,
                      String("{\"battery_pin_mv\":") + String((unsigned long)batteryMv) + ",\"rssi\":" +
                          String((long)WiFi.RSSI()) + ",\"wake\":\"" + wake + "\"}",
                      true);
    delay(200);
    mqtt.disconnect();
    delay(200);
    return ok;
}
