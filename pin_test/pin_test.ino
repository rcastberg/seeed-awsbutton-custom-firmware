// Hardware test for the Seeed IoT Button for AWS (RTL8720DN), board "Ai-Thinker BW16".
// Checks the pin map read from the stock firmware: lights, button, battery ADC, deep sleep wake.
// Output on the log UART at 115200.

#include <PowerSave.h>

const int PIN_BUTTON = AMB_D10;      // PA14, active low
const int PIN_RGB_DATA = AMB_D8;     // PA26
const int PIN_RGB_CLOCK = AMB_D9;    // PA15
const int PIN_RGB_POWER = AMB_D12;   // PA12
const int PIN_LED = AMB_D11;         // PA13
const int PIN_BATT_ENABLE = AMB_D7;  // PA25
const int PIN_BATT_ADC = AMB_D5;     // PB2
const int PIN_OTHER_ADC = AMB_D6;    // PB3, purpose unknown

const unsigned long IDLE_BEFORE_SLEEP_MS = 30000;
const uint32_t FALLBACK_WAKE_MS = 60000;

void rgbByte(uint8_t value) {
    for (int bit = 7; bit >= 0; bit--) {
        digitalWrite(PIN_RGB_DATA, (value >> bit) & 1);
        digitalWrite(PIN_RGB_CLOCK, HIGH);
        digitalWrite(PIN_RGB_CLOCK, LOW);
    }
}

// APA102 frame for a single LED, at low brightness
void rgb(uint8_t red, uint8_t green, uint8_t blue) {
    for (int i = 0; i < 4; i++) rgbByte(0x00);
    rgbByte(0xE0 | 4);
    rgbByte(blue);
    rgbByte(green);
    rgbByte(red);
    rgbByte(0x00);
}

void showColour(const char *name, uint8_t red, uint8_t green, uint8_t blue) {
    printf("RGB should now be %s\r\n", name);
    rgb(red, green, blue);
    delay(1500);
}

// average of 10 samples, in millivolts at the chip pin
uint32_t adcMillivolts(int pin) {
    uint32_t sum = 0;
    for (int i = 0; i < 10; i++) {
        sum += analogRead(pin);
        delay(5);
    }
    return (sum / 10) * 3300 / 1023;
}

void readAdcs() {
    digitalWrite(PIN_BATT_ENABLE, LOW);
    delay(50);
    uint32_t off = adcMillivolts(PIN_BATT_ADC);
    digitalWrite(PIN_BATT_ENABLE, HIGH);
    delay(50);
    uint32_t on = adcMillivolts(PIN_BATT_ADC);
    digitalWrite(PIN_BATT_ENABLE, LOW);
    printf("PB2 battery pin: %lu mV enabled, %lu mV disabled\r\n", (unsigned long)on, (unsigned long)off);
    printf("PB3 unknown pin: %lu mV\r\n", (unsigned long)adcMillivolts(PIN_OTHER_ADC));
}

void testButton() {
    printf("Press the button. Sleeping after %lu s without a press.\r\n", IDLE_BEFORE_SLEEP_MS / 1000);
    printf("Button level now: %d (expected 1 when released)\r\n", digitalRead(PIN_BUTTON));
    int last = HIGH;
    unsigned long changed = millis();
    unsigned long activity = millis();
    while (millis() - activity < IDLE_BEFORE_SLEEP_MS) {
        int level = digitalRead(PIN_BUTTON);
        if (level != last && millis() - changed > 30) {  // debounce
            if (level == LOW) {
                printf("button DOWN\r\n");
                rgb(255, 255, 255);
            } else {
                printf("button UP after %lu ms\r\n", millis() - changed);
                rgb(0, 0, 0);
            }
            last = level;
            changed = millis();
            activity = millis();
        }
        delay(5);
    }
}

void deepSleep() {
    for (int i = 0; i < 100 && digitalRead(PIN_BUTTON) == LOW; i++) delay(100);
    if (digitalRead(PIN_BUTTON) == LOW) printf("WARNING: button still reads pressed, sleeping anyway\r\n");
    rgb(0, 0, 0);
    digitalWrite(PIN_RGB_POWER, LOW);
    digitalWrite(PIN_LED, LOW);
    digitalWrite(PIN_BATT_ENABLE, LOW);
    printf("Going to deep sleep. Press the button; the timer wakes it after %lu s otherwise.\r\n",
           (unsigned long)(FALLBACK_WAKE_MS / 1000));
    delay(100);
    // this call also makes the build bundle the PA14 low-power image
    PowerSave.AON_WAKEPIN_WAKEUP_PA14();
    PowerSave.AONTimerDuration(FALLBACK_WAKE_MS);
    PowerSave.enable();
}

void setup() {
    Serial.begin(115200);
    PowerSave.begin(DEEPSLEEP_MODE);

    printf("\r\n=== pin_test, built " __DATE__ " " __TIME__ " ===\r\n");
    // raw values first: the status flag may be clear even after a wake
    printf("wake status flag %d, raw reason %lu\r\n", (int)PowerSave.DsleepWakeStatusGet(),
           (unsigned long)PowerSave.AONWakeReason());
    if (PowerSave.DsleepWakeStatusGet() == TRUE) {
        uint32_t reason = PowerSave.AONWakeReason();
        if (reason == AONWakeReason_AON_GPIO) {
            printf("WOKE BY: button pin\r\n");
        } else if (reason == AONWakeReason_AON_TIMER) {
            printf("WOKE BY: timer\r\n");
            PowerSave.AONTimerCmd();
        } else {
            printf("WOKE BY: other (%lu)\r\n", (unsigned long)reason);
        }
        PowerSave.AONWakeClear();
    } else {
        printf("Cold start (not from deep sleep)\r\n");
    }

    // note: on this core plain INPUT means pull-DOWN
    pinMode(PIN_BUTTON, INPUT);
    delay(20);
    int down = digitalRead(PIN_BUTTON);
    pinMode(PIN_BUTTON, INPUT_PULLNONE);
    delay(20);
    int none = digitalRead(PIN_BUTTON);
    pinMode(PIN_BUTTON, INPUT_PULLUP);
    delay(20);
    int up = digitalRead(PIN_BUTTON);
    printf("PA14 with pull-down %d, no pull %d, pull-up %d\r\n", down, none, up);
    pinMode(PIN_RGB_DATA, OUTPUT);
    pinMode(PIN_RGB_CLOCK, OUTPUT);
    pinMode(PIN_RGB_POWER, OUTPUT);
    pinMode(PIN_LED, OUTPUT);
    pinMode(PIN_BATT_ENABLE, OUTPUT);

    digitalWrite(PIN_RGB_POWER, HIGH);
    delay(20);
    showColour("RED", 255, 0, 0);
    showColour("GREEN", 0, 255, 0);
    showColour("BLUE", 0, 0, 255);
    rgb(0, 0, 0);

    printf("Single LED (PA13) should blink 3 times\r\n");
    for (int i = 0; i < 3; i++) {
        digitalWrite(PIN_LED, HIGH);
        delay(300);
        digitalWrite(PIN_LED, LOW);
        delay(300);
    }

    readAdcs();
    testButton();
    deepSleep();
}

void loop() {
    delay(1000);
}
