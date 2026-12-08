// Looking up and downloading the latest release over HTTPS.
#pragma once
#include <WiFi.h>

extern "C" {
#include <ard_ssl.h>
}

#include "log.h"
#include "net.h"
#include "ota.h"
#include "roots.h"
#include "version.h"

const int HTTPS_WAIT_MS = 20000;

struct HttpsReply {
    int status;
    long length;      // -1 when not given
    String location;  // of a redirect
};

// One GET. The connection stays open for httpsRead() when this returns true.
static sslclient_context tls;
static uint8_t tlsBuffer[2048];
static int tlsFill = 0, tlsAt = 0;

static void httpsClose() {
    if (tls.socket >= 0) stop_ssl_socket(&tls);
}

static int httpsRead(uint8_t *to, int size) {
    if (tlsAt == tlsFill) {
        unsigned long start = millis();
        int got;
        do {
            got = get_ssl_receive(&tls, tlsBuffer, sizeof(tlsBuffer), 0);
            if (got == -0x6900) delay(10);  // MBEDTLS_ERR_SSL_WANT_READ
        } while (got == -0x6900 && millis() - start < HTTPS_WAIT_MS);
        if (got <= 0) return got;
        tlsFill = got;
        tlsAt = 0;
    }
    int take = tlsFill - tlsAt < size ? tlsFill - tlsAt : size;
    memcpy(to, tlsBuffer + tlsAt, take);
    tlsAt += take;
    return take;
}

static bool httpsGet(const String &url, HttpsReply &reply) {
    if (!url.startsWith("https://")) return false;
    int slash = url.indexOf('/', 8);
    if (slash < 0) return false;
    static char host[80];
    String hostName = url.substring(8, slash);
    if (hostName.length() >= sizeof(host)) return false;
    strcpy(host, hostName.c_str());

    IPAddress address;
    if (!WiFi.hostByName(host, address)) {
        logLine("cannot resolve %s\r\n", host);
        return false;
    }
    tls.socket = -1;
    tlsFill = tlsAt = 0;
    // the library only checks the certificate (and the host name) when given roots
    if (start_ssl_client(&tls, (uint32_t)address, 443, (unsigned char *)UPDATE_ROOTS, NULL, NULL, NULL, NULL, host) < 0) {
        logLine("TLS connection to %s failed\r\n", host);
        return false;
    }
    netSetTimeout(tls.socket, HTTPS_WAIT_MS);
    String request = "GET " + url.substring(slash) + " HTTP/1.1\r\nHost: " + host +
                     "\r\nUser-Agent: awsbutton\r\nConnection: close\r\n\r\n";
    unsigned int sent = 0;
    while (sent < request.length()) {
        int n = send_ssl_data(&tls, (const uint8_t *)request.c_str() + sent, request.length() - sent);
        if (n <= 0) {
            httpsClose();
            return false;
        }
        sent += n;
    }

    String head;
    uint8_t c;
    while (!head.endsWith("\r\n\r\n")) {
        if (head.length() > 8000 || httpsRead(&c, 1) != 1) {
            httpsClose();
            return false;
        }
        head += (char)c;
    }
    reply.status = head.substring(9, 12).toInt();
    reply.length = -1;
    reply.location = "";
    String lower = head;
    lower.toLowerCase();
    int at = lower.indexOf("\r\ncontent-length:");
    if (at >= 0) reply.length = lower.substring(at + 17).toInt();
    at = lower.indexOf("\r\nlocation:");
    if (at >= 0) {
        reply.location = head.substring(at + 11, head.indexOf("\r\n", at + 2));
        reply.location.trim();
    }
    return true;
}

// GET that follows redirects to a 200
static bool httpsDownload(String url, HttpsReply &reply) {
    for (int hop = 0; hop < 4; hop++) {
        if (!httpsGet(url, reply)) return false;
        if (reply.status == 200) return true;
        httpsClose();
        if (reply.status < 300 || reply.status > 399) {
            logLine("download: HTTP %d\r\n", reply.status);
            return false;
        }
        url = reply.location;
    }
    return false;
}

// NULL and the tag, or what went wrong
inline const char *latestRelease(String &tag) {
    HttpsReply reply;
    if (!httpsGet(String("https://github.com/") + UPDATE_REPO + "/releases/latest", reply)) {
        return "Could not reach github.com.";
    }
    httpsClose();
    int at = reply.location.indexOf("/releases/tag/");
    if (reply.status != 302 || at < 0) return "No release found (is the repository public, with a release?).";
    tag = reply.location.substring(at + 14);
    Version v;
    if (!parseVersion(tag.c_str(), v)) return "The latest release has an unexpected tag.";
    return NULL;
}

// Downloads and installs one release. NULL when it is installed.
inline const char *installRelease(const String &tag, bool force) {
    Version v;
    if (!parseVersion(tag.c_str(), v)) return "Unexpected version.";
    if (!force && isDowngrade(firmwareVersion, tag.c_str())) {
        return "That version is older than the installed one. Tick force to install it anyway.";
    }
    String url = String("https://github.com/") + UPDATE_REPO + "/releases/download/" + tag + "/awsbutton-" + tag + ".bin";

    HttpsReply reply;
    if (!httpsDownload(url + ".sha256", reply)) return "Could not download the checksum.";
    String sha;
    uint8_t c;
    while (sha.length() < 64 && httpsRead(&c, 1) == 1) sha += (char)c;
    httpsClose();
    if (sha.length() != 64) return "Could not read the checksum.";

    if (!httpsDownload(url, reply)) return "Could not download the firmware.";
    const char *error = updater.begin(reply.length < 0 ? 0 : (uint32_t)reply.length);
    static uint8_t chunk[1024];
    while (!error && updater.remaining()) {
        int got = httpsRead(chunk, updater.remaining() < sizeof(chunk) ? updater.remaining() : sizeof(chunk));
        error = got > 0 ? updater.write(chunk, got) : "The download stopped early.";
    }
    httpsClose();
    return error ? error : updater.finish(sha.c_str(), force);
}
