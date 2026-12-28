#include "Commands.h"

#include <esp_task_wdt.h>
#include <LittleFS.h>
#include <vector>

#include "config/config.h"

namespace C3DOS {

// Stress test - memory / filesystem / display benchmark

void dosRunStressTest() {
    Serial.println("\n=== C3OS STRESS MODE START ===\n");

    int memScore = 0;
    int fsScore = 0;
    int uiScore = 0;

    unsigned long startTime = millis();

    // 1. Memory stress
    Serial.println("[1/3] MEMORY STRESS START");

    std::vector<char*> blocks;

    for (int i = 0; i < 3000; i++) {
        char* p = (char*)malloc(1024);
        if (!p) {
            Serial.println("[MEM] ALLOCATION FAILED!");
            break;
        }

        memset(p, 0xAA, 1024);
        blocks.push_back(p);

        if (i % 100 == 0) {
            Serial.printf("[MEM] Allocated: %d KB | Free Heap: %d\n", i, ESP.getFreeHeap());
        }

        esp_task_wdt_reset();
        delay(1);
    }

    memScore = blocks.size() / 30;  // simple scoring
    Serial.printf("[MEM] DONE - Blocks: %d | Score: %d/100\n\n", blocks.size(), memScore);

    // 2. Filesystem stress
    Serial.println("[2/3] FILESYSTEM STRESS START");

    int fsSuccess = 0;

    for (int i = 0; i < 200; i++) {
        String path = "/stress_" + String(i) + ".txt";

        File f = LittleFS.open(path, "w");

        if (f) {
            f.print("C3OS_STRESS_TEST_" + String(i));
            f.close();
            fsSuccess++;

            if (i % 20 == 0) {
                Serial.printf("[FS] Written file %d\n", i);
            }
        } else {
            Serial.printf("[FS] WRITE FAIL at %d\n", i);
        }

        esp_task_wdt_reset();
    }

    fsScore = (fsSuccess * 100) / 200;
    Serial.printf("[FS] DONE - Success: %d/200 | Score: %d/100\n\n", fsSuccess, fsScore);

    // 3. Display stress
    Serial.println("[3/3] DISPLAY STRESS START");

    for (int i = 0; i < 80; i++) {
        display.clearBuffer();

        for (int x = 0; x < 128; x++) {
            display.drawLine(0, x, 127, 127 - x);
        }

        display.setFont(u8g2_font_5x7_tr);
        display.drawStr(10, 10, "C3OS STRESS MODE");
        display.drawStr(10, 25, ("Frame: " + String(i)).c_str());

        display.sendBuffer();

        if (i % 10 == 0) {
            Serial.printf("[UI] Frame %d rendered\n", i);
        }

        uiScore += 1;

        delay(30);
        esp_task_wdt_reset();
    }

    Serial.println("\n[UI] DONE\n");

    // Cleanup + report
    Serial.println("[CLEANUP] Freeing memory...");
    for (auto b : blocks) free(b);

    unsigned long duration = millis() - startTime;
    int finalScore = (memScore + fsScore + uiScore) / 3;

    Serial.println("\n==============================");
    Serial.println("   C3OS STRESS TEST RESULT");
    Serial.println("==============================");

    Serial.printf("Memory Score : %d/100\n", memScore);
    Serial.printf("FS Score     : %d/100\n", fsScore);
    Serial.printf("UI Score     : %d/100\n", uiScore);
    Serial.printf("Duration     : %lu ms\n", duration);

    Serial.println("------------------------------");
    Serial.printf("FINAL SCORE  : %d/100\n", finalScore);
    Serial.println("==============================\n");
}

}  // namespace C3DOS
