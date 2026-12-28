#pragma once
#include <Arduino.h>
#include <U8g2lib.h>
#include "desktop.h"
#include "component/process_manager.h"
#include "component/ui_.h"

#include "system16/prism/Prism.h"
#include "app/Essential/PrismLauncher.h"
#include <esp_task_wdt.h>
extern C3OSDisplay display;

extern void runApp(int index);
static int tm_app;
static int tm_selected = 0;
static bool tm_exit = false;
static Prism::Link tm_links[Prism::MaxSlots];
static int tm_count, tm_slot;

void showTaskManager() {
    tm_selected = 0;
    tm_exit = false;
    tm_slot = -1;
    tm_app = -1;
    tm_count = Prism::Engine::get().links(tm_links, false);

    // Detach menu buttons
    btnUp.attachClick([]() { tm_selected--; });
    btnDown.attachClick([]() { tm_selected++; });
    btnOK.attachClick([]() {
        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        if (tm_selected >= 0 && tm_selected < procs.size()) {
            tm_app = procs[tm_selected]->appIndex;
            tm_exit = true;
        } else if (tm_selected >= (int)procs.size() && tm_selected < (int)procs.size() + tm_count) {
            tm_slot = tm_links[tm_selected - procs.size()].slot;
            tm_exit = true;
        }
    });
    btnAction.attachClick([]() {
        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        if (tm_selected >= 0 && tm_selected < procs.size()) {
            pm.killProcess(procs[tm_selected]->id);
        } else if (tm_selected >= (int)procs.size() && tm_selected < (int)procs.size() + tm_count) {
            Prism::Engine::get().request(tm_links[tm_selected - procs.size()].slot,
                                         Prism::Action::Stop);
        }
    });
    btnAction.attachLongPressStart([]() { tm_exit = true; });

    while (!tm_exit) {
        esp_task_wdt_reset();
        btnUp.tick();
        btnDown.tick();
        btnOK.tick();
        btnAction.tick();
        if (tm_exit) break;

        auto& pm = ProcessManager::instance();
        auto& procs = pm.getProcesses();
        pm.update();
        int total = (int)procs.size() + tm_count;
        if (!total) {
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

        if (tm_selected < 0) tm_selected = total - 1;
        if (tm_selected >= total) tm_selected = 0;

        display.clearBuffer();
        DesktopUI::titleBar(display, 0, 0, 128, "Task Manager");

        constexpr int rows = 3;
        const int first = max(0, tm_selected - rows + 1);
        const int end = min(total, first + rows);
        display.setFont(u8g2_font_5x7_tr);
        for (int i = first; i < end; ++i) {
            const int y = 15 + (i - first) * 12;
            const bool selected = i == tm_selected;
            if (selected) display.drawRBox(3, y, 122, 11, 3);
            display.setDrawColor(selected ? 0 : 1);

            DesktopUI::icon(display, 7, y + 2, DesktopUI::Icon::Grid);
            display.setClipWindow(17, y, 80, y + 11);
            bool logical = i >= (int)procs.size();
            int link = i - (int)procs.size();
            display.drawStr(18, y + 8, logical ? tm_links[link].label : procs[i]->name);
            display.setMaxClipWindow();

            char ramBuf[16];
            if (logical) {
                Prism::View v;
                if (!Prism::Engine::get().snapshot(tm_links[link].slot, v)) continue;
                const char* status[] = {"", "Stop", "Start", "Run", "Pause", "Error"};
                snprintf(ramBuf, sizeof(ramBuf), "%s",
                         v.retryPending ? "Retry" : status[(int)v.state]);
            } else {
                const UBaseType_t watermark = uxTaskGetStackHighWaterMark(procs[i]->handle);
                snprintf(ramBuf, sizeof(ramBuf), "%u", (unsigned)watermark);
            }
            display.drawStr(121 - display.getStrWidth(ramBuf), y + 8, ramBuf);
            display.setDrawColor(1);
        }

        display.drawHLine(4, 52, 120);
        display.drawStr(5, 62, "OK: Open  ACT: Stop");
        display.setFontMode(0);
        display.sendBuffer();
        vTaskDelay(10);
    }

    if (tm_app >= 0) runApp(tm_app);
    if (tm_slot >= 0) openPrismSlot(tm_slot, false);
    // Re-init menu buttons will happen in drawMenu or wherever we return
}
