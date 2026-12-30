#include "Troops.h"

#include <esp_task_wdt.h>

#include <atomic>

#include "FileDigest.h"
#include "TroopsScan.h"
#include "component/service.h"
#include "config/config.h"

extern void appHeartBeat();

namespace Troops {
namespace {
constexpr char name[] = "Troops";
constexpr unsigned reserve = 24000;
unsigned interval = 60000;
char baseline[65]{};
std::atomic<bool> request{false};
std::atomic<bool> scanning{false};
std::atomic<unsigned> heartbeat{0};
std::atomic<const char*> pending{nullptr};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Report latest;
uint32_t lastScan = 0;

const char* label(Result r) {
    switch (r) {
        case Result::Clean:
            return "Integrity OK";
        case Result::Limited:
            return "No release hashes";
        case Result::Invalid:
            return "Invalid manifest";
        case Result::Changed:
            return "File changed";
        case Result::Unreadable:
            return "Missing or unreadable";
        case Result::LowMemory:
            return "Paused: low RAM";
        case Result::Stopped:
            return "Stopped";
        default:
            return "Waiting for scan";
    }
}

bool tick() {
    delay(1);
    return !serviceStopRequested(name) && ESP.getFreeHeap() >= reserve;
}

struct Reader {
    Result check(const char* path, const char* expected, unsigned size) {
        updateServiceHeartbeat(name);
        heartbeat.store(millis());
        delay(15);
        if (serviceStopRequested(name)) return Result::Stopped;
        if (ESP.getFreeHeap() < reserve) return Result::LowMemory;
        File f = LittleFS.open(path, "r");
        Result r = Result::Clean;
        if (!f || f.isDirectory() || !f.size())
            r = Result::Unreadable;
        else if (expected && size && f.size() != size)
            r = Result::Changed;
        f.close();
        if (expected && r == Result::Clean) {
            char digest[65];
            if (!C3Integrity::fileDigest(path, digest, tick)) {
                if (serviceStopRequested(name)) return Result::Stopped;
                if (ESP.getFreeHeap() < reserve) return Result::LowMemory;
                r = Result::Unreadable;
            } else if (strcmp(digest, expected))
                r = Result::Changed;
        }
        if (r != Result::Clean) Serial.printf("[Troops] %s: %s\n", label(r), path);
        return r;
    }
};

Report inspect() {
    Report report;
    if (ESP.getFreeHeap() < reserve + 10000) return {Result::LowMemory};
    File f = LittleFS.open(Publisher::config, "r");
    if (!f || f.isDirectory() || !f.size() || f.size() > Publisher::maxManifest) {
        report.issue(Result::Invalid, Publisher::config);
        return report;
    }
    JsonDocument manifest;
    auto error = deserializeJson(manifest, f);
    f.close();
    if (error == DeserializationError::NoMemory) return {Result::LowMemory};
    if (error || !*baseline) {
        report.issue(Result::Invalid, Publisher::config);
        return report;
    }
    Reader reader;
    Result status = reader.check(Publisher::config, baseline, 0);
    if (status != Result::Clean) {
        report.issue(status, Publisher::config);
        return report;
    }
    return scan(manifest.as<JsonVariantConst>(), reader);
}

void service(void*) {
    uint32_t due = millis() + 3000;
    while (!serviceStopRequested(name)) {
        updateServiceHeartbeat(name);
        heartbeat.store(millis());
        if (request.exchange(false) || int32_t(millis() - due) >= 0) {
            scanning.store(true);
            Report result = inspect();
            if (result.result != Result::Stopped) {
                portENTER_CRITICAL(&lock);
                bool changed = result.result != latest.result || result.issues != latest.issues ||
                               strcmp(result.first, latest.first);
                latest = result;
                lastScan = millis();
                portEXIT_CRITICAL(&lock);
                if (changed) {
                    Serial.printf("[Troops] %s | checked %u | issues %u | %s\n",
                                  label(result.result), result.checked, result.issues,
                                  result.first);
                    if (result.result == Result::Clean)
                        pending.store(nullptr);
                    else if (result.result == Result::Limited)
                        pending.store("Troops: limited checks");
                    else if (result.result == Result::LowMemory)
                        pending.store("Troops: low RAM");
                    else
                        pending.store("Troops: check files");
                }
            }
            scanning.store(false);
            due = millis() + (result.result == Result::LowMemory ? 10000 : interval);
        }
        delay(80);
    }
    heartbeat.store(0);
}
}  // namespace

void configure(int seconds) {
    if (seconds >= 30 && seconds <= 600) interval = seconds * 1000u;
}

void registerMonitor() {
    File f = LittleFS.open(Publisher::config, "r");
    bool bounded = f && f.size() && f.size() <= Publisher::maxManifest;
    f.close();
    if (bounded) C3Integrity::fileDigest(Publisher::config, baseline, [] { return true; });
    registerService(name, service, 5120, ServicePriority::PRIO_LOW);
}

const char* notification() { return pending.exchange(nullptr); }

void dashboard() {
    bool held = true;
    while (digitalRead(BUTTON_ACTION)) {
        appHeartBeat();
        esp_task_wdt_reset();
        uint32_t beat = heartbeat.load();
        bool active = beat && millis() - beat < 3000;
        bool pressed = !digitalRead(BUTTON_OK);
        if (pressed && !held && active && !scanning.load()) request.store(true);
        held = pressed;
        portENTER_CRITICAL(&lock);
        Report report = latest;
        uint32_t timestamp = lastScan;
        portEXIT_CRITICAL(&lock);
        char line[48];
        display.clearBuffer();
        display.setDrawColor(1);
        display.setFont(u8g2_font_6x10_tr);
        display.drawStr(1, 10, "TROOPS");
        display.drawStr(80, 10, active ? "ACTIVE" : "OFFLINE");
        display.drawHLine(1, 13, 126);
        display.setFont(u8g2_font_5x7_tr);
        display.drawStr(1, 24,
                        !active                             ? "Service unavailable"
                        : scanning.load() || request.load() ? "Scanning..."
                                                            : label(report.result));
        snprintf(line, sizeof(line), "%u checked   %u alerts", report.checked, report.issues);
        display.drawStr(1, 35, line);
        if (*report.first) {
            size_t len = strlen(report.first);
            display.drawStr(1, 46, report.first + (len > 25 ? len - 25 : 0));
        } else if (timestamp) {
            snprintf(line, sizeof(line), "Last scan: %lu s ago",
                     (unsigned long)((millis() - timestamp) / 1000));
            display.drawStr(1, 46, line);
        }
        display.drawStr(1, 61, active ? "OK Scan now    ACT Back" : "ACT Back");
        display.sendBuffer();
        delay(80);
    }
}
}  // namespace Troops

void runTroops() { Troops::dashboard(); }
