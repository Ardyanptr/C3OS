#include "system16/emulator/Chip8.h"
#include "component/PhoneService.h"
extern void runOnlinePlayer();

static const char* launcherLabel(int index) {
    return index < builtinCount ? menuItems[index] : shortcutLinks[index - builtinCount].label;
}

static Icon launcherIcon(int index) {
    return index < builtinCount ? menuIcons[index] : Icon::Grid;
}

// Menu rendering

static float menuOffsetAt(unsigned long now) {
    const float progress = min(1.0f, (now - scrollStartTime) / (float)SCROLL_DURATION);
    return menuScrollOffset + (targetScrollOffset - menuScrollOffset) * easeOutCubic(progress);
}

static void drawMenuItemsWithOffset(float offset, int focusInset) {
    const int rows = menuVisibleRows();
    const int textBaseline =
        sysConfig.text_offset_y > 0 ? constrain(sysConfig.text_offset_y - 2, 8, 11) : 10;
    display.setClipWindow(2, MENU_TOP, 126, MENU_TOP + rows * MENU_ROW_HEIGHT);
    display.setFont(u8g2_font_6x10_tr);
    const int first = max(0, (int)offset);
    const int end = min(menuCount, first + rows + 1);
    for (int index = first; index < end; ++index) {
        const int y = MENU_TOP + (int)roundf((index - offset) * MENU_ROW_HEIGHT);
        const bool selected = index == menuIndex;
        display.setDrawColor(1);
        if (selected) display.drawRBox(3 + focusInset, y, 122 - 2 * focusInset, MENU_ROW_HEIGHT, 3);
        display.setDrawColor(selected ? 0 : 1);
        DesktopUI::icon(display, 7, y + 3, launcherIcon(index));
        display.drawStr(20, y + textBaseline, launcherLabel(index));
        if (selected) {
            display.drawLine(116, y + 4, 118, y + 6);
            display.drawLine(118, y + 6, 116, y + 8);
        }
    }
    display.setMaxClipWindow();
    display.setDrawColor(1);
}

static void drawDock(int lift, int stretch) {
    constexpr int slots = 5;
    const int first = constrain(menuIndex - slots / 2, 0, menuCount - slots);
    display.drawRFrame(27, 50, 74, 14, 4);
    for (int slot = 0; slot < slots; ++slot) {
        const int index = first + slot;
        const int x = 31 + slot * 14;
        const bool selected = index == menuIndex;
        const int y = 52 + (selected ? lift : 0);
        if (selected) display.drawRBox(x - stretch, y, 10 + 2 * stretch, 10, 2);
        display.setDrawColor(selected ? 0 : 1);
        DesktopUI::icon(display, x + 2, y + 1, launcherIcon(index));
        display.setDrawColor(1);
    }
}

static unsigned long lastMenuFrame = 0;
static void renderMenu(bool entering) {
    lastMenuFrame = millis();
    auto& prism = Prism::Engine::get();
    if (entering) {
        if (!prism.ready() && LittleFS.exists("/prism/containers")) prism.begin();
        menuCount = builtinCount + prism.links(shortcutLinks, true);
        menuIndex = constrain(menuIndex, 0, menuCount - 1);
        targetScrollOffset = constrain(targetScrollOffset, 0, menuCount - menuVisibleRows());
    }
    char notice[26];
    if (prism.notification(notice, sizeof(notice))) Liveness::Notifications::show(notice);
    if (PhoneLink::takeToast()) Liveness::Notifications::show("Phone: new message");
    if (const char* alert = Troops::notification()) Liveness::Notifications::show(alert);
    appRunning = false;
    currentApp = -1;
    anrActive = sysConfig.anr_active;
    systemUIActive = sysConfig.system_ui_active;

    if (entering) menuFocusAnimating = false;
    if (menuEntranceRequested) {
        menuEntranceRequested = false;
        menuFocusStart = millis();
        menuFocusAnimating = true;
        display.setContrast(Settings::instance->get().oledContrast);
    }
    if (entering) {
        initMenuButton();
        const int rows = menuVisibleRows();
        if (menuIndex < targetScrollOffset || menuIndex >= targetScrollOffset + rows) {
            targetScrollOffset = constrain(menuIndex - rows + 1, 0, menuCount - rows);
            isScrolling = false;
        }
    }

    const unsigned long now = millis();
    if (isScrolling && now - scrollStartTime >= (unsigned long)SCROLL_DURATION) {
        isScrolling = false;
    }
    const float offset = isScrolling ? menuOffsetAt(now) : targetScrollOffset;
    if (!isScrolling) menuScrollOffset = targetScrollOffset;

    display.clearBuffer();
    display.setFontMode(1);
    display.setDrawColor(1);
    Liveness::StatusBar::draw(display, systemUIActive);
    const unsigned long focusElapsed =
        menuFocusAnimating ? now - menuFocusStart : DesktopUI::jelloDuration;
    static constexpr int8_t focusInsets[] = {2, 3, -1, 1, 0, 0};
    static constexpr int8_t dockLift[] = {0, -1, 1, -1, 0, 0};
    static constexpr int8_t dockStretch[] = {0, -1, 1, 0, 0, 0};
    drawMenuItemsWithOffset(offset, DesktopUI::jelloOffset(focusElapsed, focusInsets));
    drawDock(DesktopUI::jelloOffset(focusElapsed, dockLift),
             DesktopUI::jelloOffset(focusElapsed, dockStretch));
    if (focusElapsed >= DesktopUI::jelloDuration) menuFocusAnimating = false;
    if (systemUIActive) Liveness::Notifications::draw(display);
    display.setFontMode(0);
    display.sendChangedBuffer(entering);
}

void drawMenu() { renderMenu(true); }

void updateScroll() {
    menuFocusStart = millis();
    menuFocusAnimating = true;
    const int rows = menuVisibleRows();
    int newOffset = targetScrollOffset;
    if (menuIndex < newOffset) newOffset = menuIndex;
    if (menuIndex >= newOffset + rows) newOffset = menuIndex - rows + 1;

    if (abs(newOffset - targetScrollOffset) > MENU_MAX_ROWS) {
        targetScrollOffset = newOffset;
        menuScrollOffset = newOffset;
        isScrolling = false;
    } else if (newOffset != targetScrollOffset) {
        const unsigned long now = millis();
        menuScrollOffset = isScrolling ? menuOffsetAt(now) : targetScrollOffset;
        targetScrollOffset = newOffset;
        scrollStartTime = now;
        SCROLL_DURATION = constrain(sysConfig.scroll_duration, 1, 1000);
        isScrolling = true;
    }
}

// App launch animation + launcher

// Draw only the changing OLED tiles while the window settles into place.
static void animateLaunch(int index) {
    const unsigned long start = millis();
    for (;;) {
        const unsigned long elapsed = millis() - start;
        const auto pose = DesktopUI::jelloWindow(8, 15, 112, 35, elapsed);
        display.clearBuffer();
        display.setDrawColor(1);
        Liveness::StatusBar::draw(display, systemUIActive);
        DesktopUI::window(display, pose.x, pose.y, pose.width, pose.height, "Opening");
        DesktopUI::icon(display, 16, pose.y + 19, launcherIcon(index));
        display.setFont(u8g2_font_6x10_tr);
        display.drawStr(24, pose.y + 26, launcherLabel(index));
        display.setFontMode(0);
        display.sendChangedBuffer();
        esp_task_wdt_reset();
        if (elapsed >= DesktopUI::jelloDuration) break;
        const unsigned long spent = millis() - start - elapsed;
        delay(spent < DesktopUI::animationFrameInterval
                  ? DesktopUI::animationFrameInterval - spent : 1);
    }
}

// Launches menu entry `index` through the ProcessManager and pumps it until it
// returns to the menu (long-press of ACTION forces the app back to background).
void runApp(int index) {
    if (index < 0 || index >= menuCount) return;

    detachCallback();

    if (index >= builtinCount) {
        animateLaunch(index);
        openPrismSlot(shortcutLinks[index - builtinCount].slot, true);
        lastActive = millis();
        drawMenu();
        return;
    }
    AppDesc& app = appTable[index];
    if (!ProcessManager::instance().prepareLaunch(index)) {
        drawMenu();  // Restore the button callbacks detached above.
        Liveness::Notifications::show("Not enough RAM");
        return;
    }

    StateManager::saveState(menuIndex, index, true);
    animateLaunch(index);

    Liveness::Notifications::show("Launching: " + String(app.name));

    int pid = ProcessManager::instance().launchApp(index);
    if (pid == -1) {
        Liveness::Notifications::show("Launch Failed");
        drawMenu();
        return;
    }

    appRunning = true;
    currentApp = index;

    while (ProcessManager::instance().getForegroundId() == pid) {
        if (app.entry != runGameClient_SWT && app.entry != runChip8 && app.entry != runOnlinePlayer &&
            !chip8OwnsAction() && digitalRead(BUTTON_ACTION) == LOW) {
            unsigned long start = millis();
            while (digitalRead(BUTTON_ACTION) == LOW) {
                if (millis() - start > 1000) {
                    ProcessManager::instance().setForeground(-1);
                    break;
                }
                delay(10);
                esp_task_wdt_reset();
            }
        }

        ProcessManager::instance().update();

        vTaskDelay(pdMS_TO_TICKS(20));
        esp_task_wdt_reset();
        last_heartbeat = millis();
    }

    appRunning = false;
    currentApp = -1;

    detachCallback();

    menuEntranceRequested = true;
    drawMenu();
}
