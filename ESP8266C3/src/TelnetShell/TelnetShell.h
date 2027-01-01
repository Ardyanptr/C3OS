#pragma once
#include <Arduino.h>

#include <WiFiServer.h>
#include <WiFiClient.h>

#include <SoftwareSerial.h>

extern WiFiServer telnetServer;
extern WiFiClient telnetClient;
extern bool telnetActive;
extern bool routeToESP32;

extern SoftwareSerial esp32Serial;

void handleTelnetShell();