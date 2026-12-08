// Restarts a hung button. The hardware watchdog allows 8 s at most, less than joining Wi-Fi can take, so a
// small task feeds it for as long as the code keeps moving its own deadline forward with alive().
#pragma once
#include <Arduino.h>
#include <wiring_watchdog.h>

extern "C" {
#include <sys_api.h>
}

static volatile unsigned long guardDeadline = 0;

// sys_reset() only arms a short watchdog and returns, so wait here for it to bite
__attribute__((noreturn)) inline void restart() {
    sys_reset();
    for (;;) delay(10);
}

inline void alive(unsigned long seconds) {
    guardDeadline = millis() + seconds * 1000UL;
}

static void guardTask(void *) {
    for (;;) {
        if ((long)(millis() - guardDeadline) >= 0) {
            printf("guard: no progress, restarting\r\n");
            restart();
        }
        wdt_reset();
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

inline void guardStart() {
    alive(60);
    wdt_enable(8000);
    if (xTaskCreate(guardTask, "guard", 1024, NULL, configMAX_PRIORITIES - 2, NULL) != pdPASS) wdt_disable();
}

// before deep sleep
inline void guardStop() {
    alive(3600);
    wdt_disable();
}
