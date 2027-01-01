#pragma once

#include <U8g2lib.h>

namespace DesktopUI {

enum class Icon : uint8_t {
    Grid,
    Network,
    Settings,
    Folder,
    Game,
    Clock,
    Tool,
    Text,
    Terminal,
    Chart
};

inline void icon(U8G2& d, int x, int y, Icon type) {
    switch (type) {
        case Icon::Grid:
            d.drawBox(x, y, 3, 3);
            d.drawBox(x + 4, y, 3, 3);
            d.drawBox(x, y + 4, 3, 3);
            d.drawBox(x + 4, y + 4, 3, 3);
            break;
        case Icon::Network:
            d.drawHLine(x, y + 1, 7);
            d.drawHLine(x + 1, y + 3, 5);
            d.drawHLine(x + 2, y + 5, 3);
            d.drawPixel(x + 3, y + 6);
            break;
        case Icon::Settings:
            d.drawCircle(x + 3, y + 3, 3);
            d.drawPixel(x + 3, y + 3);
            break;
        case Icon::Folder:
            d.drawHLine(x, y + 1, 3);
            d.drawFrame(x, y + 2, 7, 5);
            break;
        case Icon::Game:
            d.drawRFrame(x, y + 1, 7, 6, 2);
            d.drawHLine(x + 1, y + 4, 3);
            d.drawVLine(x + 2, y + 3, 3);
            d.drawPixel(x + 5, y + 4);
            break;
        case Icon::Clock:
            d.drawCircle(x + 3, y + 3, 3);
            d.drawVLine(x + 3, y + 1, 3);
            d.drawHLine(x + 3, y + 3, 2);
            break;
        case Icon::Tool:
            d.drawLine(x, y + 6, x + 6, y);
            d.drawLine(x + 2, y + 4, x + 3, y + 5);
            d.drawLine(x + 4, y + 2, x + 5, y + 3);
            break;
        case Icon::Text:
            d.drawFrame(x + 1, y, 5, 7);
            d.drawHLine(x + 2, y + 2, 3);
            d.drawHLine(x + 2, y + 4, 2);
            break;
        case Icon::Terminal:
            d.drawLine(x, y + 1, x + 2, y + 3);
            d.drawLine(x + 2, y + 3, x, y + 5);
            d.drawHLine(x + 3, y + 5, 4);
            break;
        case Icon::Chart:
            d.drawVLine(x, y + 4, 3);
            d.drawVLine(x + 3, y + 2, 5);
            d.drawVLine(x + 6, y, 7);
            break;
    }
}

inline void titleBar(U8G2& d, int x, int y, int w, const char* title) {
    d.setFontMode(1);
    d.setDrawColor(1);
    d.drawRBox(x, y, w, 12, 3);
    d.drawBox(x, y + 8, w, 4);
    d.setDrawColor(0);
    d.drawDisc(x + 5, y + 5, 1);
    d.drawCircle(x + 10, y + 5, 1);
    d.drawCircle(x + 15, y + 5, 1);
    d.setFont(u8g2_font_5x7_tr);
    if (d.getStrWidth(title) > w - 23) d.setFont(u8g2_font_4x6_tr);
    d.setClipWindow(x + 19, y, x + w - 2, y + 12);
    d.drawStr(x + 21, y + 8, title);
    d.setMaxClipWindow();
    d.setDrawColor(1);
}

inline void window(U8G2& d, int x, int y, int w, int h, const char* title) {
    d.setDrawColor(0);
    d.drawRBox(x, y, w, h, 4);
    d.setDrawColor(1);
    d.drawRFrame(x, y, w, h, 4);
    titleBar(d, x, y, w, title);
}

inline void button(U8G2& d, int x, int y, int w, const char* label, bool primary = false) {
    d.setDrawColor(1);
    if (primary)
        d.drawRBox(x, y, w, 11, 3);
    else
        d.drawRFrame(x, y, w, 11, 3);
    d.setDrawColor(primary ? 0 : 1);
    d.setFont(u8g2_font_5x7_tr);
    d.drawStr(x + (w - d.getStrWidth(label)) / 2, y + 8, label);
    d.setDrawColor(1);
}

}  // namespace DesktopUI
