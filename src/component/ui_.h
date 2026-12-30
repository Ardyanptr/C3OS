#pragma once
#include <Arduino.h>
#include <OneButton.h>
#include <U8g2lib.h>

#include "component/ui_enhancements.h"
#include "icons/icon.h"

#include "config/config.h"
#include "UI/desktop.h"

extern void drawMenu();

namespace UI {

using AlertCallback = void (*)();

struct Alert {
    char title[20];
    char col1[22];
    char col2[22];
    char col3[22];
    AlertCallback callback = nullptr;
};

inline Alert currentAlert;

// MAX TITLE: 19 CHAR, MAX MESSAGE: 63 CHAR (21 NEWLINE)
void showAlert(const char* title, const char* message_col1, const char* message_col2,
               const char* message_col3, AlertCallback cb = nullptr) {
    strncpy(currentAlert.title, title, sizeof(currentAlert.title) - 1);
    currentAlert.title[sizeof(currentAlert.title) - 1] = 0;

    strncpy(currentAlert.col1, message_col1, sizeof(currentAlert.col1) - 1);
    currentAlert.col1[sizeof(currentAlert.col1) - 1] = 0;

    strncpy(currentAlert.col2, message_col2, sizeof(currentAlert.col2) - 1);
    currentAlert.col2[sizeof(currentAlert.col2) - 1] = 0;

    strncpy(currentAlert.col3, message_col3, sizeof(currentAlert.col3) - 1);
    currentAlert.col3[sizeof(currentAlert.col3) - 1] = 0;

    display.clearBuffer();
    DesktopUI::window(display, 5, 3, 118, 57, currentAlert.title);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(11, 24, currentAlert.col1);
    display.drawStr(11, 33, currentAlert.col2);
    display.drawStr(11, 42, currentAlert.col3);
    DesktopUI::button(display, 38, 46, 34, "OK", true);
    DesktopUI::button(display, 76, 46, 41, "OK x2");
    display.setFontMode(0);
    UX::ButtonFeedback::update();
    UX::MemoryMonitor::drawMemoryBar();
    display.sendBuffer();

    btnOK.attachClick([]() {
        if (currentAlert.callback) {
            currentAlert.callback();
            currentAlert.callback = nullptr;
        }

        return;
    });

    btnOK.setClickTicks(400);
    btnOK.attachDoubleClick([]() {
        drawMenu();
        return;
    });
}

}  // namespace UI