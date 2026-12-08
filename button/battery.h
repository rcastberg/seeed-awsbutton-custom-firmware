// What the voltage at the battery sense pin says about the cell. No Arduino dependencies: tests/ runs this.
#pragma once
#include <stdint.h>

// The board halves the battery voltage. Inferred from the stock firmware's thresholds and one multimeter
// reading (2.93 V gave 1516 mV at the pin).
inline uint32_t batteryMillivolts(uint32_t pinMv) {
    return pinMv * 2;
}

// the same steps as the stock firmware, which counts everything from 3.5 V down as empty
inline int batteryPercent(uint32_t pinMv) {
    if (pinMv <= 1750) return 0;
    if (pinMv <= 1800) return 5;
    if (pinMv <= 1840) return 10;
    int percent = 10 + 5 * (int)((pinMv - 1840 + 5) / 10);
    return percent > 100 ? 100 : percent;
}
