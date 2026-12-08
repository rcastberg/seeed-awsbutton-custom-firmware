// Which firmware copy boots, and going back to the previous one when a new one does not work.
//
// The stock bootloader starts slot 2 if it carries the image signature, otherwise slot 1. A freshly installed
// copy is "on trial": if it starts more than TRIAL_BOOTS times without once doing its job, it hands back.
//
// No Arduino dependencies: tests/ runs this against a simulated flash with power cuts. The includer provides
// flashRead(), flashWrite() (can only clear bits) and flashErase() (one 4 KB sector).
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

const uint32_t SLOT1 = 0x006000;
const uint32_t SLOT2 = 0x206000;
const uint32_t TRIAL_ADDRESS = 0x303000;
const uint32_t TRIAL_MAGIC = 0x314C5254;  // "TRL1"
const uint32_t TRIAL_BOOTS = 3;
const uint32_t IMAGE_LOAD_ADDRESS = 0x0C000020;  // fourth word of every image
static const uint8_t SLOT_SIGNATURE[8] = {'8', '1', '9', '5', '8', '7', '1', '1'};

struct Trial {
    uint32_t magic, slot, boots, check;
};

static inline uint32_t otherSlot(uint32_t slot) {
    return slot == SLOT1 ? SLOT2 : SLOT1;
}

static inline bool slotSigned(uint32_t slot) {
    uint8_t start[8];
    flashRead(slot, start, sizeof(start));
    return memcmp(start, SLOT_SIGNATURE, sizeof(start)) == 0;
}

static inline bool readTrial(Trial &t) {
    flashRead(TRIAL_ADDRESS, (uint8_t *)&t, sizeof(t));
    return t.magic == TRIAL_MAGIC && t.check == (t.magic ^ t.slot ^ t.boots ^ 0xA5A5A5A5u);
}

static inline void writeTrial(uint32_t slot, uint32_t boots) {
    Trial t = {TRIAL_MAGIC, slot, boots, TRIAL_MAGIC ^ slot ^ boots ^ 0xA5A5A5A5u};
    flashErase(TRIAL_ADDRESS);
    flashWrite(TRIAL_ADDRESS, (const uint8_t *)&t, sizeof(t));
}

static inline void dropSignature(uint32_t slot) {
    const uint8_t zeros[8] = {0};
    flashWrite(slot, zeros, sizeof(zeros));
}

// target holds a verified image except for its first 8 bytes, which are still erased
static inline bool activateSlot(uint32_t target) {
    writeTrial(target, 0);
    flashWrite(target, SLOT_SIGNATURE, sizeof(SLOT_SIGNATURE));
    if (!slotSigned(target)) return false;
    if (target == SLOT1) dropSignature(SLOT2);  // slot 2 would win at boot
    return true;
}

// the running copy has proven itself
static inline void confirmSlot(uint32_t running) {
    Trial t;
    if (readTrial(t) && t.slot == running) flashErase(TRIAL_ADDRESS);
}

// call early at every start; true: this copy has had its chances, call revertSlot()
static inline bool countBoot(uint32_t running) {
    Trial t;
    if (!readTrial(t)) return false;
    if (t.slot != running) {  // left over: the new copy was never started
        flashErase(TRIAL_ADDRESS);
        return false;
    }
    if (t.boots >= TRIAL_BOOTS) return true;
    writeTrial(running, t.boots + 1);
    return false;
}

// makes the previous copy the one that boots; false when there is none to go back to
static inline bool revertSlot(uint32_t running) {
    uint32_t previous = otherSlot(running);
    if (previous == SLOT1) {
        if (!slotSigned(SLOT1)) return false;
        dropSignature(SLOT2);
    } else {
        // its signature was cleared when slot 1 was activated: rewrite that sector, signature last
        uint8_t *sector = (uint8_t *)malloc(4096);  // only while needed: static RAM is tight
        if (!sector) return false;
        flashRead(SLOT2, sector, 4096);
        uint32_t load;
        memcpy(&load, sector + 12, 4);
        const uint8_t zeros[8] = {0};
        bool usable = memcmp(sector, zeros, 8) == 0 && load == IMAGE_LOAD_ADDRESS;
        if (usable) {
            flashErase(SLOT2);
            flashWrite(SLOT2 + 8, sector + 8, 4096 - 8);
            flashWrite(SLOT2, SLOT_SIGNATURE, sizeof(SLOT_SIGNATURE));
        }
        free(sector);
        if (!usable) return false;
    }
    flashErase(TRIAL_ADDRESS);
    return true;
}
