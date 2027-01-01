#pragma once
#include <Arduino.h>
#include <SoftwareSerial.h>

extern SoftwareSerial esp32Serial;

void setPromiscuous(bool enable);
void sendBeacon(const String &ssid, uint8_t macSuffix);
void handleBeaconSpamMode();