#include "CrashEngine.h"
#include <ArduinoJson.h>

const char* CrashEngine::LOG_PATH = "/cfg/crash_metrics.json";
const char* CrashEngine::CONFIG_PATH = "/cfg/crash_config.json";
bool CrashEngine::_coreDumpEnabled = true;

RTC_NOINIT_ATTR CrashLog rtcCrashLog;
RTC_NOINIT_ATTR uint32_t rtcCrashMagic;

#define CRASH_MAGIC 0x5AFE106

void CrashEngine::begin() {
    if (!LittleFS.begin(false)) {
        Serial.println("LittleFS Mount Failed");
        return;
    }

    if (LittleFS.exists(CONFIG_PATH)) {
        File f = LittleFS.open(CONFIG_PATH, "r");
        JsonDocument doc;
        deserializeJson(doc, f);
        _coreDumpEnabled = doc["coreDump"] | true;
        f.close();
    }

    if (rtcCrashMagic == CRASH_MAGIC) {
        if (_coreDumpEnabled) {
            saveLog(rtcCrashLog);
        }
        rtcCrashMagic = 0;
    }
}

void CrashEngine::captureCrash(const char* appName, uint32_t errorCode) {
    rtcCrashLog.valid = true;
    strncpy(rtcCrashLog.appName, appName, 31);
    rtcCrashLog.appName[31] = '\0';
    rtcCrashLog.freeHeap = ESP.getFreeHeap();
    rtcCrashLog.resetReason = ESP_RST_SW;
    rtcCrashLog.errorCode = errorCode;
    rtcCrashLog.timestamp = millis();

    rtcCrashMagic = CRASH_MAGIC;

    // Persist on the next boot, when memory is available again.
    Serial.printf("CRASH CAPTURED: %s, Code: 0x%X\n", appName, errorCode);

    delay(100);
    esp_restart();
}

bool CrashEngine::shouldEnterSafeMode() { return LittleFS.exists(LOG_PATH); }

bool CrashEngine::loadLog(CrashLog& log) {
    if (!LittleFS.exists(LOG_PATH)) return false;

    File f = LittleFS.open(LOG_PATH, "r");
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, f);
    f.close();

    if (error || !doc["app"].is<const char*>() || !doc["code"].is<uint32_t>()) {
        Serial.println("[Crash] Ignoring invalid report");
        LittleFS.rename(LOG_PATH, "/cfg/crash_metrics.bad");
        return false;
    }

    strncpy(log.appName, doc["app"] | "Unknown", 31);
    log.appName[31] = 0;
    log.freeHeap = doc["heap"] | 0;
    log.resetReason = doc["reason"] | 0;
    log.errorCode = doc["code"] | 0;
    log.timestamp = doc["time"] | 0;
    log.valid = true;

    return true;
}

void CrashEngine::clearAndReboot() {
    LittleFS.remove(LOG_PATH);
    rtcCrashMagic = 0;
    esp_restart();
}

void CrashEngine::setCoreDumpEnabled(bool enabled) {
    _coreDumpEnabled = enabled;
    File f = LittleFS.open(CONFIG_PATH, "w");
    JsonDocument doc;
    doc["coreDump"] = enabled;
    serializeJson(doc, f);
    f.close();
}

bool CrashEngine::isCoreDumpEnabled() { return _coreDumpEnabled; }

void CrashEngine::saveLog(const CrashLog& log) {
    if (!LittleFS.exists("/cfg")) LittleFS.mkdir("/cfg");
    File f = LittleFS.open(LOG_PATH, "w");
    if (!f) return;
    JsonDocument doc;
    doc["app"] = log.appName;
    doc["heap"] = log.freeHeap;
    doc["reason"] = log.resetReason;
    doc["code"] = log.errorCode;
    doc["time"] = log.timestamp;
    serializeJson(doc, f);
    f.close();
}

// Simulations
void CrashEngine::simulateMemoryLeak() {
    Serial.println("Simulating Memory Leak...");
    while (true) {
        void* p = malloc(1024);
        if (p == NULL) {
            captureCrash("SimLeak", 0x1EAC);
            break;
        }
        memset(p, 0xAA, 1024);
    }
}

void CrashEngine::simulateNullPointer() {
    Serial.println("Simulating Null Pointer...");
    int* p = NULL;
    *p = 123;
    captureCrash("SimNull", 0x0000);
}

void CrashEngine::simulateWatchdogTimeout() {
    Serial.println("Simulating Watchdog Timeout...");
    while (true) {
        // Halt
    }
}

void CrashEngine::simulateSelfDestruct() {
    Serial.println("!!! SIMULATING SELF-DESTRUCT !!!");
    captureCrash("SelfDestruct", 0xDE5701D);
}
