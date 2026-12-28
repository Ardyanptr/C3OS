#pragma once
#include <Arduino.h>

#include "LittleFS.h"
#include "UI/desktop.h"
#include "config/config.h"
#include "config/var_declare.h"
#include "include/ComponentLib.h"
#include "include/CoreLib.h"
#include "include/EssentialAppLib.h"
#include "include/SystemCoreLib.h"
#include "include/UILib.h"
#include "include/WiFiAppLib.h"

extern int currentApp;
extern int anrApp;

extern uint32_t appLastBeat;
extern uint8_t anrSelect;

extern bool appRunning;
extern bool anrActive;
extern bool systemUIActive;

inline void killCurrentApp() {
    int fgId = ProcessManager::instance().getForegroundId();
    if (fgId != -1) {
        ProcessManager::instance().killProcess(fgId);
    }

    appRunning = false;
    currentApp = -1;
    anrActive = false;
    systemUIActive = true;

    drawMenu();
}

inline void drawANROverlay() {
    display.clearBuffer();
    DesktopUI::window(display, 5, 5, 118, 54, "Not Responding");
    display.setFont(u8g2_font_6x10_tr);
    if (anrApp >= 0 && anrApp < APP_COUNT) {
        display.setClipWindow(10, 18, 118, 39);
        display.drawStr(11, 32, appTable[anrApp].name);
        display.setMaxClipWindow();
    }
    DesktopUI::button(display, 13, 43, 43, "Wait", anrSelect == 0);
    DesktopUI::button(display, 63, 43, 52, "Force", anrSelect == 1);
    display.setFontMode(0);
    display.sendBuffer();
}

inline void anr_update_handler() {
    if (appRunning && !anrActive && !systemUIActive) {
        if (millis() - appLastBeat > 2000) {
            anrActive = true;
            anrApp = currentApp;
            anrSelect = 0;
        }
    }

    if (anrActive) {
        if (digitalRead(BUTTON_UP) == LOW || digitalRead(BUTTON_DOWN) == LOW) {
            anrSelect ^= 1;
            while (digitalRead(BUTTON_UP) == LOW || digitalRead(BUTTON_DOWN) == LOW) {
                delay(10);
                esp_task_wdt_reset();
            }
        }

        if (digitalRead(BUTTON_OK) == LOW) {
            while (digitalRead(BUTTON_OK) == LOW) {
                delay(10);
                esp_task_wdt_reset();
            }
            if (anrSelect == 0) {  // Wait
                appLastBeat = millis();
                anrActive = false;
            } else {  // Force Close
                killCurrentApp();
            }
        }

        if (digitalRead(BUTTON_ACTION) == LOW) {
            while (digitalRead(BUTTON_ACTION) == LOW) {
                delay(10);
                esp_task_wdt_reset();
            }
            appLastBeat = millis();
            anrActive = false;
        }

        return;
    }
}