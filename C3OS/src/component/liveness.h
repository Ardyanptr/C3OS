#pragma once
#include <Arduino.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include "config/config.h"
#include "UI/desktop.h"
#include "icons/icon.h"
#include "wifiservice.h"

extern uint8_t getBatteryPercent();

namespace Liveness {

class StatusBar {
   public:
    static void draw(U8G2& display, bool live) {
        display.setFontMode(1);
        display.setDrawColor(1);
        display.drawRBox(0, 0, 128, 9, 2);
        display.setDrawColor(0);
        DesktopUI::icon(display, 3, 1, DesktopUI::Icon::Grid);
        display.setFont(u8g2_font_4x6_tr);
        display.drawStr(13, 7, "C3OS");

        if (live) {
            const bool connected = WiFi.status() == WL_CONNECTED;
            if (connected) {
                const int32_t rssi = WiFi.RSSI();
                const int bars = rssi > -50 ? 4 : rssi > -60 ? 3 : rssi > -70 ? 2 : 1;
                for (int i = 0; i < bars; ++i) {
                    display.drawVLine(31 + i * 2, 7 - (i + 1), i + 1);
                }
                char speed[28];
                const float down = g_wifiStats.downloadSpeed;
                const float up = g_wifiStats.uploadSpeed;
                snprintf(speed, sizeof(speed), "v%.*f ^%.*fK", down < 100.0f ? 1 : 0, down,
                         up < 100.0f ? 1 : 0, up);
                display.setClipWindow(40, 0, 97, 9);
                display.drawStr(41, 7, speed);
                display.setMaxClipWindow();
            } else {
                display.drawStr(32, 7, "x");
            }

            const uint8_t battery = min((uint8_t)100, getBatteryPercent());
            display.drawRFrame(98, 2, 8, 5, 1);
            display.drawPixel(106, 4);
            const int fill = battery * 6 / 100;
            if (fill > 0) display.drawBox(99, 3, fill, 3);
            char percentage[5];
            snprintf(percentage, sizeof(percentage), "%u%%", (unsigned)battery);
            display.drawStr(126 - display.getStrWidth(percentage), 7, percentage);
        }
        display.setDrawColor(1);
    }
};

class Ambient {
   public:
    struct Particle {
        float x, y, vx, vy;
    };
    static const int PARTICLE_COUNT = 15;
    static inline Particle particles[PARTICLE_COUNT];
    static inline bool initialized = false;

    static void updateAndDraw(U8G2& display) {
        if (!initialized) {
            for (int i = 0; i < PARTICLE_COUNT; i++) {
                particles[i] = {(float)random(128), (float)random(10, 64),
                                (float)(random(10, 50) / 100.0f),
                                (float)(random(-10, 10) / 100.0f)};
            }
            initialized = true;
        }

        display.setDrawColor(1);
        for (int i = 0; i < PARTICLE_COUNT; i++) {
            particles[i].x += particles[i].vx;
            particles[i].y += particles[i].vy;

            if (particles[i].x > 128) particles[i].x = 0;
            if (particles[i].y > 64) particles[i].y = 10;
            if (particles[i].y < 10) particles[i].y = 64;

            display.drawPixel((int)particles[i].x, (int)particles[i].y);
        }
    }
};

class Notifications {
   private:
    static inline String currentMsg = "";
    static inline unsigned long startTime = 0;
    static inline bool active = false;

   public:
    static void show(String msg) {
        currentMsg = msg;
        startTime = millis();
        active = true;
    }

    static void draw(U8G2& display) {
        if (!active) return;

        unsigned long elapsed = millis() - startTime;
        if (elapsed > 3000) {
            active = false;
            return;
        }

        int y = -12;
        if (elapsed < 500)
            y = -12 + (int)((elapsed / 500.0f) * 22);
        else if (elapsed > 2500)
            y = 10 - (int)(((elapsed - 2500) / 500.0f) * 22);
        else
            y = 10;

        display.setClipWindow(4, 9, 124, 64);
        display.setDrawColor(0);
        display.drawRBox(4, y, 120, 12, 3);
        display.setDrawColor(1);
        display.drawRFrame(4, y, 120, 12, 3);
        display.setFont(u8g2_font_5x7_tr);
        if (display.getStrWidth(currentMsg.c_str()) > 112) display.setFont(u8g2_font_4x6_tr);
        display.setClipWindow(8, 9, 121, 64);
        display.drawStr(8, y + 9, currentMsg.c_str());
        display.setMaxClipWindow();
    }
};

class Effects {
   public:
    static void drawFocusPulse(U8G2& display, int y, int h) {
        static float pulse = 0;
        pulse += 0.15f;
        int alpha = (int)(127 + 128 * sin(pulse));
        // We can't do true alpha on 1-bit, but we can do a dotted pattern
        if (alpha > 180) {
            display.drawFrame(0, y, 128, h);
        }
    }
};

}  // namespace Liveness
