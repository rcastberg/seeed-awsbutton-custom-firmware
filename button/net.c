#include "net.h"

#include <string.h>

#include <lwip/sockets.h>

static int boundSocket(int type, uint16_t port) {
    int sock = lwip_socket(AF_INET, type, 0);
    if (sock < 0) return -1;
    int enable = 1;
    lwip_setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable));
    struct sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = INADDR_ANY;
    if (lwip_bind(sock, (struct sockaddr *)&local, sizeof(local)) < 0) {
        lwip_close(sock);
        return -1;
    }
    return sock;
}

int netListen(uint16_t port) {
    int sock = boundSocket(SOCK_STREAM, port);
    if (sock >= 0 && lwip_listen(sock, 4) < 0) {
        lwip_close(sock);
        return -1;
    }
    return sock;
}

int netBindUdp(uint16_t port) {
    return boundSocket(SOCK_DGRAM, port);
}

int netWait(int tcp, int udp, int waitMs) {
    fd_set readable;
    FD_ZERO(&readable);
    if (tcp >= 0) FD_SET(tcp, &readable);
    if (udp >= 0) FD_SET(udp, &readable);
    struct timeval timeout;
    timeout.tv_sec = waitMs / 1000;
    timeout.tv_usec = (waitMs % 1000) * 1000;
    int highest = tcp > udp ? tcp : udp;
    if (highest < 0 || lwip_select(highest + 1, &readable, NULL, NULL, &timeout) <= 0) return 0;
    int result = 0;
    if (tcp >= 0 && FD_ISSET(tcp, &readable)) result |= 1;
    if (udp >= 0 && FD_ISSET(udp, &readable)) result |= 2;
    return result;
}

int netAccept(int tcp) {
    return lwip_accept(tcp, NULL, NULL);
}

int netReceive(int udp, uint8_t *data, int size, uint32_t *address, uint16_t *port) {
    struct sockaddr_in from;
    socklen_t fromLength = sizeof(from);
    int length = lwip_recvfrom(udp, data, size, MSG_DONTWAIT, (struct sockaddr *)&from, &fromLength);
    if (length > 0) {
        *address = from.sin_addr.s_addr;
        *port = from.sin_port;
    }
    return length;
}

void netSend(int udp, const uint8_t *data, int length, uint32_t address, uint16_t port) {
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = address;
    to.sin_port = port;
    lwip_sendto(udp, data, length, 0, (struct sockaddr *)&to, sizeof(to));
}

int netConnect(uint32_t address, uint16_t port, int waitMs) {
    int sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = address;
    to.sin_port = htons(port);
    int flags = lwip_fcntl(sock, F_GETFL, 0);
    lwip_fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    if (lwip_connect(sock, (struct sockaddr *)&to, sizeof(to)) < 0) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(sock, &writable);
        struct timeval timeout;
        timeout.tv_sec = waitMs / 1000;
        timeout.tv_usec = (waitMs % 1000) * 1000;
        int error = 0;
        socklen_t size = sizeof(error);
        if (lwip_select(sock + 1, NULL, &writable, NULL, &timeout) <= 0 ||
            lwip_getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error != 0) {
            lwip_close(sock);
            return -1;
        }
    }
    lwip_fcntl(sock, F_SETFL, flags);
    netSetTimeout(sock, waitMs);
    return sock;
}

int netWrite(int sock, const uint8_t *data, int length) {
    while (length > 0) {
        int sent = lwip_send(sock, data, length, 0);
        if (sent <= 0) return -1;
        data += sent;
        length -= sent;
    }
    return 0;
}

int netRead(int sock, uint8_t *data, int size, int waitMs) {
    if (netWait(sock, -1, waitMs) == 0) return -1;
    return lwip_recv(sock, data, size, 0);
}

void netSetTimeout(int sock, int waitMs) {
    // lwIP 2 as built here takes milliseconds, not a struct timeval
    int ms = waitMs;
    lwip_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &ms, sizeof(ms));
    lwip_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &ms, sizeof(ms));
}

void netClose(int sock) {
    lwip_close(sock);
}
