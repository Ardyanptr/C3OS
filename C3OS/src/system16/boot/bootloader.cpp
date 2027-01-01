#include "bootloader.h"
#include "config/config.h"
#include <esp_task_wdt.h>

namespace {
enum Key { None, Up, Down, Action, Ok, Multiple };

Key readKey() {
    const bool up = !digitalRead(BUTTON_UP), down = !digitalRead(BUTTON_DOWN);
    const bool action = !digitalRead(BUTTON_ACTION), ok = !digitalRead(BUTTON_OK);
    if (up + down + action + ok > 1) return Multiple;
    return up ? Up : down ? Down : action ? Action : ok ? Ok : None;
}
}

BootMode BootloaderUI::showMenu(uint16_t autoBootSeconds) {
    for (int pin : {BUTTON_UP, BUTTON_DOWN, BUTTON_ACTION, BUTTON_OK}) pinMode(pin, INPUT_PULLUP);
    int selected = BL_BOOT_NORMAL;
    bool automatic = autoBootSeconds != 0;
    bool armed = true, confirmed = false;
    Key sample = None;
    unsigned long start = millis(), changed = start;
    int lastIndex = -1;
    unsigned lastSeconds = 0;

    for (;;) {
        esp_task_wdt_reset();
        const unsigned long now = millis();
        const Key key = readKey();
        // Stop the timer on the first edge, even during debounce near the deadline.
        if (key != None) automatic = false;
        if (key != sample) {
            sample = key;
            changed = now;
        }
        if (now - changed >= 25) {
            if (sample == None) {
                // Consume OK release before handing the buttons to the next screen.
                if (confirmed) return static_cast<BootMode>(selected);
                armed = true;
            } else if (armed) {
                armed = false;
                if (sample == Up) selected = (selected + BL_BOOT_COUNT - 1) % BL_BOOT_COUNT;
                if (sample == Down) selected = (selected + 1) % BL_BOOT_COUNT;
                if (sample == Action) selected = BL_BOOT_RCPM;
                if (sample == Ok) confirmed = true;
            }
        }
        const unsigned long elapsed = (now - start) / 1000;
        if (automatic && elapsed >= autoBootSeconds) return BL_BOOT_NORMAL;
        const unsigned remaining = automatic ? autoBootSeconds - elapsed : 0;
        if (lastIndex != selected || lastSeconds != remaining) {
            updateUI(selected, remaining);
            lastIndex = selected;
            lastSeconds = remaining;
        }
        delay(5);
    }
}

void BootloaderUI::updateUI(int selected, unsigned seconds) {
    static const char* const entries[] = {"C3OS", "Recovery", "RP2040 DFU", "RCPM / C3-DOS"};
    static_assert(sizeof(entries) / sizeof(entries[0]) == BL_BOOT_COUNT, "Missing boot target");
    display->setMaxClipWindow();
    display->clearBuffer();
    display->setDrawColor(1);
    display->setFontMode(1);
    display->setFont(u8g2_font_5x7_tr);
    display->drawStr(2, 7, "BOOT TARGET");
    char status[16];
    if (seconds) snprintf(status, sizeof(status), "C3OS %us", seconds);
    else strcpy(status, "Manual");
    display->drawStr(80, 7, status);
    display->drawHLine(0, 9, 128);
    for (int i = 0; i < BL_BOOT_COUNT; ++i) {
        int y = 11 + 11 * i;
        if (i == selected) display->drawRBox(1, y, 126, 10, 2);
        display->setDrawColor(i == selected ? 0 : 1);
        if (i == selected) display->drawStr(5, y+8, ">");
        display->drawStr(15, y+8, entries[i]);
        display->setDrawColor(1);
    }
    display->drawStr(2, 63, "OK:Boot  ACTION:RCPM");
    display->setFontMode(0);
    display->sendBuffer();
}
