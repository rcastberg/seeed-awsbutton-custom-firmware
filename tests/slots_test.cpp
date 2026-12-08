// The slot switching against a simulated flash, with the power cut before every erase and write.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>

static uint8_t flash[4 << 20];
static int opsLeft = -1;  // -1: no power cut
struct PowerCut {};

static void operation() {
    if (opsLeft == 0) throw PowerCut();
    if (opsLeft > 0) opsLeft--;
}
static void flashRead(uint32_t at, uint8_t *to, uint32_t n) {
    memcpy(to, flash + at, n);
}
static void flashWrite(uint32_t at, const uint8_t *from, uint32_t n) {
    operation();
    for (uint32_t i = 0; i < n; i++) flash[at + i] &= from[i];  // NOR: only clears bits
}
static void flashErase(uint32_t at) {
    operation();
    assert(at % 4096 == 0);
    memset(flash + at, 0xFF, 4096);
}

#include "../button/slots.h"

const int SIZE = 12000;

static void image(uint8_t *to, int which) {
    for (int i = 0; i < SIZE; i++) to[i] = (uint8_t)(i * 7 + which);
    memcpy(to, SLOT_SIGNATURE, 8);
    memcpy(to + 12, &IMAGE_LOAD_ADDRESS, 4);
}

// what the bootloader does
static uint32_t boots() {
    return slotSigned(SLOT2) ? SLOT2 : SLOT1;
}

static bool runs(int which) {
    uint8_t want[SIZE];
    image(want, which);
    return memcmp(flash + boots(), want, SIZE) == 0;
}

// image "old" installed in the running slot; "fresh" written to the other one, signature still erased
static void prepare(uint32_t running) {
    memset(flash, 0xFF, sizeof(flash));
    uint8_t data[SIZE];
    image(data, 1);
    memcpy(flash + running, data, SIZE);
    if (running == SLOT1) assert(boots() == SLOT1);
    image(data, 2);
    memcpy(flash + otherSlot(running) + 8, data + 8, SIZE - 8);
}

int main() {
    int cuts = 0;
    for (uint32_t running : {SLOT1, SLOT2}) {
        uint32_t target = otherSlot(running);

        // activation: whatever the power does, one whole image boots
        for (int cut = 0;; cut++) {
            prepare(running);
            opsLeft = cut;
            bool done = true;
            try {
                assert(activateSlot(target));
            } catch (PowerCut &) {
                done = false;
                cuts++;
            }
            opsLeft = -1;
            assert(runs(1) || runs(2));
            if (done) break;
        }
        assert(runs(2) && boots() == target);

        // three chances, then back
        for (uint32_t i = 0; i < TRIAL_BOOTS; i++) assert(!countBoot(boots()));
        assert(countBoot(boots()));
        for (int cut = 0;; cut++) {
            prepare(running);
            activateSlot(target);
            opsLeft = cut;
            bool done = true;
            try {
                assert(revertSlot(target));
            } catch (PowerCut &) {
                done = false;
                cuts++;
            }
            opsLeft = -1;
            assert(runs(1) || runs(2));
            if (done) break;
        }
        assert(runs(1) && boots() == running);
        assert(!countBoot(boots()));

        // once confirmed there is no way back by itself
        prepare(running);
        activateSlot(target);
        confirmSlot(boots());
        for (int i = 0; i < 10; i++) assert(!countBoot(boots()));
        assert(runs(2));

        // nothing to go back to: stays
        memset(flash, 0xFF, sizeof(flash));
        uint8_t data[SIZE];
        image(data, 1);
        memcpy(flash + running, data, SIZE);
        assert(!revertSlot(running) && runs(1));
    }
    printf("slots ok (%d power cuts survived)\n", cuts);
    return 0;
}
