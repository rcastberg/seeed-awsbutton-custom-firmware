// Version comparison and image checks. No Arduino dependencies: tests/ builds it on a PC.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

const uint32_t FIRMWARE_MAX_SIZE = 0xFA000;  // second slot, up to the settings sector

struct Version {
    long major, minor, patch;
    long stage;  // 0 beta, 1 release candidate, 2 final
    long number;  // of the beta or candidate
    bool extra;  // commits or local changes after the tag
};

// "v1.2.3", "v1.2.3-beta" or "-rc.2", optionally followed by "-..." as git describe writes it
inline bool parseVersion(const char *text, Version &v) {
    if (*text++ != 'v') return false;
    long *parts[3] = {&v.major, &v.minor, &v.patch};
    for (int i = 0; i < 3; i++) {
        if (*text < '0' || *text > '9') return false;
        char *end;
        *parts[i] = strtol(text, &end, 10);
        text = end;
        if (i < 2 && *text++ != '.') return false;
    }
    v.stage = 2;
    v.number = 0;
    if (strncmp(text, "-beta", 5) == 0) {
        v.stage = 0;
        text += 5;
    } else if (strncmp(text, "-rc", 3) == 0) {
        v.stage = 1;
        text += 3;
    }
    if (v.stage < 2 && *text == '.') {
        char *end;
        v.number = strtol(text + 1, &end, 10);
        text = end;
    }
    v.extra = *text == '-';
    return *text == 0 || *text == '-';
}

inline int compareVersions(const Version &a, const Version &b) {
    const long left[] = {a.major, a.minor, a.patch, a.stage, a.number, a.extra};
    const long right[] = {b.major, b.minor, b.patch, b.stage, b.number, b.extra};
    for (int i = 0; i < 6; i++) {
        if (left[i] != right[i]) return left[i] < right[i] ? -1 : 1;
    }
    return 0;
}

// Without "force": nothing older than what is installed, and nothing unnumbered over a numbered release.
inline bool isDowngrade(const char *installed, const char *candidate) {
    Version have, want;
    if (!parseVersion(installed, have)) return false;
    if (!parseVersion(candidate, want)) return true;
    return compareVersions(want, have) < 0;
}

// Fed the image in pieces. Finds the version marker and the two image signatures (one for each core).
struct ImageScan {
    uint32_t offset;
    int signatures;
    bool startsRight;
    char version[48];
    char window[96];  // tail of what has been seen
    int fill;

    void begin() {
        memset(this, 0, sizeof(*this));
    }

    void feed(const uint8_t *data, uint32_t length) {
        static const char signature[] = "81958711";
        // not one literal, so this code cannot be mistaken for the marker itself
        static const char prefixA[] = "AWSBTN-";
        static const char prefixB[] = "VERSION:";
        for (uint32_t i = 0; i < length; i++, offset++) {
            if (fill == (int)sizeof(window)) {
                memmove(window, window + 1, sizeof(window) - 1);
                fill--;
            }
            window[fill++] = (char)data[i];
            if (fill >= 8 && (offset - 7) % 4096 == 0 && memcmp(window + fill - 8, signature, 8) == 0) {
                signatures++;
                if (offset == 7) startsRight = true;
            }
            if (data[i] == 0 && !version[0]) {
                // a string just ended: was it the marker?
                int start = fill - 1;
                while (start > 0 && (uint8_t)window[start - 1] >= 0x21 && (uint8_t)window[start - 1] < 0x7F) start--;
                const char *text = window + start;
                if (strncmp(text, prefixA, 7) == 0 && strncmp(text + 7, prefixB, 8) == 0 && text[15] &&
                    strlen(text + 15) < sizeof(version)) {
                    strcpy(version, text + 15);
                }
            }
        }
    }

    bool looksLikeButtonFirmware() const {
        return startsRight && signatures >= 2 && version[0];
    }
};
