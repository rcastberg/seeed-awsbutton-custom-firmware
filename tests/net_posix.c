// net.h on a PC, only what mqtt.h needs
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string.h>

#include "../button/net.h"

int netConnect(uint32_t address, uint16_t port, int waitMs) {
    (void)waitMs;
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = address;
    to.sin_port = htons(port);
    if (connect(sock, (struct sockaddr *)&to, sizeof(to)) < 0) {
        close(sock);
        return -1;
    }
    return sock;
}

int netWrite(int sock, const uint8_t *data, int length) {
    return send(sock, data, length, MSG_NOSIGNAL) == length ? 0 : -1;
}

int netRead(int sock, uint8_t *data, int size, int waitMs) {
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(sock, &readable);
    struct timeval timeout = {waitMs / 1000, (waitMs % 1000) * 1000};
    if (select(sock + 1, &readable, NULL, NULL, &timeout) <= 0) return -1;
    return (int)recv(sock, data, size, 0);
}

void netClose(int sock) {
    close(sock);
}
