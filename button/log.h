// Our own log lines: always on the serial port, and kept in memory so they can be sent over MQTT.
// Never log passwords or request headers: this text can leave the button.
#pragma once
#include <Arduino.h>
#include <FlashMemory.h>
#include <stdarg.h>

const int LOG_SIZE = 3000;
// the log of the last wake that could not report, kept until it has been sent
const unsigned int FAILED_LOG_ADDRESS = 0x302000;
const uint32_t FAILED_LOG_MAGIC = 0x31474F4C;  // "LOG1"

static char logText[LOG_SIZE];
static int logUsed = 0;

__attribute__((format(printf, 1, 2))) inline void logLine(const char *format, ...) {
    char line[200];
    int prefix = snprintf(line, sizeof(line), "[%lu ms] ", millis());
    va_list args;
    va_start(args, format);
    vsnprintf(line + prefix, sizeof(line) - prefix - 1, format, args);
    va_end(args);
    int length = strlen(line);
    while (length && (line[length - 1] == '\r' || line[length - 1] == '\n')) length--;
    line[length] = 0;
    printf("%s\r\n", line);

    line[length++] = '\n';
    while (logUsed && logUsed + length >= LOG_SIZE) {  // full: drop the oldest line
        char *next = (char *)memchr(logText, '\n', logUsed);
        int drop = next ? next + 1 - logText : logUsed;
        memmove(logText, logText + drop, logUsed - drop);
        logUsed -= drop;
    }
    memcpy(logText + logUsed, line, length);
    logUsed += length;
    logText[logUsed] = 0;
}

inline void saveFailedLog() {
    FlashMemory.begin(FAILED_LOG_ADDRESS, 0x1000);
    memset(FlashMemory.buf, 0xFF, 0x1000);
    memcpy(FlashMemory.buf, &FAILED_LOG_MAGIC, 4);
    memcpy(FlashMemory.buf + 4, logText, logUsed + 1);
    FlashMemory.update();
}

// empty when there is none
inline String failedLog() {
    FlashMemory.begin(FAILED_LOG_ADDRESS, 0x1000);
    FlashMemory.read();
    uint32_t magic;
    memcpy(&magic, FlashMemory.buf, 4);
    if (magic != FAILED_LOG_MAGIC) return String();
    FlashMemory.buf[4 + LOG_SIZE - 1] = 0;
    return String((const char *)FlashMemory.buf + 4);
}

inline void clearFailedLog() {
    FlashMemory.begin(FAILED_LOG_ADDRESS, 0x1000);
    memset(FlashMemory.buf, 0xFF, 0x1000);
    FlashMemory.update();
}
