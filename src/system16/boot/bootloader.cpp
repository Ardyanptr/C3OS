#include "bootloader.h"
#include <Arduino.h>
#include <esp_task_wdt.h>

// Static instance for callback access
BootloaderUI* BootloaderUI::instance = nullptr;

BootloaderUI::BootloaderUI(U8G2* disp, OneButton* up, OneButton* down, OneButton* ok)
    : display(disp),
      btnUp(up),
      btnDown(down),
      btnOK(ok),
      selectedIndex(0),
      startTime(0),
      menuActive(true) {
    instance = this;
}

BootMode BootloaderUI::showMenu(uint16_t autoBootSeconds) {
    startTime = millis();
    menuActive = true;
    int shownIndex = -1;
    unsigned long shownSeconds = 0;

    // Attach callbacks
    btnUp->attachClick(onUpClick);
    btnDown->attachClick(onDownClick);
    btnOK->attachClick(onOkClick);

    // Main menu loop
    while (menuActive) {
        esp_task_wdt_reset();
        btnUp->tick();
        btnDown->tick();
        btnOK->tick();

        const unsigned long elapsedSeconds = (millis() - startTime) / 1000;
        if (elapsedSeconds >= autoBootSeconds) {
            menuActive = false;
        } else {
            const unsigned long remaining = autoBootSeconds - elapsedSeconds;
            if (shownIndex != selectedIndex || shownSeconds != remaining) {
                updateUI(remaining);
                shownIndex = selectedIndex;
                shownSeconds = remaining;
            }
        }
        yield();
    }

    return bootModeFromIndex(selectedIndex);
}

void BootloaderUI::updateUI(unsigned long remaining) {
    const char* const entries[] = {"C3OS (Stable 1.0)", "C3OS Recovery", "DFU Mode", "RCPM"};
    display->clearBuffer();
    display->setDrawColor(1);
    display->setFontMode(1);
    display->setFont(u8g2_font_4x6_tr);
    display->drawStr(0, 6, "C3OS boot>");
    for (int i = 0; i < BL_BOOT_COUNT; ++i) {
        const int y = 14 + i * 8;
        if (i == selectedIndex) display->drawStr(0, y, ">");
        display->drawStr(8, y, entries[i]);
    }
    char countdown[32];
    snprintf(countdown, sizeof(countdown), "autoboot in %lu s", remaining);
    display->drawStr(0, 54, countdown);
    display->drawStr(0, 63, "UP/DOWN: select  OK: boot");
    display->setFontMode(0);
    display->sendBuffer();
}

void BootloaderUI::handleUp() {
    selectedIndex--;
    if (selectedIndex < 0) selectedIndex = BL_BOOT_COUNT - 1;
    startTime = millis();  // Reset timeout on activity
}

void BootloaderUI::handleDown() {
    selectedIndex++;
    if (selectedIndex >= BL_BOOT_COUNT) selectedIndex = 0;
    startTime = millis();  // Reset timeout on activity
}

void BootloaderUI::handleOk() { menuActive = false; }

void BootloaderUI::onUpClick() {
    if (instance) instance->handleUp();
}

void BootloaderUI::onDownClick() {
    if (instance) instance->handleDown();
}

void BootloaderUI::onOkClick() {
    if (instance) instance->handleOk();
}

void BootloaderUI::setSelection(BootMode mode) { selectedIndex = (int)mode; }

BootMode BootloaderUI::bootModeFromIndex(int idx) {
    switch (idx) {
        case 0:
            return BL_BOOT_NORMAL;
        case 1:
            return BL_BOOT_RECOVERY;
        case 2:
            return BL_BOOT_DFU;
        case 3:
            return BL_BOOT_RCPM;
        default:
            return BL_BOOT_NORMAL;
    }
}
