#pragma once
#include <atomic>
#include <cmath>

#include "config/config.h"

// Only this task draws during installation. Network and flash work can block
// without pausing the spinner or advancing the measured progress.
namespace UpdateProgress {
enum Phase { Download, Check, Apply, Verify, Restart };
static std::atomic<int> state{-1};
static std::atomic<bool> running{false};
static uint32_t phaseStart;

// Keep even very small packages readable without estimating progress by time.
inline void finishPhase() {
    uint32_t elapsed = millis() - phaseStart;
    if (elapsed < 600) delay(600 - elapsed);
    phaseStart = millis();
}

inline void set(Phase phase, unsigned percent) { state.store(int(phase) * 128 + percent); }

inline void center(const char* text, int baseline) {
    display.drawStr((128 - display.getStrWidth(text)) / 2, baseline, text);
}

inline void animate(void*) {
    const char* labels[] = {"Downloading", "Checking files", "Applying update", "Verifying update",
                            "Restarting..."};
    for (;;) {
        int frame = state.load();
        if (frame < 0) break;
        int phase = frame / 128;
        char value[8];
        snprintf(value, sizeof(value), "%d%%", frame % 128);
        display.clearBuffer();
        display.setMaxClipWindow();
        display.setDrawColor(1);
        display.setFontMode(1);
        display.setFont(u8g2_font_6x10_tr);
        center(value, 23);
        const float t = (millis() % 1500) * (6.2831853f / 1500);
        for (int i = 0; i < 6; ++i) {
            float a = t - i * 0.38f;
            a -= 0.52f * sinf(a);
            display.drawDisc(64 + lroundf(17 * sinf(a)), 19 - lroundf(17 * cosf(a)), i < 2 ? 2 : 1);
        }
        center(labels[phase], 49);
        display.setFont(u8g2_font_5x7_tr);
        center(phase == Download ? "ACT to cancel" : "Keep power connected", 61);
        display.sendBuffer();
        delay(38);
    }
    running.store(false);
    vTaskDelete(nullptr);
}

inline bool start(Phase phase, unsigned percent) {
    set(phase, percent);
    running.store(true);
    if (xTaskCreate(animate, "UpdateUI", 4096, nullptr, 2, nullptr) != pdPASS) {
        running.store(false);
        return false;
    }
    phaseStart = millis();
    delay(220);
    return true;
}

inline void stop() {
    state.store(-1);
    while (running.load()) delay(10);
}

inline void restart(unsigned percent) {
    finishPhase();
    set(Restart, percent);
    delay(1300);
    stop();
    esp_restart();
}
}  // namespace UpdateProgress
