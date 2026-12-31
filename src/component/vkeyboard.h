#pragma once
#include <Arduino.h>
#include <U8g2lib.h>
#include <OneButton.h>
#include <esp_task_wdt.h>

class VirtualKeyboard {
public:
    VirtualKeyboard(U8G2* display, OneButton* up, OneButton* down, OneButton* ok);
    String run(void (*heartbeat)() = nullptr);
    String runSensitive(void (*heartbeat)() = nullptr);
    String runTransient(void (*heartbeat)() = nullptr);

private:
    String edit(bool sensitive, void (*heartbeat)(), bool transient = false);
    U8G2* screen;
};
