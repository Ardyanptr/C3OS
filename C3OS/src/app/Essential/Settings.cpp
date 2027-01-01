#include "UI/desktop.h"
#include "Settings.h"
#include "UI/PhoneLink.h"
#include "component/PhoneService.h"
#include "system16/Desk.h"

#include <WiFi.h>
#include "esp_task_wdt.h"
#include "component/liveness.h"
#include "system16/esp826.h"
#include "system16/power_manager.h"
#include "component/hardware/eeprom.h"

extern PowerManager gPower;
extern uint32_t SLEEP_TIMEOUT;

Settings* Settings::instance = nullptr;

Settings::Settings() { instance = this; }

uint8_t calculateChecksum(const Settings::Data& d) {
    const uint8_t* ptr = (const uint8_t*)&d;
    uint8_t crc = 0;
    for (size_t i = 0; i < sizeof(Settings::Data) - 1; i++) {
        crc ^= ptr[i];
    }
    return crc;
}

// Exact layout of settings saved before the superSaver flag existed. Kept only
// so devices upgrade their stored settings instead of dropping to defaults.
struct __attribute__((packed)) LegacySettings {
    uint32_t signature;
    bool bluetooth;
    bool wifi;
    uint8_t wifiPower;
    uint8_t oledContrast;
    uint32_t sleepTimeout;
    uint8_t aodPin;
    uint8_t memFusion;
    uint16_t cpuFrequency;
    bool gameMode;
    bool fastboot;
    uint8_t proximityValue;
    bool BLEProximity;
    uint8_t checksum;
};

static bool legacyChecksumValid(const uint8_t* raw) {
    uint8_t crc = 0;
    for (size_t i = 0; i < sizeof(LegacySettings) - 1; i++) {
        crc ^= raw[i];
    }
    return ((const LegacySettings*)raw)->signature == 0x53455431 &&
           raw[sizeof(LegacySettings) - 1] == crc;
}

static void migrateFromLegacy(Settings::Data& d, const uint8_t* raw) {
    const LegacySettings* l = (const LegacySettings*)raw;

    d.signature = l->signature;
    d.bluetooth = l->bluetooth;
    d.wifi = l->wifi;
    d.wifiPower = l->wifiPower;
    d.oledContrast = l->oledContrast;
    d.sleepTimeout = l->sleepTimeout;
    d.aodPin = l->aodPin;
    d.memFusion = l->memFusion;
    d.cpuFrequency = l->cpuFrequency;
    d.gameMode = l->gameMode;
    d.fastboot = l->fastboot;
    d.proximityValue = l->proximityValue;
    d.BLEProximity = l->BLEProximity;
    d.superSaver = false;
    d.checksum = calculateChecksum(d);

    Serial.println("Settings migrated from legacy layout");
}

void Settings::onUp() { instance->flagUp = true; }
void Settings::onDown() { instance->flagDown = true; }
void Settings::onOK() { instance->flagOK = true; }
void Settings::onExit() { instance->flagExit = true; }

void Settings::begin() {
    static bool initialized = false;

    if (!initialized) {
        if (LittleFS.begin(false)) {
            load();
            apply();
            initialized = true;
        }
    }

    flagUp = flagDown = flagOK = flagExit = false;
    cursor = 0;
    editing = false;

    btnUp.attachClick(onUp);
    btnDown.attachClick(onDown);
    btnOK.attachClick(onOK);
    btnOK.attachLongPressStart(onExit);
}

void Settings::load() {
    Serial.println("Settings trying to appy load");

    bool success = false;

    if (loadFromEEPROM()) {
        success = true;
        Serial.println("Settings loaded from external EEPROM");
    }

    Serial.println("Settings trying to access LittleFS");
    if (!success && LittleFS.exists(SETTINGS_PATH)) {
        File file = LittleFS.open(SETTINGS_PATH, "r");
        if (file) {
            uint8_t raw[sizeof(Settings::Data)] = {0};
            size_t got = file.read(raw, sizeof(Settings::Data));

            if (got == sizeof(Settings::Data)) {
                const Settings::Data* candidate = (const Settings::Data*)raw;
                if (candidate->signature == 0x53455431 &&
                    candidate->checksum == calculateChecksum(*candidate)) {
                    memcpy(&data, raw, sizeof(Settings::Data));
                    success = true;
                    Serial.println("Settings loaded from LittleFS");
                }
            }

            if (!success && got == sizeof(LegacySettings) && legacyChecksumValid(raw)) {
                migrateFromLegacy(data, raw);
                success = true;
                save();  // rewrite in the current layout
            }

            file.close();
        }
    }

    if (!success) {
        data.signature = 0x53455431;
        data.bluetooth = false;
        data.wifi = true;
        data.wifiPower = 80;
        data.oledContrast = 150;
        data.sleepTimeout = 60000;
        data.aodPin = 3;
        data.memFusion = 0;
        data.cpuFrequency = 160;
        data.gameMode = false;
        data.fastboot = false;
        data.proximityValue = 100;
        data.BLEProximity = true;
        data.superSaver = false;
        data.checksum = calculateChecksum(data);
        Serial.println("Settings initialized to defaults");
    }
}

void Settings::save() {
    data.signature = 0x53455431;
    data.checksum = calculateChecksum(data);

    File file = LittleFS.open(SETTINGS_PATH, "w");
    if (file) {
        file.write((const uint8_t*)&data, sizeof(Data));
        file.close();
    }

    saveToEEPROM();
}

bool Settings::saveToEEPROM() {
    data.signature = 0x53455431;
    data.checksum = calculateChecksum(data);
    static_assert(sizeof(Data) <= 63, "Settings record overflow");
    return writeBlockSafe((uint8_t*)&data, sizeof(Data));
}

bool Settings::loadFromEEPROM() {
    uint8_t buffer[BLOCK_SIZE];
    if (readLastValidBlock(buffer, BLOCK_SIZE - 1)) {
        Data* candidate = (Data*)buffer;
        // superSaver is a bool: a value above 1 means the block still uses the
        // legacy layout and the byte there is the old checksum.
        if (candidate->signature == 0x53455431 && candidate->superSaver <= 1 &&
            candidate->checksum == calculateChecksum(*candidate)) {
            memcpy(&data, buffer, sizeof(Data));
            return true;
        }

        if (legacyChecksumValid(buffer)) {
            migrateFromLegacy(data, buffer);
            save();  // rewrite in the current layout
            return true;
        }
    }
    return false;
}

uint32_t Settings::effectiveSleepTimeout() const {
    uint32_t timeout = max<uint32_t>(10000u, data.sleepTimeout);
    if (data.superSaver) {
        timeout = min<uint32_t>(timeout, SUPER_SAVER_SLEEP_CAP_MS);
    }
    return timeout;
}

void Settings::loadSettings() {
    load();
    apply();
}

void Settings::apply() {
    const bool saver = data.superSaver;

    // Super Saver overrides the user's own power choices; everything else
    // keeps using them as configured.
    display.setContrast(saver ? min<uint16_t>(data.oledContrast, SUPER_SAVER_CONTRAST)
                              : data.oledContrast);

    if (saver) {
        WiFi.mode(WIFI_OFF);
        PhoneLink::shutdown();
    } else {
        // Start BLE before WiFi allocates its buffers during boot.
        if (!data.wifi) WiFi.mode(WIFI_OFF);
        PhoneLink::enable(data.bluetooth);
        if (data.wifi) {
            // Set modem sleep before WiFi starts; ESP-IDF requires it whenever
            // the BLE controller is active for radio coexistence.
            if (data.bluetooth) WiFi.setSleep(true);
            WiFi.mode(WIFI_STA);
            WiFi.setTxPower((wifi_power_t)(data.wifiPower / 5));
        }
    }

    if (data.memFusion == 0 || data.memFusion == 3) {
        Serial1.println("avr32:fusion-off");
    } else if (data.memFusion == 1) {
        Serial1.println("avr32:fusion-on:32");
    } else if (data.memFusion == 2) {
        Serial1.println("avr32:fusion-on:64");
    }

    setCpuFrequencyMhz(saver ? SUPER_SAVER_CPU_MHZ : data.cpuFrequency);

    if (saver) {
        gPower.setProfile(PowerManager::UltraSaver);
    } else if (data.gameMode) {
        gPower.setProfile(PowerManager::Performance);
    } else {
        gPower.setProfile(PowerManager::Balanced);
    }

    SLEEP_TIMEOUT = effectiveSleepTimeout();
}

void Settings::draw() {
    display.clearBuffer();

    constexpr int visibleItems = 4;
    static float scrollY = 0.0f;
    const int target = max(0, cursor - visibleItems + 1) * itemHeight;
    if (abs(target - scrollY) > visibleItems * itemHeight) scrollY = target;
    scrollY += (target - scrollY) * 0.3f;

    DesktopUI::titleBar(display, 0, 0, 128, "Settings");
    display.setClipWindow(2, 13, 126, 62);
    const char* labels[] = {"Bluetooth", "WiFi Status", "TX Power",   "Brightness", "Sleep",
                            "AOD Wake",  "Mem Fusion",  "CPU Freq",   "Game Mode",  "Fastboot",
                            "Proximity", "Find My",     "Super Saver", "Phone Link"};

    display.setFont(u8g2_font_6x10_tr);
    for (uint8_t i = 0; i < totalItems; ++i) {
        const int yPos = 23 + i * itemHeight - (int)roundf(scrollY);
        if (yPos < 13 || yPos > 70) continue;

        display.setDrawColor(1);
        if (i == cursor) display.drawRBox(3, yPos - 9, 122, 12, 3);
        display.setDrawColor(i == cursor ? 0 : 1);
        display.drawStr(7, yPos, labels[i]);

        char buf[20] = ">";
        if (i == 0)
            strcpy(buf, data.bluetooth ? "ON" : "OFF");
        else if (i == 1)
            strcpy(buf, data.wifi ? "ON" : "OFF");
        else if (i == 2)
            snprintf(buf, sizeof(buf), "%d%%", data.wifiPower);
        else if (i == 3)
            snprintf(buf, sizeof(buf), "%d", data.oledContrast);
        else if (i == 4)
            snprintf(buf, sizeof(buf), "%lus", (unsigned long)(data.sleepTimeout / 1000));
        else if (i == 5)
            snprintf(buf, sizeof(buf), "GPIO %d", data.aodPin);
        else if (i == 6) {
            if (data.memFusion == 0)
                strcpy(buf, "OFF");
            else if (data.memFusion == 1)
                strcpy(buf, "32KB");
            else if (data.memFusion == 2)
                strcpy(buf, "64KB");
            else
                strcpy(buf, "EC 64K");
        } else if (i == 7) {
            snprintf(buf, sizeof(buf), "%dMHz", data.cpuFrequency);
        } else if (i == 8) {
            strcpy(buf, data.gameMode ? "ON" : "OFF");
        } else if (i == 9) {
            strcpy(buf, data.fastboot ? "ON" : "OFF");
        } else if (i == 10) {
            snprintf(buf, sizeof(buf), "%dmm", data.proximityValue);
        } else if (i == 11) {
            strcpy(buf, data.BLEProximity ? "ON" : "OFF");
        } else if (i == 12) {
            strcpy(buf, data.superSaver ? "ON" : "OFF");
        }

        if (editing && i == cursor) {
            char editBuf[30];
            snprintf(editBuf, sizeof(editBuf), "[%s]", buf);
            display.drawStr(123 - display.getStrWidth(editBuf), yPos, editBuf);
        } else {
            display.drawStr(123 - display.getStrWidth(buf), yPos, buf);
        }
    }
    display.setMaxClipWindow();
    display.setDrawColor(1);
    display.setFontMode(0);
    display.sendChangedBuffer();
}

void Settings::handleInput() {
    if (flagUp) {
        flagUp = false;
        if (!editing) {
            cursor = (cursor == 0) ? (totalItems - 1) : cursor - 1;
        } else {
            if (cursor == 2) data.wifiPower = (data.wifiPower >= 100) ? 100 : data.wifiPower + 10;
            if (cursor == 3) {
                data.oledContrast = (data.oledContrast >= 255) ? 255 : data.oledContrast + 15;
                display.setContrast(data.oledContrast);
            }
            if (cursor == 4) data.sleepTimeout += 10000;
            if (cursor == 5) data.aodPin = (data.aodPin >= 3) ? 0 : data.aodPin + 1;
            if (cursor == 6) data.memFusion = (data.memFusion >= 3) ? 0 : data.memFusion + 1;
            if (cursor == 7)
                data.cpuFrequency = (data.cpuFrequency >= 160) ? 80 : data.cpuFrequency + 40;
            if (cursor == 10)
                data.proximityValue = (data.proximityValue >= 255) ? 0 : data.proximityValue + 5;
        }
    }

    if (flagDown) {
        flagDown = false;
        if (!editing) {
            cursor = (cursor == (totalItems - 1)) ? 0 : cursor + 1;
        } else {
            if (cursor == 2) data.wifiPower = (data.wifiPower <= 10) ? 0 : data.wifiPower - 10;
            if (cursor == 3) {
                data.oledContrast = (data.oledContrast <= 20) ? 20 : data.oledContrast - 15;
                display.setContrast(data.oledContrast);
            }
            if (cursor == 4) {
                uint32_t current = data.sleepTimeout;
                data.sleepTimeout = (current <= 10000) ? 10000 : current - 10000;
            }

            if (cursor == 5) data.aodPin = (data.aodPin <= 0) ? 3 : data.aodPin - 1;
            if (cursor == 6) data.memFusion = (data.memFusion == 0) ? 3 : data.memFusion - 1;
            if (cursor == 7)
                data.cpuFrequency = (data.cpuFrequency <= 80) ? 160 : data.cpuFrequency - 40;
            if (cursor == 10)
                data.proximityValue = (data.proximityValue <= 0) ? 255 : data.proximityValue - 5;
        }
    }

    if (flagOK) {
        flagOK = false;
        // Toggle rows: no value editing, one click flips the state
        if (cursor == 0 || cursor == 1 || cursor == 8 || cursor == 9 || cursor == 11 ||
            cursor == 12) {
            if (cursor == 0) data.bluetooth = !data.bluetooth;
            if (cursor == 1) data.wifi = !data.wifi;
            if (cursor == 8) data.gameMode = !data.gameMode;
            if (cursor == 9) data.fastboot = !data.fastboot;
            if (cursor == 11) data.BLEProximity = !data.BLEProximity;
            if (cursor == 12) {
                data.superSaver = !data.superSaver;
                Liveness::Notifications::show(data.superSaver ? "Super Saver: ON"
                                                              : "Super Saver: OFF");
            }

            save();
            apply();
        } else {
            editing = !editing;
            if (!editing) {
                save();
                apply();
            }
        }
    }

    if (flagExit) {
        flagExit = false;
        isRunning = false;
    }
}

void Settings::run() {
    isRunning = true;
    PhoneLinkUI::Panel phone;
    bool inPhone = false;
    static bool back;
    back = false;
    btnAction.attachClick([]() { back = true; });
    btnAction.attachLongPressStop([]() { back = true; });
    while (isRunning) {
        appHeartBeat();
        btnUp.tick(!digitalRead(BUTTON_UP) || deskPressed(BUTTON_UP));
        btnDown.tick(!digitalRead(BUTTON_DOWN) || deskPressed(BUTTON_DOWN));
        btnOK.tick(!digitalRead(BUTTON_OK) || deskPressed(BUTTON_OK));
        btnAction.tick(!digitalRead(BUTTON_ACTION) || deskPressed(BUTTON_ACTION));
        if (flagExit) break;
        if (inPhone) {
            using Key = PhoneLinkUI::Key;
            const auto k = back ? Key::Back : flagOK ? Key::OK :
                           flagUp ? Key::Up : flagDown ? Key::Down : Key::None;
            flagUp = flagDown = flagOK = false;
            inPhone = phone.tick(k);
        } else if (flagOK && cursor == totalItems - 1 && !editing) {
            flagOK = false;
            inPhone = true;
            phone.begin();
        } else {
            handleInput();
        }
        back = false;
        if (!inPhone) draw();

        esp_task_wdt_reset();
        delay(10);
    }
    phone.end();
    isRunning = false;
    drawMenu();
}

Settings::Data& Settings::get() { return data; }
