#include <Arduino.h>
#include "../../shared/C3Mind.h"

#include <ESP8266WiFi.h>
#include <LittleFS.h>

#include "Beacon/beacon.h"
#include "HandleUartMessage.h"
#include "SystemMode.h"
#include "TelnetShell/TelnetShell.h"
#include "WiFiStorm/wifistorm.h"

#include "HandleUartMessage.h"

#define RP2040_RESET 4

SystemMode currentMode = MODE_NORMAL;

uint64_t esp8266BenchIters = 0;

String fusionBuffer = "";
const String SWAP_DIR = "/swap/";
bool isFusionEnabled = false;

std::map<int, String> vRAM;

void sendStatus(String status) { esp32Serial.println("STATUS:" + status); }

void handleUARTMessages() {
  if (!esp32Serial.available())
    return;
  String msg = esp32Serial.readStringUntil('\n');
  msg.trim();
  if (msg.length() == 0)
    return;

  if (msg.startsWith("MIND1:")) {
    int split = msg.indexOf(':', 6);
    if (split < 7 || msg.length() - split - 1 > C3Mind::MaxText) return;
    int id = msg.substring(6, split).toInt();
    C3Mind::Tokens tokens;
    if (id < 1 || id > 255 || !tokens.parse(msg.c_str()+split+1)) return;
    static C3Mind::Model model(53);
    esp32Serial.println(String("MIND1:") + id + ":" + String(model.classify(tokens)));
    return;
  }

  Serial.println("<< ESP32: " + msg);
  String lowerMsg = msg;
  lowerMsg.toLowerCase();

  // AVR32 Blocks Command
  if (lowerMsg.startsWith("avr32:")) {
    if (lowerMsg == "avr32:beaconspam") {
      currentMode = MODE_BEACON_SPAM;
      setPromiscuous(true);
      sendStatus("BeaconSpam_STARTED");
    } else if (lowerMsg == "avr32:stopforce") {
      setPromiscuous(false);
      echoSnifferActive = false;
      currentMode = MODE_STOPPED;
      WiFi.mode(WIFI_OFF);
      sendStatus("FORCE_STOPPED");
    } else if (lowerMsg == "avr32:bench-start") {
      esp8266BenchIters = 0;
      currentMode = MODE_BENCHMARK;
      digitalWrite(LED_BUILTIN, LOW);
      sendStatus("BENCH_STARTED");
    } else if (lowerMsg == "avr32:bench-stop") {
      currentMode = MODE_NORMAL;
      for (int i = 0; i < 3; i++) {
        digitalWrite(LED_BUILTIN, LOW);
        delay(80);
        digitalWrite(LED_BUILTIN, HIGH);
        delay(80);
      }
      char buf[32];
      snprintf(buf, sizeof(buf), "%llu", esp8266BenchIters);
      esp32Serial.print("BENCH:RESULT:");
      esp32Serial.println(buf);
    } else if (lowerMsg == "avr32:telnet-start") {
      setPromiscuous(false);
      WiFi.mode(WIFI_AP);
      if (WiFi.softAP("C3OS_Remote_Shell", "123456789")) {
        telnetServer.begin();
        telnetActive = true;
        currentMode = MODE_TELNET_SHELL;
        esp32Serial.println("TELNET_OK");
      }
    } else if (lowerMsg.startsWith("avr32:fusion-")) {
      if (lowerMsg.indexOf("-on:") != -1) {
        isFusionEnabled = true;
        if (!LittleFS.begin()) {
          sendStatus("FUSION_SWAP_ERR");
          return;
        }
        if (!LittleFS.exists("/swap"))
          LittleFS.mkdir("/swap");
        sendStatus("FUSION_ENABLED_" + msg.substring(16));
      } else {
        isFusionEnabled = false;
        vRAM.clear();
        sendStatus("FUSION_DISABLED");
      }
    } else if (lowerMsg == "avr32:blink") {
      digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
    } else if (lowerMsg == "rp2040:reset") {
      pinMode(4, OUTPUT);
      digitalWrite(4, LOW);
      delay(100); // tahan reset

      pinMode(4, INPUT); // release
      delay(200);
    } else if (lowerMsg == "rp2040:holdrp2040") {
      pinMode(D2, OUTPUT);
      digitalWrite(D2, HIGH);
    }
  }

  // Memory Blocks (Fusion and LittleFS)
  else if (lowerMsg.startsWith("mem:")) {
    if (!isFusionEnabled && lowerMsg != "avr32:mem-clear") {
      esp32Serial.println("MEM:ERR:FUSION_OFF");
      return;
    }

    if (lowerMsg.startsWith("mem:push:")) {
      if (lowerMsg.startsWith("mem:push:99:")) {
        if (lowerMsg.endsWith(":start")) {
          fusionBuffer = "";
          sendStatus("READY");
        } else if (lowerMsg.indexOf(":add:") != -1) {
          fusionBuffer += msg.substring(16) + "\n";
        } else if (lowerMsg.endsWith(":end")) {
          vRAM[99] = fusionBuffer;
          esp32Serial.println("MEM:OK:99");
        }
      } else {
        int firstColon = lowerMsg.indexOf(':', 9);
        int secondColon = lowerMsg.indexOf(':', firstColon + 1);
        int slot = msg.substring(firstColon + 1, secondColon).toInt();
        String data = msg.substring(secondColon + 1);
        vRAM[slot] = data;
        if (slot > 50) {
          File f = LittleFS.open(SWAP_DIR + String(slot), "w");
          if (f) {
            f.print(data);
            f.close();
          }
        }
        esp32Serial.println("MEM:OK:" + String(slot));
      }
    } else if (lowerMsg.startsWith("mem:pull:")) {
      int slot = msg.substring(9).toInt();
      String res = "MEM:NULL";
      if (vRAM.count(slot))
        res = vRAM[slot];
      else if (LittleFS.exists(SWAP_DIR + String(slot))) {
        File f = LittleFS.open(SWAP_DIR + String(slot), "r");
        res = f.readString();
        f.close();
      }
      esp32Serial.print(res);
      if (slot == 99)
        esp32Serial.write(4);
      esp32Serial.println();
    }
  }

  // Others Block
  else if (lowerMsg.startsWith("avr32-echo-sniff:ssid:")) {
    echoSniferTargetSSID = msg.substring(22);
    echoSnifferActive = true;
    currentMode = MODE_ECHO_SNIFFER;
    esp32Serial.println("ECHO:SET:" + echoSniferTargetSSID);
  } else if (lowerMsg.startsWith("to_tnet:") && telnetActive &&
             telnetClient.connected()) {
    telnetClient.println(msg.substring(8));
    telnetClient.print("ESP32-C3> ");
  } else if (lowerMsg == "avr32:get-heap") {
    esp32Serial.print("Heap: ");
    esp32Serial.println(ESP.getFreeHeap());
  } else if (lowerMsg == "avr32:get-uptime") {
    esp32Serial.print("Uptime: ");
    esp32Serial.println(millis() / 1000);
  } else if (lowerMsg == "avr:blink") {
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  }

  // ESP8266 File System Access
  else if (lowerMsg == "esp:list") {
    if (!LittleFS.begin()) {
      esp32Serial.println("ERR:FS_MOUNT_FAIL");
      return;
    }
    Dir dir = LittleFS.openDir("/");
    while (dir.next()) {
      esp32Serial.print(dir.fileName());
      esp32Serial.print(",");
      esp32Serial.println(dir.fileSize());
    }
    esp32Serial.println("OK");
  }

  // Prism Launcher
  else if (lowerMsg == "avr32:prism_launch") {
    esp32Serial.println("Prism Launcher was queued to launch");
  }
}

void handleBenchmarkMode() {
  static unsigned long lastReport = 0;
  static int blinkCounter = 0;
  for (int i = 0; i < 50; i++) {
    double zx = 0, zy = 0, tmp;
    double px = (double)((millis() % 256) - 64) / 1200.0 - 0.743643887037158;
    double py = (double)((millis() % 128) - 32) / 1200.0 + 0.131825904206497;
    int iter = 0;
    while (zx * zx + zy * zy < 4.0 && iter < 1024) {
      tmp = zx * zx - zy * zy + px;
      zy = 2.0 * zx * zy + py;
      zx = tmp;
      iter++;
    }
    esp8266BenchIters += iter;
  }
  blinkCounter++;
  digitalWrite(LED_BUILTIN, (blinkCounter & 4) ? LOW : HIGH);
  yield();
  if (millis() - lastReport > 5000) {
    lastReport = millis();
    for (int i = 0; i < 2; i++) {
      digitalWrite(LED_BUILTIN, LOW);
      delay(50);
      digitalWrite(LED_BUILTIN, HIGH);
      delay(50);
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%llu", esp8266BenchIters);
    esp32Serial.print("BENCH:PROGRESS:");
    esp32Serial.println(buf);
  }
}