#pragma once
#include <Arduino.h>
#include <U8g2lib.h>
#include "desktop.h"
#include "component/process_manager.h"
#include "component/ui_.h"

extern C3OSDisplay display;

static int tm_selected = 0;
static bool tm_exit = false;

void showTaskManager() {
    tm_selected = 0;
    tm_exit = false;

    // Detach menu buttons
    btnUp.attachClick([]() {
        tm_selected--;
    });
    btnDown.attachClick([]() {
        tm_selected++;
    });
    btnOK.attachClick([]() {
        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        if (tm_selected >= 0 && tm_selected < procs.size()) {
            pm.setForeground(procs[tm_selected]->id);
        }
    });
    btnAction.attachClick([]() {
        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        if (tm_selected >= 0 && tm_selected < procs.size()) {
            pm.killProcess(procs[tm_selected]->id);
        }
    });
    btnAction.attachLongPressStart([]() {
        tm_exit = true;
    });

    while (!tm_exit) {
        btnUp.tick();
        btnDown.tick();
        btnOK.tick();
        btnAction.tick();

        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        if (procs.empty()) {
            display.clearBuffer();
            DesktopUI::window(display, 6, 8, 116, 48, "Task Manager");
            display.setFont(u8g2_font_6x10_tr);
            display.drawStr(10, 37, "No Background Apps");
            display.setFontMode(0);
            display.sendBuffer();
            if (millis() % 2000 > 1800) tm_exit = true; 
            vTaskDelay(10);
            continue;
        }

        if (tm_selected < 0) tm_selected = procs.size() - 1;
        if (tm_selected >= procs.size()) tm_selected = 0;

        display.clearBuffer();
        DesktopUI::titleBar(display, 0, 0, 128, "Task Manager");

        constexpr int rows = 3;
        const int first = max(0, tm_selected - rows + 1);
        const int end = min((int)procs.size(), first + rows);
        display.setFont(u8g2_font_5x7_tr);
        for (int i = first; i < end; ++i) {
            const int y = 15 + (i - first) * 12;
            const bool selected = i == tm_selected;
            if (selected) display.drawRBox(3, y, 122, 11, 3);
            display.setDrawColor(selected ? 0 : 1);

            DesktopUI::icon(display, 7, y + 2, DesktopUI::Icon::Grid);
            display.setClipWindow(17, y, 80, y + 11);
            display.drawStr(18, y + 8, procs[i]->name);
            display.setMaxClipWindow();

            char ramBuf[16];
            const UBaseType_t watermark = uxTaskGetStackHighWaterMark(procs[i]->handle);
            snprintf(ramBuf, sizeof(ramBuf), "%u", (unsigned)watermark);
            display.drawStr(121 - display.getStrWidth(ramBuf), y + 8, ramBuf);
            display.setDrawColor(1);
        }

        display.drawHLine(4, 52, 120);
        display.drawStr(5, 62, "OK: Switch  ACT: Kill");
        display.setFontMode(0);
        display.sendBuffer();
        vTaskDelay(10);
    }

    // Re-init menu buttons will happen in drawMenu or wherever we return
}
