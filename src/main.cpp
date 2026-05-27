#include <Arduino.h>
#include <LittleFS.h>
#include "hexpansion.h"

void setup() {
    pinMode(LED_BUILTIN, OUTPUT);

    if (!LittleFS.begin()) {
        LittleFS.format();
        LittleFS.begin();
    }

    Hexpansion::begin();
}

void loop() {
    Hexpansion::update();
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
    delay(500);
}
