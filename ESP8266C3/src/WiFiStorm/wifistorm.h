#pragma once
#include <Arduino.h>
#include <SoftwareSerial.h>

#include "Beacon/beacon.h"

extern bool echoSnifferActive;
extern String echoSniferTargetSSID;
extern int targetChannel;
extern bool chaosActive;
extern unsigned long chaosEndTime;
extern unsigned long chaosLastReport;

extern SoftwareSerial esp32Serial;
extern uint8_t beaconPacket[128];
extern String ssid;

void handleWiFiStorm();
void handleSniffer();