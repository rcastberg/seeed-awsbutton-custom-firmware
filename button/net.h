// Sockets for the settings page. The core's WiFiServer.available() and WiFiUDP.parsePacket() both block,
// so they cannot share a loop; this waits on both at once. Kept in plain C, apart from the sketch,
// because lwIP's headers clash with the Arduino C++ classes.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int netListen(uint16_t port);   // TCP; returns the socket or -1
int netBindUdp(uint16_t port);  // returns the socket or -1

// Waits up to waitMs for either socket (pass -1 for one that is not used). Bit 0: tcp, bit 1: udp.
int netWait(int tcp, int udp, int waitMs);

int netAccept(int tcp);  // only after netWait says so
int netReceive(int udp, uint8_t *data, int size, uint32_t *address, uint16_t *port);
void netSend(int udp, const uint8_t *data, int length, uint32_t address, uint16_t port);

// TCP with time limits: the core's WiFiClient can block for ever. Address in network byte order.
int netConnect(uint32_t address, uint16_t port, int waitMs);  // socket or -1
int netWrite(int sock, const uint8_t *data, int length);      // 0 when everything was sent
int netRead(int sock, uint8_t *data, int size, int waitMs);   // bytes, 0 closed, -1 error or timeout
void netSetTimeout(int sock, int waitMs);                     // for code that reads the socket itself
void netClose(int sock);

#ifdef __cplusplus
}
#endif
