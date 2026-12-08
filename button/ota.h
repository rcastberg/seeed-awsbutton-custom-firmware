// Installing new firmware into the slot we are not running from.
//
// The stock bootloader starts slot 2 if it carries the image signature, otherwise slot 1. The signature is
// the first 8 bytes of the image and is written last, after everything else has been checked, so an
// interrupted or refused update leaves the running firmware in charge.
#pragma once
#include <Arduino.h>
#include <flash_api.h>
#include <mbedtls/sha256.h>

extern "C" {
#include <device_lock.h>
}

#include "log.h"
#include "fwinfo.h"
#include "hw.h"
#include "version.h"

const uint32_t SLOT1 = 0x006000;
const uint32_t SLOT2 = 0x206000;

static flash_t otaFlash;

// 0 when it cannot be told for certain, and then nothing gets written
inline uint32_t runningSlot() {
    RSIP_REG_TypeDef *rsip = (RSIP_REG_TypeDef *)RSIP_REG_BASE;
    uint32_t control = rsip->FLASH_MMU[0].MMU_ENTRYx_CTRL;
    if (!(control & MMU_BIT_ENTRY_VALID)) return 0;
    uint32_t start = rsip->FLASH_MMU[0].MMU_ENTRYx_STRADDR;
    uint32_t offset = rsip->FLASH_MMU[0].MMU_ENTRYx_OFFSET;
    uint32_t physical = (control & MMU_BIT_ENTRY_OFFSET_MINUS) ? start - offset : start + offset;
    if (physical == 0x08000000 + SLOT1) return SLOT1;
    if (physical == 0x08000000 + SLOT2) return SLOT2;
    return 0;
}

static void flashRead(uint32_t address, uint8_t *data, uint32_t length) {
    device_mutex_lock(RT_DEV_LOCK_FLASH);
    flash_stream_read(&otaFlash, address, length, data);
    device_mutex_unlock(RT_DEV_LOCK_FLASH);
}

static void flashWrite(uint32_t address, const uint8_t *data, uint32_t length) {
    device_mutex_lock(RT_DEV_LOCK_FLASH);
    flash_stream_write(&otaFlash, address, length, (uint8_t *)data);
    device_mutex_unlock(RT_DEV_LOCK_FLASH);
}

static void flashErase(uint32_t address) {
    device_mutex_lock(RT_DEV_LOCK_FLASH);
    flash_erase_sector(&otaFlash, address);
    device_mutex_unlock(RT_DEV_LOCK_FLASH);
}

static String hexString(const uint8_t *data, int length) {
    String out;
    for (int i = 0; i < length; i++) {
        char two[3];
        snprintf(two, sizeof(two), "%02x", data[i]);
        out += two;
    }
    return out;
}

// One update: begin(), write() until all bytes are in, then finish(). Each returns NULL or what went wrong.
class Updater {
public:
    String newVersion;

    const char *begin(uint32_t size) {
        uint32_t running = runningSlot();
        if (!running) return "Cannot tell which copy is running; use the serial cable.";
        if (size < 100000 || size > FIRMWARE_MAX_SIZE) return "That is not a firmware image: wrong size.";
        target = running == SLOT1 ? SLOT2 : SLOT1;
        total = size;
        received = 0;
        fill = 0;
        scan.begin();
        mbedtls_sha256_init(&sha);
        mbedtls_sha256_starts(&sha, 0);
        logLine("update: %lu bytes into slot at 0x%lX\r\n", (unsigned long)size, (unsigned long)target);
        rgb(128, 0, 255);
        return NULL;
    }

    uint32_t remaining() const {
        return total - received;
    }

    const char *write(const uint8_t *data, uint32_t length) {
        if (length > remaining()) return "More data than announced.";
        scan.feed(data, length);
        mbedtls_sha256_update(&sha, data, length);
        while (length) {
            uint32_t take = sizeof(sector) - fill;
            if (take > length) take = length;
            memcpy(sector + fill, data, take);
            fill += take;
            data += take;
            length -= take;
            received += take;
            if (fill == sizeof(sector) || received == total) flush();
        }
        return NULL;
    }

    // expectedSha: hex SHA-256 from the release, or NULL for a file chosen by hand
    const char *finish(const char *expectedSha, bool force) {
        if (received != total) return "The image is incomplete.";
        uint8_t digest[32], check[32];
        mbedtls_sha256_finish(&sha, digest);
        if (!scan.looksLikeButtonFirmware()) return "That file is not firmware for this button.";
        newVersion = scan.version;
        if (!force && isDowngrade(firmwareVersion, scan.version)) {
            return "That version is older than the installed one. Tick force to install it anyway.";
        }
        if (expectedSha && !hexString(digest, 32).equalsIgnoreCase(expectedSha)) {
            return "Checksum does not match the release.";
        }

        // read everything back before making it bootable
        mbedtls_sha256_starts(&sha, 0);
        mbedtls_sha256_update(&sha, header, sizeof(header));
        for (uint32_t at = sizeof(header); at < total;) {
            uint32_t take = total - at > sizeof(sector) ? sizeof(sector) : total - at;
            flashRead(target + at, sector, take);
            mbedtls_sha256_update(&sha, sector, take);
            at += take;
        }
        mbedtls_sha256_finish(&sha, check);
        if (memcmp(digest, check, 32) != 0) return "Writing to flash failed (read-back differs).";

        flashWrite(target, header, sizeof(header));
        uint8_t readBack[sizeof(header)];
        flashRead(target, readBack, sizeof(readBack));
        if (memcmp(readBack, header, sizeof(header)) != 0) return "Could not mark the new image as bootable.";
        if (target == SLOT1) {
            // slot 2 wins at boot, so take its signature away (clearing bits needs no erase)
            const uint8_t zeros[sizeof(header)] = {0};
            flashWrite(SLOT2, zeros, sizeof(zeros));
        }
        logLine("update: installed %s\r\n", scan.version);
        return NULL;
    }

private:
    uint32_t target, total, received, fill;
    uint8_t header[8];
    uint8_t sector[4096];
    ImageScan scan;
    mbedtls_sha256_context sha;

    void flush() {
        uint32_t at = received - fill;
        if (at == 0) {
            memcpy(header, sector, sizeof(header));
            memset(sector, 0xFF, sizeof(header));  // stays erased until finish()
        }
        flashErase(target + at);
        flashWrite(target + at, sector, fill);
        fill = 0;
        digitalWrite(PIN_BLUE_LED, (at / 4096 / 8) % 2);
    }
};

static Updater updater;
