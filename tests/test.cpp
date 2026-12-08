// Run with tests/run.sh
#include <arpa/inet.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "../button/battery.h"
#include "../button/fwinfo.h"
#include "../button/mqtt.h"

static void versions() {
    assert(isDowngrade("v1.2.3", "v1.2.2"));
    assert(isDowngrade("v1.10.0", "v1.9.9"));
    assert(!isDowngrade("v1.2.3", "v1.2.3"));
    assert(!isDowngrade("v1.2.3", "v1.3.0"));
    assert(isDowngrade("v1.2.3-2-gabc", "v1.2.3"));
    assert(!isDowngrade("v1.2.3", "v1.2.3-dirty"));
    assert(isDowngrade("v1.0.0", "1370599-dirty"));  // unnumbered over a release
    assert(!isDowngrade("1370599-dirty", "v0.0.1"));  // anything over a development build
    assert(!isDowngrade("v0.9.0-beta", "v0.9.0"));  // the final release follows its betas
    assert(isDowngrade("v0.9.0", "v0.9.0-beta"));
    assert(!isDowngrade("v0.9.0-beta", "v0.9.0-beta.2"));
    assert(isDowngrade("v0.9.0-rc.1", "v0.9.0-beta.3"));
    assert(!isDowngrade("v0.9.0-beta-2-gabc", "v0.9.0-rc"));
    assert(isDowngrade("v0.9.0-beta-2-gabc", "v0.9.0-beta"));
    Version v;
    assert(!parseVersion("v1.2", v) && !parseVersion("v1.2.3x", v) && !parseVersion("", v));
    puts("versions ok");
}

static void battery() {
    assert(batteryMillivolts(1516) == 3032);
    assert(batteryPercent(0) == 0 && batteryPercent(1750) == 0 && batteryPercent(1751) == 5);
    assert(batteryPercent(1800) == 5 && batteryPercent(1801) == 10 && batteryPercent(1840) == 10);
    assert(batteryPercent(1844) == 10 && batteryPercent(1845) == 15 && batteryPercent(1930) == 55);
    assert(batteryPercent(2014) == 95 && batteryPercent(2015) == 100 && batteryPercent(2100) == 100);
    puts("battery ok");
}

static void image(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    ImageScan scan;
    scan.begin();
    uint8_t buffer[1460];
    size_t got, total = 0;
    srand(1);
    while ((got = fread(buffer, 1, 1 + rand() % sizeof(buffer), f)) > 0) {
        scan.feed(buffer, got);
        total += got;
    }
    fclose(f);
    printf("image: %zu bytes, %d signatures, version '%s'\n", total, scan.signatures, scan.version);
    assert(scan.looksLikeButtonFirmware() && total <= FIRMWARE_MAX_SIZE);
}

static void mqtt(uint16_t port) {
    uint32_t local = inet_addr("127.0.0.1");
    Mqtt m;
    int refused = mqttConnect(m, local, port, "test", "user", "wrong");
    printf("wrong password gives %d\n", refused);
    assert(refused == 4 || refused == 5);
    mqttClose(m);
    assert(mqttConnect(m, local, port, "test", "user", "right") == 0);
    assert(mqttPublish(m, "t/action", "single", false));
    char big[700];
    memset(big, 'x', sizeof(big));
    big[sizeof(big) - 1] = 0;
    assert(mqttPublish(m, "t/long", big, true));  // two-byte length
    char log[3500];
    memset(log, 'y', sizeof(log));
    log[sizeof(log) - 1] = 0;
    assert(mqttPublish(m, "t/log", log, true));
    mqttClose(m);
    assert(mqttConnect(m, local, 1, "test", "", "") == MQTT_NO_CONNECTION);
    puts("mqtt ok");
}

int main(int argc, char **argv) {
    assert(argc == 3);
    setvbuf(stdout, NULL, _IONBF, 0);
    versions();
    battery();
    image(argv[1]);
    mqtt((uint16_t)atoi(argv[2]));
    return 0;
}
