// Pins and small hardware helpers. See ../../README.md for how the pin map was found.
#pragma once
#include <Arduino.h>

// here rather than in the .ino: the Arduino preprocessor needs them before its generated prototypes
enum WakeCause { WAKE_COLD, WAKE_BUTTON, WAKE_TIMER };
enum Press { PRESS_NONE, PRESS_SINGLE, PRESS_DOUBLE, PRESS_LONG, PRESS_SETUP, PRESS_RESET };

const int PIN_BUTTON = AMB_D10;      // PA14, active low, no external pull-up
const int PIN_RGB_DATA = AMB_D8;     // PA26
const int PIN_RGB_CLOCK = AMB_D9;    // PA15
const int PIN_RGB_POWER = AMB_D12;   // PA12
const int PIN_BLUE_LED = AMB_D11;    // PA13
const int PIN_BATT_ENABLE = AMB_D7;  // PA25
const int PIN_BATT_ADC = AMB_D5;     // PB2

inline void rgbByte(uint8_t value) {
    for (int bit = 7; bit >= 0; bit--) {
        digitalWrite(PIN_RGB_DATA, (value >> bit) & 1);
        digitalWrite(PIN_RGB_CLOCK, HIGH);
        digitalWrite(PIN_RGB_CLOCK, LOW);
    }
}

// APA102 frame for the single RGB LED, at low brightness
inline void rgb(uint8_t red, uint8_t green, uint8_t blue) {
    for (int i = 0; i < 4; i++) rgbByte(0x00);
    rgbByte(0xE0 | 4);
    rgbByte(blue);
    rgbByte(green);
    rgbByte(red);
    rgbByte(0x00);
}

inline void hwBegin() {
    pinMode(PIN_BUTTON, INPUT_PULLUP);  // plain INPUT would pull DOWN on this core
    pinMode(PIN_RGB_DATA, OUTPUT);
    pinMode(PIN_RGB_CLOCK, OUTPUT);
    pinMode(PIN_RGB_POWER, OUTPUT);
    pinMode(PIN_BLUE_LED, OUTPUT);
    pinMode(PIN_BATT_ENABLE, OUTPUT);
    digitalWrite(PIN_BLUE_LED, LOW);
    digitalWrite(PIN_BATT_ENABLE, LOW);
    digitalWrite(PIN_RGB_POWER, HIGH);
    delay(5);
    rgb(0, 0, 0);
}

inline bool buttonPressed() {
    return digitalRead(PIN_BUTTON) == LOW;
}

// Millivolts at the ADC pin; battery.h turns that into the cell voltage.
inline uint32_t batteryPinMillivolts() {
    digitalWrite(PIN_BATT_ENABLE, HIGH);
    delay(20);
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) {
        sum += analogRead(PIN_BATT_ADC);
        delay(2);
    }
    digitalWrite(PIN_BATT_ENABLE, LOW);
    return (sum / 8) * 3300 / 1023;
}
