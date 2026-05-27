#include <Arduino.h>
#include <LittleFS.h>
#include "hexpansion.h"

void setup() {
    Serial.begin(115200);

    if (!LittleFS.begin()) {
        Serial.println("LittleFS mount failed, formatting...");
        LittleFS.format();
        LittleFS.begin();
    }

    Hexpansion::begin();

    Serial.println("RP2040 hexpansion ready");
    Serial.println("Insert into a Tildagon badge slot to load the app");
}

void loop() {
    Hexpansion::update();
}
