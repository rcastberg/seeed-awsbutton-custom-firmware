// Just enough MQTT 3.1.1 to publish with acknowledgement (QoS 1), with a time limit on every step.
// No Arduino dependencies: tests/ builds it on a PC against a real broker.
#pragma once
#include <stdint.h>
#include <string.h>

#include "net.h"

const int MQTT_WAIT_MS = 4000;
const int MQTT_NO_CONNECTION = -2;
const int MQTT_NO_REPLY = -1;

struct Mqtt {
    int sock;
    uint16_t lastId;
};

static uint8_t mqttPacket[1200];

static inline int mqttPutString(uint8_t *to, const char *text) {
    int length = (int)strlen(text);
    to[0] = (uint8_t)(length >> 8);
    to[1] = (uint8_t)length;
    memcpy(to + 2, text, length);
    return length + 2;
}

// prefixes the fixed header to a body built at mqttPacket + 3 and sends it
static inline bool mqttSend(int sock, uint8_t type, int bodyLength) {
    uint8_t *start;
    if (bodyLength < 128) {
        start = mqttPacket + 1;
        start[1] = (uint8_t)bodyLength;
    } else {
        start = mqttPacket;
        start[1] = (uint8_t)((bodyLength % 128) | 0x80);
        start[2] = (uint8_t)(bodyLength / 128);
    }
    start[0] = type;
    return netWrite(sock, start, (int)(mqttPacket + 3 - start) + bodyLength) == 0;
}

static inline bool mqttReadExact(int sock, uint8_t *to, int length) {
    while (length > 0) {
        int got = netRead(sock, to, length, MQTT_WAIT_MS);
        if (got <= 0) return false;
        to += got;
        length -= got;
    }
    return true;
}

// 0 when connected, else MQTT_NO_CONNECTION, MQTT_NO_REPLY or the broker's refusal code (4, 5: login)
static inline int mqttConnect(Mqtt &m, uint32_t address, uint16_t port, const char *clientId, const char *user,
                              const char *password) {
    m.lastId = 0;
    m.sock = netConnect(address, port, MQTT_WAIT_MS);
    if (m.sock < 0) return MQTT_NO_CONNECTION;
    uint8_t *body = mqttPacket + 3;
    int n = mqttPutString(body, "MQTT");
    body[n++] = 4;  // protocol 3.1.1
    uint8_t flags = 0x02;  // clean session
    if (user && user[0]) flags |= 0x80 | 0x40;
    body[n++] = flags;
    body[n++] = 0;
    body[n++] = 60;  // keep alive
    n += mqttPutString(body + n, clientId);
    if (user && user[0]) {
        n += mqttPutString(body + n, user);
        n += mqttPutString(body + n, password);
    }
    uint8_t reply[4];
    if (!mqttSend(m.sock, 0x10, n) || !mqttReadExact(m.sock, reply, 4) || reply[0] != 0x20) return MQTT_NO_REPLY;
    return reply[3];
}

// true only once the broker has acknowledged the message
static inline bool mqttPublish(Mqtt &m, const char *topic, const char *payload, bool retained) {
    int topicLength = (int)strlen(topic), payloadLength = (int)strlen(payload);
    if (topicLength + payloadLength + 4 > (int)sizeof(mqttPacket) - 3) return false;
    uint8_t *body = mqttPacket + 3;
    int n = mqttPutString(body, topic);
    uint16_t id = ++m.lastId;
    body[n++] = (uint8_t)(id >> 8);
    body[n++] = (uint8_t)id;
    memcpy(body + n, payload, payloadLength);
    n += payloadLength;
    if (!mqttSend(m.sock, (uint8_t)(0x32 | (retained ? 1 : 0)), n)) return false;
    uint8_t reply[4];
    return mqttReadExact(m.sock, reply, 4) && reply[0] == 0x40 && reply[1] == 2 &&
           ((reply[2] << 8) | reply[3]) == id;
}

static inline void mqttClose(Mqtt &m) {
    if (m.sock < 0) return;
    const uint8_t disconnect[] = {0xE0, 0x00};
    netWrite(m.sock, disconnect, sizeof(disconnect));
    netClose(m.sock);
    m.sock = -1;
}
