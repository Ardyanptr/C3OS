#pragma once
#include <Arduino.h>
#include <U8g2lib.h>

#include "config/config.h"
#include "desktop.h"
#include "jello.h"
#include "esp_task_wdt.h"

// Modal confirmation dialog shared by shutdown, restart and their emergency
// variants.
//
// It blocks until the user picks an option and draws its own frames, so the
// caller does not have to keep redrawing around it. Only the OK button is
// borrowed through OneButton; ACTION is polled straight from the GPIO so any
// bindings the caller already installed on it (action menu, "Back", ...) keep
// working the moment the dialog returns.
enum class DialogChoice : uint8_t { CANCEL, CONFIRM, EMERGENCY };

inline DialogChoice confirmDialog(const char* title, const char* line1, const char* line2) {
    static bool sDone = false;
    static DialogChoice sChoice = DialogChoice::CANCEL;

    sDone = false;
    sChoice = DialogChoice::CANCEL;

    btnOK.attachClick([]() {
        sChoice = DialogChoice::CONFIRM;
        sDone = true;
    });
    btnOK.attachLongPressStart([]() {
        sChoice = DialogChoice::EMERGENCY;
        sDone = true;
    });

    const unsigned long openedAt = millis();
    int lastY = -1;
    int lastWidth = 0;
    int lastHeight = 0;
    unsigned long lastFrame = openedAt;

    while (!sDone) {
        esp_task_wdt_reset();

        if (digitalRead(BUTTON_ACTION) == LOW) {
            while (digitalRead(BUTTON_ACTION) == LOW) {
                esp_task_wdt_reset();
                delay(10);
            }
            sChoice = DialogChoice::CANCEL;
            sDone = true;
        }

        const unsigned long now = millis();
        if (!sDone && (lastY < 0 || now - lastFrame >= DesktopUI::animationFrameInterval)) {
            lastFrame = now;
            const auto pose = DesktopUI::jelloWindow(3, 5, 122, 50, now - openedAt);
            const int y = min(pose.y, 64 - pose.height);
            if (y != lastY || pose.width != lastWidth || pose.height != lastHeight) {
                lastY = y;
                lastWidth = pose.width;
                lastHeight = pose.height;
                display.clearBuffer();
                DesktopUI::window(display, pose.x, y, pose.width, pose.height, title);
                display.setFont(u8g2_font_5x7_tr);
                if (line1) display.drawStr(9, y + 23, line1);
                if (line2) display.drawStr(9, y + 32, line2);
                DesktopUI::button(display, 11, y + 36, 44, "OK: Yes", true);
                DesktopUI::button(display, 62, y + 36, 54, "ACTION: No");
                display.sendChangedBuffer();
            }
        }

        btnOK.tick();
        delay(10);
    }

    // Hand the OK button back inert instead of leaving a stale handler armed
    btnOK.attachClick([]() {});
    btnOK.attachLongPressStart([]() {});
    btnOK.tick();

    // Leave the shared display state the way everything else expects it
    display.setDrawColor(1);
    display.setFontMode(0);
    display.setBitmapMode(0);

    esp_task_wdt_reset();
    return sChoice;
}
