#pragma once
#include "system16/security/tpm/C3TPM.h"
#include <Arduino.h>
#include "desktop.h"

#include "config/config.h"
#include "config/var_declare.h"
#include "crash_handler.h"
#include "icons/icon.h"

inline void C3OSRecovery() {
    size_t currentHeap = ESP.getFreeHeap();
    uint8_t errorCode = (uint8_t)esp_reset_reason();

    String pCap = "PCAP: <" + crashID() + ">";
    String mill = "MILL: <0x" + String(millis()) + ">";
    String cap = "CAP  : <0x" + String(currentHeap % 1000) + ">";
    String pca = "PC-A: <0x" + String(errorCode) + ">";

    display.clearBuffer();
    display.setFontMode(1);
    display.setBitmapMode(1);
    DesktopUI::titleBar(display, 0, 0, 128, "C3OS Recovery");
    display.setFont(u8g2_font_5x8_tr);
    display.drawStr(5, 21, "Checking EEPROM...");
    display.sendBuffer();

    display.drawStr(5, 29, "Dumping...");
    display.sendBuffer();
    String dump = createDump(pCap, mill, cap, pca);
    if (NVRAM::saveRecovery(dump.c_str(), dump.length())) {
        display.drawStr(115, 29, "OK");
        display.sendBuffer();
    }

    display.drawStr(5, 37, "Checking Device...");
    display.sendBuffer();

    const char* chipModel = ESP.getChipModel();
    uint8_t chipRev = ESP.getChipRevision();

    String chipRevision = String(chipRev);
    String chipModels = String(chipModel);

    if (chipRevision == String(BOARD_REV) || chipModels == String(BOARD_ATTACHED)) {
        display.drawStr(115, 37, "OK");
        display.sendBuffer();
    }

    display.drawStr(5, 45, "Reloading component");
    display.sendBuffer();
    stopAllService();
    delay(500);
    startService();
    display.drawStr(115, 45, "OK");
    display.sendBuffer();

    DesktopUI::button(display, 5, 52, 63, "OK: Reboot", true);
    display.sendBuffer();

    btnOK.attachClick([]() { ESP.restart(); });
    while (true) {
        btnOK.tick();

        delay(2);
        yield();
        esp_task_wdt_reset();
    }

    display.sendBuffer();
}