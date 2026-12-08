// Firmware for the Seeed IoT Button for AWS (RTL8720DN). Build with ../build.sh button, not the IDE:
// the build patches the low-power image so the button and the timer can wake the chip.
//
// Press: single, double (second press within 0.6 s) or long (1 to 7 s). Hold 7 to 20 s: settings page.
// Hold 20 to 30 s: factory reset.

#include "log.h"
#include "version.h"
#include <PowerSave.h>
#include <WiFi.h>

#include "guard.h"
#include "hw.h"
#include "portal.h"
#include "report.h"
#include "settings.h"
#include "wifi_join.h"

const unsigned long SETUP_HOLD_MS = 7000;
const unsigned long RESET_HOLD_MS = 20000;
const unsigned long STUCK_HOLD_MS = 30000;
const unsigned long LONG_PRESS_MS = 1000;
const unsigned long DOUBLE_GAP_MS = 600;

static WakeCause readWakeCause() {
    if (PowerSave.DsleepWakeStatusGet() != TRUE) return WAKE_COLD;
    uint32_t reason = PowerSave.AONWakeReason();
    WakeCause cause = WAKE_COLD;
    if (reason == AONWakeReason_AON_GPIO) cause = WAKE_BUTTON;
    if (reason == AONWakeReason_AON_TIMER) {
        cause = WAKE_TIMER;
        PowerSave.AONTimerCmd();
    }
    PowerSave.AONWakeClear();
    return cause;
}

// how long the button stays down from now; the light shows what letting go will do
static unsigned long holdTime() {
    unsigned long start = millis();
    int stage = 0;
    alive(60);
    while (buttonPressed() && millis() - start < STUCK_HOLD_MS) {
        if (stage == 0 && millis() - start >= SETUP_HOLD_MS) {
            rgb(0, 0, 255);  // settings
            stage = 1;
        }
        if (stage == 1 && millis() - start >= RESET_HOLD_MS) {
            rgb(255, 0, 0);  // factory reset
            stage = 2;
        }
        delay(10);
    }
    return millis() - start;
}

// A button wake is a press even if it was released before we got here.
static Press readPress(WakeCause cause) {
    if (cause == WAKE_TIMER) return PRESS_NONE;
    if (cause == WAKE_COLD && !buttonPressed()) return PRESS_NONE;
    rgb(255, 255, 255);
    unsigned long held = holdTime();
    if (held >= STUCK_HOLD_MS) return PRESS_NONE;  // stuck or squashed: do nothing
    if (held >= RESET_HOLD_MS) return PRESS_RESET;
    if (held >= SETUP_HOLD_MS) return PRESS_SETUP;
    if (cause == WAKE_COLD) return PRESS_NONE;
    if (held >= LONG_PRESS_MS) return PRESS_LONG;
    delay(30);  // contact bounce
    unsigned long released = millis();
    while (millis() - released < DOUBLE_GAP_MS) {
        if (buttonPressed()) {
            holdTime();
            return PRESS_DOUBLE;
        }
        delay(10);
    }
    return PRESS_SINGLE;
}

static void deepSleep(uint32_t minutes) {
    for (int i = 0; i < 100 && buttonPressed(); i++) delay(100);
    rgb(0, 0, 0);
    digitalWrite(PIN_RGB_POWER, LOW);
    digitalWrite(PIN_BLUE_LED, LOW);
    digitalWrite(PIN_BATT_ENABLE, LOW);
    if (minutes) {
        logLine("deep sleep: button, or timer in %lu min\r\n", (unsigned long)minutes);
    } else {
        logLine("deep sleep: button only\r\n");
    }
    delay(100);
    guardStop();
    // this call also makes the build bundle the PA14 low-power image
    PowerSave.AON_WAKEPIN_WAKEUP_PA14();
    PowerSave.AONTimerDuration(minutes * 60UL * 1000UL);
    PowerSave.enable();
}

static bool showLights = false;

static void showSent() {
    if (showLights) rgb(0, 255, 0);
}

void setup() {
    Serial.begin(115200);
    PowerSave.begin(DEEPSLEEP_MODE);
    WakeCause cause = readWakeCause();
    hwBegin();

    const char *names[] = {"power on", "button", "timer"};
    logLine("\r\n=== button %s, built " __DATE__ " " __TIME__ ", slot %d, woke by: %s ===\r\n", firmwareVersion,
           runningSlot() == SLOT2 ? 2 : runningSlot() == SLOT1 ? 1 : 0, names[cause]);

    // before anything that could crash: has a freshly installed copy used up its chances?
    guardStart();
    uint32_t slot = runningSlot();
    if (slot && countBoot(slot)) {
        logLine("version %s did not work: going back to the previous one", firmwareVersion);
        if (revertSlot(slot)) {
            saveFailedLog();
            delay(500);
            restart();
        }
        logLine("no previous copy to go back to");
        confirmSlot(slot);
    }
#ifdef TEST_HANG
    logLine("TEST BUILD: hanging on purpose");
    static volatile bool hang = true;  // volatile: or the compiler drops everything after this
    while (hang) delay(1000);
#endif

    Press press = readPress(cause);
    const char *pressNames[] = {NULL, "single", "double", "long", NULL, NULL};
    if (pressNames[press]) logLine("press: %s\r\n", pressNames[press]);

    if (press == PRESS_RESET) {
        logLine("factory reset by button\r\n");
        settingsErase();
        delay(500);
        restart();
    }

    Settings settings;
    bool configured = settingsLoad(settings);
    if (!configured) logLine("no stored settings\r\n");

    // no password chosen yet (blank button, or settings from an older build): open setup network
    if (!configured || !settings.adminPassword[0]) {
        runPortal(settings, true);  // restarts the chip when settings are saved
        deepSleep(0);
        return;
    }

    if (press == PRESS_SETUP) {
        // on the LAN if the stored Wi-Fi works, otherwise the setup access point
        alive(90);
        scanForNames();
        rgb(255, 255, 255);
        if (joinWifi(settings, false)) {
            runLanPage(settings);
        } else {
            runPortal(settings, false);
        }
        deepSleep(settings.reportMinutes);
        return;
    }

    // a heartbeat stays dark, a press gives feedback
    showLights = cause != WAKE_TIMER;
    alive(90);
    if (showLights) rgb(255, 255, 255);

    bool sent = false;
    if (joinWifi(settings, true)) {
        IPAddress ip = WiFi.localIP();
        logLine("connected: %d.%d.%d.%d, signal %ld dBm, MAC %s\r\n", ip[0], ip[1], ip[2], ip[3], (long)WiFi.RSSI(),
               macString().c_str());
        uint32_t pinMv = batteryPinMillivolts();
        logLine("battery: %lu mV, %d %% (pin %lu mV)\r\n", (unsigned long)batteryMillivolts(pinMv),
                batteryPercent(pinMv), (unsigned long)pinMv);
        sent = sendReport(settings, pressNames[press], names[cause], pinMv, showSent);
        logLine("report %s\r\n", sent ? "SENT" : "FAILED");
        if (sent && slot) confirmSlot(slot);
    } else {
        logLine("could not join Wi-Fi (MAC %s). Hold the button 7 s for setup.\r\n", macString().c_str());
    }
    if (showLights && !sent) rgb(255, 0, 0);
    if (settings.flags & FLAG_DEBUG_LOG) {
        if (!sent) {
            saveFailedLog();
        } else {
            publishLog(settings);
        }
    }
    if (showLights) delay(1500);
    deepSleep(settings.reportMinutes);
}

void loop() {
    delay(1000);
}
