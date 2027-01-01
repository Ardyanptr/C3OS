#include "system16/emulator/Chip8.h"
#include "component/PhoneService.h"
extern void runOnlinePlayer();

static const char* launcherLabel(int index) {
    return index < builtinCount ? launcherApps[index].label : shortcutLinks[index - builtinCount].label;
}

static Icon launcherIcon(int index) {
    return index < builtinCount ? launcherApps[index].icon : Icon::Grid;
}

static void refreshCategoryApps() {
    categoryAppCount = 0;
    if (openCategory == Category::Pinned) {
        for (int i = 0; i < shortcutCount; ++i) categoryApps[categoryAppCount++] = builtinCount + i;
    } else {
        for (int i = 0; i < builtinCount; ++i) {
            if (launcherApps[i].category == openCategory) categoryApps[categoryAppCount++] = i;
        }
    }

    categoryRow = 0;
    for (int row = 0; row < categoryAppCount; ++row) {
        if (categoryApps[row] == menuIndex) categoryRow = row;
    }
    if (categoryAppCount > 0) menuIndex = categoryApps[categoryRow];
}

static void changeLauncherCategory(Category category) {
    openCategory = category;
    refreshCategoryApps();
    targetScrollOffset = max(0, categoryRow - menuVisibleRows() + 1);
    menuScrollOffset = targetScrollOffset;
    isScrolling = false;
    longPressUpActive = longPressDownActive = false;
    longPressScrollInterval = 150;
    menuFocusStart = millis();
    menuFocusAnimating = true;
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
    const int end = min(categoryAppCount, first + rows + 1);
    for (int row = first; row < end; ++row) {
        const int index = categoryApps[row];
        const int y = MENU_TOP + (int)roundf((row - offset) * MENU_ROW_HEIGHT);
        const bool selected = row == categoryRow;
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

static void drawCategoryGrid(int focusInset) {
    display.setFont(u8g2_font_5x7_tr);
    for (int i = 0; i < categoryCount; ++i) {
        const int x = 2 + (i % 2) * 63;
        const int y = MENU_TOP + (i / 2) * 13;
        const bool selected = i == categoryIndex;
        if (selected) display.drawRBox(x + focusInset, y, 61 - 2 * focusInset, 12, 3);
        else display.drawRFrame(x, y, 61, 12, 3);
        display.setDrawColor(selected ? 0 : 1);
        DesktopUI::icon(display, x + 4, y + 2, categories[i].icon);
        display.drawStr(x + 15, y + 8, categories[i].label);
        display.setDrawColor(1);
    }
}

static void drawCategoryFooter() {
    display.setFont(u8g2_font_5x7_tr);
    if (categoryAppCount == 0) display.drawStr(4, 28, "No pinned shortcuts");
    display.drawHLine(3, 52, 122);
    display.drawStr(4, 62, categories[static_cast<int>(openCategory)].label);
    display.drawStr(84, 62, "ACT Back");
}

static unsigned long lastMenuFrame = 0;
static void renderMenu(bool entering) {
    lastMenuFrame = millis();
    auto& prism = Prism::Engine::get();
    if (entering) {
        if (!prism.ready() && LittleFS.exists("/prism/containers")) prism.begin();
        shortcutCount = prism.links(shortcutLinks, true);
        menuIndex = constrain(menuIndex, 0, builtinCount + shortcutCount - 1);
        refreshCategoryApps();
        targetScrollOffset = constrain(targetScrollOffset, 0, max(0, categoryAppCount - menuVisibleRows()));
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
        if (categoryRow < targetScrollOffset || categoryRow >= targetScrollOffset + rows) {
            targetScrollOffset = max(0, categoryRow - rows + 1);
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
    const int focusInset = DesktopUI::jelloOffset(focusElapsed, focusInsets);
    if (openCategory == Category::Count) {
        drawCategoryGrid(focusInset);
    } else {
        drawMenuItemsWithOffset(offset, focusInset);
        drawCategoryFooter();
    }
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
    if (categoryRow < newOffset) newOffset = categoryRow;
    if (categoryRow >= newOffset + rows) newOffset = categoryRow - rows + 1;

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
    if (index < 0 || index >= builtinCount + shortcutCount) return;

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
            !chip8OwnsAction() && !TextInput::active() && digitalRead(BUTTON_ACTION) == LOW) {
            unsigned long start = millis();
            while (!TextInput::active() && digitalRead(BUTTON_ACTION) == LOW) {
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
