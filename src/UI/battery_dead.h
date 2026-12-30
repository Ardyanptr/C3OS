#include "component/PhoneService.h"
#pragma once
#include <Arduino.h>

#include "esp_task_wdt.h"
#include "include/all_.h"

inline void batteryDead() {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_4x6_tr);
    display.drawStr(0, 7, "power: brownout detected");
    display.drawStr(0, 14, "power: voltage too low");
    display.drawStr(0, 28, "OK: emergency shutdown");
    display.drawStr(0, 35, "OK x2: continue to safe mode");
    display.sendBuffer();
    delay(1500);

    btnOK.attachClick([]() { eme_shutdown_run(); });

    btnOK.setClickTicks(400);
    btnOK.attachDoubleClick([]() {
        display.clearBuffer();
        display.setFont(u8g2_font_4x6_tr);
        display.drawStr(0, 7, "init: entering safe mode");
        display.sendBuffer();

        vTaskDelay(1000 / portTICK_PERIOD_MS);

        PhoneLink::shutdown();
        WiFi.mode(WIFI_OFF);

        runBIOS_SAFE_MODE();
    });

    // halt the CPU
    while (true) {
        btnOK.tick();

        esp_task_wdt_reset();
        vTaskDelay(5 / portTICK_PERIOD_MS);
    }
}