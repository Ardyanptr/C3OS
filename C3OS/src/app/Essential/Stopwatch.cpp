#include "component/process_manager.h"
#include "Stopwatch.h"
#include "UI/desktop.h"
#include <esp_task_wdt.h>

bool onStopwatchRunning = true;

enum stopwatchState { IDLE, RUNNING, PAUSED };

stopwatchState stState = IDLE;

unsigned long startTime = 0;
unsigned long elapsedTime = 0;

void drawStopwatch(unsigned long timeMillis) {
    unsigned int minutes = timeMillis / 60000;
    unsigned int seconds = (timeMillis % 60000) / 1000;
    unsigned int milliseconds = timeMillis % 1000;

    char timeStr[20];
    snprintf(timeStr, sizeof(timeStr), "%02u:%02u:%03u", minutes, seconds, milliseconds);

    display.clearBuffer();
    DesktopUI::window(display, 3, 2, 122, 60, "Stopwatch");
    display.setFont(u8g2_font_6x13_tr);
    display.drawStr((128 - display.getStrWidth(timeStr)) / 2, 37, timeStr);

    const char* action = stState == IDLE      ? "OK: Start"
                         : stState == RUNNING ? "OK: Pause"
                                              : "OK: Resume";
    DesktopUI::button(display, 8, 46, 55, action, true);
    DesktopUI::button(display, 67, 46, 53, "ACT: Exit");
    display.setFontMode(0);
    display.sendChangedBuffer();
}

// Input
void handleOKClick_Stopwatch() {
    startTime = millis();
    elapsedTime = 0;

    stState = RUNNING;
}

void handleActionClick_Stopwatch() {
    startTime = 0;
    elapsedTime = 0;

    stState = IDLE;

    onStopwatchRunning = false;
    drawMenu();
}

// Main Handle
void runStopwatch() {
    stState = IDLE;
    onStopwatchRunning = true;

    startTime = millis();
    elapsedTime = 0;

    auto bindButtons = []() { btnAction.attachClick(handleActionClick_Stopwatch); };
    bindButtons();
    while (onStopwatchRunning) {
        esp_task_wdt_reset();
        if (appShouldClose(bindButtons)) {
            onStopwatchRunning = false;
            return;
        }

        switch (stState) {
            case IDLE:
                drawStopwatch(0);
                btnOK.attachClick(handleOKClick_Stopwatch);
                break;
            case RUNNING:
                elapsedTime = millis() - startTime;
                drawStopwatch(elapsedTime);

                btnOK.attachClick([]() {
                    elapsedTime = millis() - startTime;
                    stState = PAUSED;
                });
                break;
            case PAUSED:
                drawStopwatch(elapsedTime);

                btnOK.attachClick([]() {
                    startTime = millis() - elapsedTime;
                    stState = RUNNING;
                });

                break;
        }

        btnOK.tick();
        btnAction.tick();

        yield();
        vTaskDelay(5 / portTICK_PERIOD_MS);
    }
}