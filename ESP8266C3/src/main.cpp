#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <SoftwareSerial.h>

#include "Beacon/beacon.h"
#include "HandleUartMessage.h"
#include "SystemMode.h"
#include "TelnetShell/TelnetShell.h"
#include "WiFiStorm/wifistorm.h"

extern "C" {
#include "user_interface.h"
}

#define RX_ESP32 12
#define TX_ESP32 13

SoftwareSerial esp32Serial(RX_ESP32, TX_ESP32);

void handleNormalMode() {
  static unsigned long lastHB = 0;
  if (millis() - lastHB > 8000) {
    lastHB = millis();
    esp32Serial.println("AVR8266:HEARTBEAT!");
  }
}

void setup() {
  Serial.begin(115200);
  esp32Serial.begin(115200);

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);

  LittleFS.begin();

  WiFi.setOutputPower(19.5);
  wifi_promiscuous_enable(0);

  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();

  esp32Serial.println("READY:C3_COPROCESSOR");
}

void loop() {
  handleUARTMessages();

  switch (currentMode) {
  case MODE_NORMAL:
    handleNormalMode();
    break;
  case MODE_BEACON_SPAM:
    handleBeaconSpamMode();
    break;
  case MODE_CHAOS_STORM:
    handleWiFiStorm();
    break;
  case MODE_ECHO_SNIFFER:
    handleSniffer();
    break;
  case MODE_TELNET_SHELL:
    handleTelnetShell();
    break;
  case MODE_IR_TRANSMITTER:
    break;
  case MODE_BENCHMARK:
    handleBenchmarkMode();
    break;
  case MODE_STOPPED:
    digitalWrite(LED_BUILTIN, HIGH);
    break;
  }

  delay(1);
}