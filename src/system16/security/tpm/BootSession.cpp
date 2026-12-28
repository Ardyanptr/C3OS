#include "component/C3EC.h"
#include "Session.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include "config/config.h"

namespace C3TPM {
namespace {
void page(const char* status, const char* line, const char* hint) {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(2, 9, "C3TPM / DEVELOPMENT");
    display.drawHLine(0, 13, 128);
    display.drawStr(2, 26, status);
    display.drawStr(2, 40, line);
    display.drawStr(2, 59, hint);
    display.sendBuffer();
}
void tick() {
    esp_task_wdt_reset();
    delay(15);
}
bool pressed(int pin) { return digitalRead(pin) == LOW; }
int key(uint32_t timeout) {
    uint32_t t = millis();
    while (millis() - t < timeout) {
        for (int p : {BUTTON_ACTION, BUTTON_OK, BUTTON_UP, BUTTON_DOWN}) {
            if (!pressed(p)) continue;
            tick();
            if (!pressed(p)) continue;
            while (pressed(p) && millis() - t < timeout) tick();
            return pressed(p) ? -1 : p;
        }
        tick();
    }
    return -1;
}
bool verifyOwner() {
    if (!LittleFS.begin(false)) return false;
    File f = LittleFS.open("/cfg/system_config.json");
    JsonDocument doc;
    if (!f || f.size() > 4096 || deserializeJson(doc, f)) return false;
    uint8_t diff = 0;
    for (int i = 0; i < 4; ++i) {
        auto value = doc["user_pin"][String("pin") + String(i + 1)].as<JsonVariantConst>();
        if (!value.is<uint8_t>() || value.as<uint8_t>() > 9) return false;
        int digit = 0;
        while (true) {
            char prompt[26];
            snprintf(prompt, sizeof(prompt), "Digit %d of 4     [ %d ]", i + 1, digit);
            page("Verify C3OS PIN", prompt, "UP/DN  OK next  ACT exit");
            int k = key(30000);
            if (k == BUTTON_OK) break;
            if (k != BUTTON_UP && k != BUTTON_DOWN) return false;
            digit = (digit + (k == BUTTON_UP ? 1 : 9)) % 10;
        }
        diff |= digit ^ value.as<uint8_t>();
    }
    return diff == 0;
}
void stop(const char* why) {
    C3EC::stage(EC::Stage::Fault);
    Serial.printf("[C3TPM] %s\n", why);
    page(why, "Boot paused. No format.", "OK: restart");
    while (key(30000) != BUTTON_OK) tick();
    esp_restart();
}
}  // namespace
void bootSession() {
    for (int pin : {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION}) pinMode(pin, INPUT_PULLUP);
    page("Checking EEPROM...", "Software provider", "No eFuse changes");
    const auto status = inspect();
    C3EC::stage(EC::Stage::TPM);
    Serial.printf("[C3TPM] Boot status %u\n", (unsigned)status);
    if (optionalDeviceMissing()) {
        page("EEPROM offline", "C3TPM unavailable", "Development boot");
        delay(1100);
        return;
    }
    if (status == State::StorageError) return stop("Storage / self-test error");
    if (status == State::IntegrityFailed) return stop("Invalid C3TPM records");
    if (status == State::Ready) {
        char label[26];
        snprintf(label, sizeof(label), "Device %.16s", deviceId());
        page("Ready / software", label, "Continuing boot...");
        delay(450);
        return;
    }
    const bool resume = status == State::Provisioning;
    if (!canEnroll()) {
        page("Legacy data detected", "Setup blocked", "Development boot");
        delay(1100);
        return;
    }
    page(resume ? "Setup interrupted" : "Not provisioned",
         resume ? "OK: resume setup" : "OK: admin setup",
         resume ? "ACT: hold boot" : "Wait: development boot");
    if (key(resume ? 30000 : 2200) != BUTTON_OK) {
        if (resume) return stop("Setup pending");
        return;
    }
    if (!verifyOwner()) {
        page("PIN / config rejected", "No enrollment", "Setup cancelled");
        delay(1000);
        if (resume) return stop("Setup pending");
        return;
    }
    page("Software key in NVS", resume ? "Verify saved backup" : "Backup 32 KiB to flash",
         "OK review   ACT cancel");
    if (key(30000) != BUTTON_OK) {
        if (resume) return stop("Setup pending");
        return;
    }
    page("Enroll this board?", "Write NVS and EEPROM", "UP confirm   ACT cancel");
    if (key(30000) != BUTTON_UP) {
        if (resume) return stop("Setup pending");
        return;
    }
    page("Saving & verifying...", "Keep power connected", "C3TPM setup");
    if (!enroll()) {
        lock();
        return stop("Setup failed / backup");
    }
    page("Enrollment verified", deviceId() + 16, "Continuing boot...");
    delay(1200);
}
}  // namespace C3TPM
