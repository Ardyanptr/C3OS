#pragma once
#include <Arduino.h>
#include <string>
#include "Controller.h"

enum { BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION, u8g2_font_5x7_tr };
inline void appHeartBeat() {}
struct MockDisplay {
    std::string keys, log;
    char key = '.';
    void clearBuffer() {}
    void setDrawColor(int) {}
    void setFontMode(int) {}
    void setFont(int) {}
    void drawHLine(int,int,int) {}
    void drawRFrame(int,int,int,int,int) {}
    void drawRBox(int,int,int,int,int) {}
    void drawFrame(int,int,int,int) {}
    void drawBox(int,int,int,int) {}
    void drawStr(int x, int y, const char* s) {
        assert(x >= 0 && x + 5 * strlen(s) <= 128 && y < 64);
        log += std::string(s) + "\n";
    }
    void sendChangedBuffer() {
        assert(!keys.empty());
        key = keys.front();
        keys.erase(0, 1);
        Controller::runVM();
    }
};
inline MockDisplay display;
inline int digitalRead(int pin) { return "udob"[pin] != display.key; }
