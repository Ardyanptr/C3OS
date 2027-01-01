#pragma once
#include <Arduino.h>

#include <SoftwareSerial.h>
#include <map>

extern SoftwareSerial esp32Serial;

extern String fusionBuffer;
extern const String SWAP_DIR;
extern bool isFusionEnabled;

void handleUARTMessages();
extern uint64_t esp8266BenchIters;
void handleBenchmarkMode();