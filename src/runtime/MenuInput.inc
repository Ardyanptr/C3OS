#include "UI/PhoneLink.h"

namespace LauncherPanels {
using Key = PhoneLinkUI::Key;
enum class Screen { None, Shortcuts, Power, Phone, Launch, Categories };
static Screen screen = Screen::None, pending = Screen::None;
static Key input = Key::None;
static PhoneLinkUI::Panel phone;
static int row = 0;

static void close() {
    screen = pending = Screen::None;
    input = Key::None;
    notifyUserActivity();
    drawMenu();
}

static void drawList() {
    const bool power = screen == Screen::Power;
    const char* choices[] = {power ? "Shut Down" : "Tasks", power ? "Restart" : "Lock Screen", "Pico DFU"};
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(2, 8, power ? "Power" : "Shortcuts");
    display.drawHLine(0, 11, 128);
    for (int i = 0; i < (power ? 2 : 3); ++i) {
        display.drawStr(2, 23+i*12, row == i ? ">" : " ");
        display.drawStr(11, 23+i*12, choices[i]);
    }
    display.drawStr(2, 63, "OK Select     ACT Back");
    display.sendChangedBuffer();
}

// Run only after the four OneButton ticks return. Never re-enter tick()
// from a callback or reuse the opening button as the first menu action.
static void update() {
    bool opened = pending != Screen::None;
    if (opened) {
        screen = pending;
        pending = Screen::None;
        if (screen == Screen::Launch) {
            screen = Screen::None;
            if (openCategory == Category::Count) {
                changeLauncherCategory(static_cast<Category>(categoryIndex));
                renderMenu(false);
            } else if (categoryAppCount > 0) {
                runApp(categoryApps[categoryRow]);
            }
            return;
        }
        if (screen == Screen::Categories) {
            screen = Screen::None;
            changeLauncherCategory(Category::Count);
            renderMenu(false);
            return;
        }
        row = 0;
        input = Key::None;
        longPressUpActive = longPressDownActive = false;
        longPressScrollInterval = 150;
        detachCallback();
        btnUp.attachClick([](){ input = Key::Up; });
        btnDown.attachClick([](){ input = Key::Down; });
        btnOK.attachClick([](){ input = Key::OK; });
        btnAction.attachClick([](){ input = Key::Back; });
        btnAction.attachLongPressStop([](){ input = Key::Back; });
        if (screen == Screen::Phone) phone.begin();
    }
    if (screen == Screen::None) return;
    const Key k = input;
    input = Key::None;
    if (k != Key::None || opened) notifyUserActivity();
    if (screen == Screen::Phone) {
        if (!phone.tick(k)) close();
        return;
    }
    if (k == Key::Back) return close();
    const int count = screen == Screen::Power ? 2 : 3;
    if (k == Key::Up) row = (row + count - 1) % count;
    if (k == Key::Down) row = (row + 1) % count;
    if (k == Key::OK) {
        detachCallback();
        if (screen == Screen::Power) {
            if (row == 0) shutdown_now();
            else restart_now();
        } else if (row == 0) showTaskManager();
        else if (row == 1) showLockscreen(true);
        else {
            bool sent = RP2040Link::sendCommand(RP2040::System::DFU);
            Liveness::Notifications::show(sent ? "Pico DFU requested" : "Pico unavailable");
        }
        return close();
    }
    if (opened || k != Key::None) drawList();
}
} // namespace LauncherPanels

// Reset the sleep timer. Someone's still here.
static void notifyUserActivity() {
    powerNotifyActivity();
    lastActive = millis();
    gPower.notifyActivity();
}

static void moveMenuSelection(bool moveUp) {
    const int step = moveUp ? -1 : 1;
    if (openCategory == Category::Count) {
        categoryIndex = (categoryIndex + step + categoryCount) % categoryCount;
        menuFocusStart = millis();
        menuFocusAnimating = true;
    } else {
        if (categoryAppCount == 0) return;
        categoryRow = (categoryRow + step + categoryAppCount) % categoryAppCount;
        menuIndex = categoryApps[categoryRow];
        updateScroll();
    }
    renderMenu(false);
}

void handleLongPressScroll() {
    esp_task_wdt_reset();
    unsigned long now = millis();

    if (!longPressUpActive && !longPressDownActive) return;
    // Too soon for another step? Return instead of sleeping so other buttons still work.
    if (now - longPressScrollLast < (unsigned long)longPressScrollInterval) return;

    longPressScrollLast = now;
    longPressScrollCount++;

    // Every five steps, shorten the delay by 20 ms until it reaches 40 ms.
    if (longPressScrollCount % 5 == 0) {
        longPressScrollInterval = max(40, longPressScrollInterval - 20);
    }

    moveMenuSelection(longPressUpActive);
}

// Change the menu button actions here.
void initMenuButton() {
    if (LauncherPanels::screen == LauncherPanels::Screen::Phone) LauncherPanels::phone.end();
    LauncherPanels::screen = LauncherPanels::pending = LauncherPanels::Screen::None;
    LauncherPanels::input = LauncherPanels::Key::None;
    detachCallback();

    btnUp.attachClick([]() {
        notifyUserActivity();
        moveMenuSelection(true);
    });

    btnDown.attachClick([]() {
        notifyUserActivity();
        moveMenuSelection(false);
    });

    // Start the clock here. The main loop handles each repeat until the release callback fires.
    btnUp.attachLongPressStart([]() {
        longPressUpActive = true;
        longPressScrollCount = 0;
        longPressScrollLast = millis();
    });

    btnUp.attachLongPressStop([]() {
        longPressUpActive = false;
        longPressScrollCount = 0;
        longPressScrollInterval = 150;
    });

    btnDown.attachLongPressStart([]() {
        longPressDownActive = true;
        longPressScrollCount = 0;
        longPressScrollLast = millis();
    });

    btnDown.attachLongPressStop([]() {
        longPressDownActive = false;
        longPressScrollCount = 0;
        longPressScrollInterval = 150;
    });

    btnOK.attachClick([]() {
        notifyUserActivity();
        LauncherPanels::pending = LauncherPanels::Screen::Launch;
    });

    btnAction.attachClick([]() {
        notifyUserActivity();
        LauncherPanels::pending = openCategory == Category::Count
                                      ? LauncherPanels::Screen::Shortcuts
                                      : LauncherPanels::Screen::Categories;
    });
    // Only accept a release if the hold also began in this launcher.
    // Apps such as Settings use long OK to exit.
    static bool actionHeld, okHeld;
    actionHeld = okHeld = false;
    btnAction.attachLongPressStart([]() { actionHeld = true; });
    btnOK.attachLongPressStart([]() { okHeld = true; });
    btnAction.attachLongPressStop([]() {
        if (actionHeld) LauncherPanels::pending = LauncherPanels::Screen::Phone;
        actionHeld = false;
    });
    btnOK.attachLongPressStop([]() {
        if (okHeld) LauncherPanels::pending = LauncherPanels::Screen::Power;
        okHeld = false;
    });
}
