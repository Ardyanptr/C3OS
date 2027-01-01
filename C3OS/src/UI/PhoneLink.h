#pragma once
#include <stdint.h>

namespace PhoneLinkUI {
enum class Key : uint8_t { None, Up, Down, OK, Back };
class Panel {
    enum class Page : uint8_t { Home, Guide, Inbox, Phone, Media, Limit, Forget, Detail };
    Page page = Page::Home;
    uint8_t row = 0, step = 0, limit = 12, draft = 12;
    bool toast = true;
    uint32_t animateUntil = 0, nextFrame = 0, pairUntil = 0;
    void startPairing();
    void notify(const char* text);
    void draw();
public:
    void begin();
    void end();
    bool tick(Key key);
};
}