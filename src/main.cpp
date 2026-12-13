/* This project was created by Ardyan Ardasyah @ 24 / 03 / 2025
 * Any changes, please use the commit and push to main @ GitHub
 * Current main.cpp version: 1.0.10-E1B
 *
 * File layout:
 *   1. Includes
 *   2. Forward declarations
 *   3. Global state
 *   4. Crash / watchdog hook
 *   5. System helpers (+ reserved helpers, not yet wired up)
 *   6. App entry points (referenced by appTable)
 *   7. Menu rendering
 *   8. App launch animation + launcher
 *   9. Overlay screens (action menu, DFU shortcut)
 *  10. Menu input handling
 *  11. C3-DOS terminal
 *  12. setup() / loop()
 */

// ---------------------------------------------------------------------------
// 1. Includes
// ---------------------------------------------------------------------------

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <rom/rtc.h>
#include <vector>

#include "UI/desktop.h"
#include "UI/jello.h"
#include "UI/floater.h"
#include "app/Essential/Settings.h"
#include "component/liveness.h"
#include "config/config.h"
#include "config/var_declare.h"
#include "include/CoreLib.h"
#include "include/EssentialAppLib.h"
#include "include/SystemCoreLib.h"
#include "include/WiFiAppLib.h"
#include "system16/recovery/SystemRescue.h"
#include "system16/boot/boot.h"
#include "system16/boot/bootloader.h"
#include "system16/crash_handler.h"
#include "system16/loader.h"
#include "system16/lua_l/dos_plugins.h"
#include "system16/power.h"
#include "system16/state_manager.h"
#include "system16/update.h"
#include "system16/security/SecurityKernel.h"
#include "component/process_manager.h"
#include "UI/task_manager.h"
#include "app/CrashApp/CrashEngine.h"
#include "component/hardware/eeprom.h"
#include "component/rp2040link.h"
#include "config/RPLinkCommands.h"

#include "esp_console.h"
#include "linenoise/linenoise.h"
#include "argtable3/argtable3.h"
#include "esp_vfs_dev.h"
#include "driver/uart.h"

// ---------------------------------------------------------------------------
// 2. Forward declarations
//     Needed because several screens call each other across sections.
// ---------------------------------------------------------------------------

void showLockscreen(bool isWake);
void drawMenu();
void boot();
void initMenuButton();
void updateScroll();
void runApp(int index);
void showShortcutGUI();
void showActionGUI();
void runCrashManager();

static void notifyUserActivity();

// ---------------------------------------------------------------------------
// 3. Global state
// ---------------------------------------------------------------------------

// --- Crash / watchdog ------------------------------------------------------
volatile uint32_t last_heartbeat = 0;
hw_timer_t* watchdog_timer = NULL;
bool isOnErrorFlag = true;
volatile uint32_t lastTick_wd;

// --- Board info ------------------------------------------------------------
String BOARD_ATTACHED = "ESP32-C3";
int BOARD_REV = 4;

// --- Hardware / system objects ---------------------------------------------
C3OSDisplay display(U8G2_R0, U8X8_PIN_NONE);

OneButton btnUp(BUTTON_UP, true);
OneButton btnDown(BUTTON_DOWN, true);
OneButton btnOK(BUTTON_OK, true);
OneButton btnAction(BUTTON_ACTION, true);

AT24C256 eep;

Settings setting;
PowerManager gPower;
DFRobot_VL53L0X sensor;

RTC_DATA_ATTR boot_mode_t boot_mode = BOOT_NORMAL;

// --- Application / process state -------------------------------------------
uint32_t appLastBeat = 0;
uint8_t anrSelect = 0;

bool appRunning = false;
bool anrActive = false;
bool systemUIActive = true;
bool isActionActive = true;

int currentApp = -1;
int anrApp = -1;

// --- Long-press scroll state -----------------------------------------------
unsigned long longPressScrollLast = 0;
int longPressScrollInterval = 150;
int longPressScrollCount = 0;
bool longPressUpActive = false;
bool longPressDownActive = false;

// --- Sleep / idle state ----------------------------------------------------
uint32_t SLEEP_TIMEOUT;
unsigned long lastActive = 0;
bool isOnSleepMode = false;
bool pendingLockscreen = false;

// --- Menu content and scroll state -----------------------------------------
const char* menuItems[] = {
    "WiFi Scan",     "WiFi Connect",    "Settings",       "Brightness",    "Browser",
    "WiFi Sniffer",  "Beacon Spammer",  "Pong",           "Hotspot",       "Ruler",
    "Keyboard Cat",  "WiFi Storm",      "Echo Sniffer",   "IR Blaster",    "Flappy Bird",
    "Factory Reset", "Check Integrity", "Online Story",   "Heap Monitor",  "Stopwatch",
    "BenchMyESP",    "Minecraft",       "Stardew Valley", "Keyboard Emu",  "C3 Burner",
    "WiFi Telnet",   "Doom GL",         "File Manager",   "Store Manager", "Timer",
    "Update",        "Radar Maker",     "Prism Launcher", "Crash Manager"
};

const int menuCount = sizeof(menuItems) / sizeof(menuItems[0]);

unsigned long scrollStartTime = 0;
int SCROLL_DURATION = sysConfig.scroll_duration;

int menuIndex = 0;
float menuScrollOffset = 0;
int targetScrollOffset = 0;

bool isScrolling = false;
static bool menuFocusAnimating = false;
static unsigned long menuFocusStart = 0;
bool isGUIActive = true;

bool menuEntranceRequested = false;

// --- Menu rendering state --------------------------------------------------
constexpr int MENU_TOP = 10;
constexpr int MENU_ROW_HEIGHT = 13;
constexpr int MENU_MAX_ROWS = 3;

static int menuVisibleRows() {
    const int configured = sysConfig.draw_count;
    return configured > 0 ? min(configured, MENU_MAX_ROWS) : MENU_MAX_ROWS;
}

using DesktopUI::Icon;
static constexpr Icon menuIcons[] = {
    Icon::Network, Icon::Network, Icon::Settings, Icon::Settings, Icon::Network,
    Icon::Network, Icon::Network, Icon::Game, Icon::Network, Icon::Tool,
    Icon::Game, Icon::Network, Icon::Network, Icon::Tool, Icon::Game,
    Icon::Settings, Icon::Tool, Icon::Text, Icon::Chart, Icon::Clock,
    Icon::Chart, Icon::Game, Icon::Game, Icon::Terminal, Icon::Chart,
    Icon::Terminal, Icon::Game, Icon::Folder, Icon::Folder, Icon::Clock,
    Icon::Tool, Icon::Chart, Icon::Grid, Icon::Text
};
static_assert(sizeof(menuIcons) / sizeof(menuIcons[0]) == menuCount,
              "Each launcher entry needs an icon");

// --- Reserved state (declared but not read anywhere yet) -------------------
static unsigned long lastTick = 0;
const int visibleItem = sysConfig.visible_items;
const int NOTIFICATION_DURATION = 2000;
unsigned long notificationStart = 0;
int targetMenuIndex = 0;
bool notificationActive = false;
bool isEjected = false;
int lastSelectedIndex = -1;
String notificationText = "";

// ---------------------------------------------------------------------------
// 4. Crash / watchdog hook
// ---------------------------------------------------------------------------

extern "C" void esp_task_wdt_isr_user_handler(void) {
    crash_magic = CRASH_MAGIC_PENDING;
    crash_time = millis();

    TaskHandle_t task = xTaskGetCurrentTaskHandle();
    crash_task = (uint32_t)task;
}

// ---------------------------------------------------------------------------
// 5. System helpers
// ---------------------------------------------------------------------------

// Called by running apps: refreshes the heartbeat and suspends the task when
// the ProcessManager reports it is no longer the foreground app.
void appHeartBeat() {
    appLastBeat = millis();

    TaskHandle_t current = xTaskGetCurrentTaskHandle();
    auto& procs = ProcessManager::instance().getProcesses();
    for (auto* p : procs) {
        if (p->handle == current) {
            int fgId = ProcessManager::instance().getForegroundId();
            if (p->id != fgId) {
                Serial.printf("[PROC] Suspending background task %s (ID: %d)\n", p->name, p->id);
                p->state = PROC_BACKGROUND;

                vTaskSuspend(NULL);

                Serial.printf("[PROC] Resumed task %s (ID: %d)\n", p->name, p->id);
                esp_task_wdt_reset();
                appLastBeat = millis();
            }
            break;
        }
    }
}

void enable_pm() {
    esp_pm_config_esp32c3_t pm = {
        .max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = true};

    esp_pm_configure(&pm);
}

// --- Reserved helpers ------------------------------------------------------
// Nothing in the codebase references these yet. They are kept here so the
// intended behaviour (heartbeat ISR, ESP8266 sync, ... ) is not lost - they
// are safe to delete once confirmed unused.

void IRAM_ATTR watchdog_isr() {
    uint32_t now = millis();
    uint32_t elapsed = now - last_heartbeat;

    if (elapsed > HEARTBEAT_TIMEOUT_MS && last_heartbeat != 0) {
        crash_magic = CRASH_MAGIC_PENDING;
        crash_time = now;
        crash_task = 0xBADC0DE;

        esp_restart();
    }
}

void IRAM_ATTR onButton() { lastActive = millis(); }

void check_sys_integrity_run() { check_sys_integrity(); }

void kernelSweep() {
    static uint32_t last = 0;
    if (millis() - last < 5000) return;
    last = millis();

    MEM::checkHeapTrend();
}

// FreeRTOS task that restarts the board when the UI stops ticking.
void ui_watchdog(void* arg) {
    vTaskDelay(pdMS_TO_TICKS(1000));

    while (1) {
        uint32_t elapsed = millis() - lastTick_wd;

        if (elapsed > 20000) {
            crash_magic = CRASH_MAGIC_PENDING;
            crash_time = millis();
            crash_task = (uint32_t)xTaskGetCurrentTaskHandle();

            vTaskDelay(pdMS_TO_TICKS(5000));
            esp_restart();
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

// Resets the ESP8266 / AVR coprocessors over the RP2040 link.
void syncESP8266() {
    display.clearBuffer();

    draw_restartESP8266();
    setupESP8266Communication();
    esp_task_wdt_reset();

    RP2040Link::sendCommand(RP2040::System::Reset);
    esp_task_wdt_reset();

    sendCommand("32:start");
    delay(100);
    esp_task_wdt_reset();

    sendCommand("avr32:force-restart");
    delay(100);
    esp_task_wdt_reset();

    display.clearBuffer();
    display.setFontMode(1);
    display.setBitmapMode(1);

    display.drawXBM(29, 28, 7, 8, image_Rpc_active_bits);

    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(41, 35, "Restarting MCU");
    display.sendBuffer();

    setupESP8266Communication();
    esp_task_wdt_reset();

    sendCommand("32:start");
    delay(100);
    esp_task_wdt_reset();

    sendCommand("avr32:test");
    esp_task_wdt_reset();

    delay(500);
    esp_task_wdt_reset();

    drawMenu();
}

// esp_console "read" handler (console itself is not registered yet).
static int do_read_file(int argc, char** argv) {
    if (argc < 2) {
        printf("Use: read [filename]\n");
        return 1;
    }

    File f = LittleFS.open(argv[1], "r");
    if (!f) {
        printf("File %s not found", argv[1]);
        return 1;
    }
    while (f.available()) {
        putchar(f.read());
    }

    f.close();
    printf("\n");
    return 0;
}

// ---------------------------------------------------------------------------
// 6. App entry points (referenced by system16/app.cpp appTable)
// ---------------------------------------------------------------------------

void runSettings() {
    setting.begin();
    setting.run();
}

void non_set() {}

void runGameClient_SWT() {
    GameClient* client = new GameClient(BUTTON_UP, BUTTON_DOWN, BUTTON_ACTION, BUTTON_OK);

    client->begin();
    client->runGame();

    delete client;
}

void runGameClient_SVC() {
    GameClient_svc client(BUTTON_UP, BUTTON_DOWN, BUTTON_ACTION, BUTTON_OK);

    client.begin();
    client.runGame();
}

void runGameClient_DOOM() {
    GameClient_Doom client(BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION);

    client.begin();
    client.runGame();
}

// ---------------------------------------------------------------------------
// 7. Menu rendering
// ---------------------------------------------------------------------------

static float menuOffsetAt(unsigned long now) {
    const float progress = min(1.0f, (now - scrollStartTime) / (float)SCROLL_DURATION);
    return menuScrollOffset + (targetScrollOffset - menuScrollOffset) * easeOutCubic(progress);
}

static void drawMenuItemsWithOffset(float offset, int focusInset) {
    const int rows = menuVisibleRows();
    const int textBaseline = sysConfig.text_offset_y > 0 ? constrain(sysConfig.text_offset_y - 2, 8, 11) : 10;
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
        DesktopUI::icon(display, 7, y + 3, menuIcons[index]);
        display.drawStr(20, y + textBaseline, menuItems[index]);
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
        DesktopUI::icon(display, x + 2, y + 1, menuIcons[index]);
        display.setDrawColor(1);
    }
}

static void renderMenu(bool entering) {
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
    const unsigned long focusElapsed = menuFocusAnimating ? now - menuFocusStart : DesktopUI::jelloDuration;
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

void drawMenu() {
    renderMenu(true);
}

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

// ---------------------------------------------------------------------------
// 8. App launch animation + launcher
// ---------------------------------------------------------------------------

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
        DesktopUI::icon(display, 16, pose.y + 19, menuIcons[index]);
        display.setFont(u8g2_font_6x10_tr);
        display.drawStr(24, pose.y + 26, menuItems[index]);
        display.setFontMode(0);
        display.sendChangedBuffer();
        esp_task_wdt_reset();
        if (elapsed >= DesktopUI::jelloDuration) break;
        delay(DesktopUI::animationFrameInterval);
    }
}

// Launches menu entry `index` through the ProcessManager and pumps it until it
// returns to the menu (long-press of ACTION forces the app back to background).
void runApp(int index) {
    if (index < 0 || index >= menuCount) return;

    detachCallback();

    AppDesc& app = appTable[index];
    if (ESP.getFreeHeap() < app.minHeap) return;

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
        if (digitalRead(BUTTON_ACTION) == LOW) {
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

// ---------------------------------------------------------------------------
// 9. Overlay screens (action menu, DFU shortcut)
// ---------------------------------------------------------------------------

// Action button menu: single click = shutdown, double click = restart,
// long press = back to the main menu.
void showActionGUI() {
    isActionActive = true;
    detachCallback();

    btnAction.attachClick(shutdown_now);
    btnAction.attachDoubleClick(restart_now);

    btnAction.attachLongPressStart([]() {
        notifyUserActivity();

        isActionActive = false;

        initMenuButton();
        drawMenu();
    });

    display.clearBuffer();
    DesktopUI::window(display, 6, 3, 116, 58, "Power");
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(12, 25, "ACT x1   Shut Down");
    display.drawStr(12, 38, "ACT x2   Restart");
    display.drawStr(12, 51, "Hold ACT Back");
    display.setFontMode(0);
    display.sendBuffer();

    while (isActionActive) {
        btnAction.tick();
        btnOK.tick();

        esp_task_wdt_reset();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

// Shortcut overlay: double click returns to the lockscreen, single click asks
// for a firmware upload (DFU) and blocks until the board is reflashed.
void showShortcutGUI() {
    detachCallback();

    isGUIActive = true;

    btnOK.attachClick([]() {
        isGUIActive = false;

        RP2040Link::sendCommand(RP2040::System::DFU);

        display.clearBuffer();
        DesktopUI::window(display, 7, 10, 114, 44, "DFU Mode");
        display.setFont(u8g2_font_5x7_tr);
        display.drawStr(14, 34, "Upload firmware");
        display.drawStr(14, 44, "to proceed.");
        display.setFontMode(0);
        display.sendBuffer();

        while (true) {
            esp_task_wdt_reset();
            btnOK.tick();
            btnAction.tick();

            vTaskDelay(5);
            yield();
        }
    });

    btnOK.attachDoubleClick([]() {
        isGUIActive = false;

        display.clearBuffer();

        showLockscreen(true);

        initMenuButton();
        drawMenu();
    });

    display.clearBuffer();
    DesktopUI::window(display, 6, 6, 116, 52, "Shortcuts");
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(12, 31, "OK x1  DFU Mode");
    display.drawStr(12, 46, "OK x2  Lockscreen");
    display.setFontMode(0);
    display.sendBuffer();

    while (isGUIActive) {
        btnOK.tick();
        btnAction.tick();

        esp_task_wdt_reset();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

// ---------------------------------------------------------------------------
// 10. Menu input handling
// ---------------------------------------------------------------------------

// Marks the system as "user is active" for the power manager and idle timer.
static void notifyUserActivity() {
    powerNotifyActivity();
    lastActive = millis();
    gPower.notifyActivity();
}

// Accelerating auto-repeat while UP/DOWN is held down.
void handleLongPressScroll() {
    esp_task_wdt_reset();
    unsigned long now = millis();

    if (!longPressUpActive && !longPressDownActive) return;
    if (now - longPressScrollLast < (unsigned long)longPressScrollInterval) return;

    longPressScrollLast = now;
    longPressScrollCount++;

    // Every 5th repeat steps the interval down until the 40 ms floor.
    if (longPressScrollCount % 5 == 0) {
        longPressScrollInterval = max(40, longPressScrollInterval - 20);
    }

    if (longPressUpActive) {
        menuIndex = (menuIndex - 1 + menuCount) % menuCount;
    } else {
        menuIndex = (menuIndex + 1) % menuCount;
    }

    updateScroll();
    renderMenu(false);
}

// Wires the four buttons to the main menu behaviour.
void initMenuButton() {
    detachCallback();

    btnUp.attachClick([]() {
        notifyUserActivity();
        menuIndex = (menuIndex - 1 + menuCount) % menuCount;
        updateScroll();
        renderMenu(false);
    });

    btnDown.attachClick([]() {
        notifyUserActivity();
        menuIndex = (menuIndex + 1) % menuCount;
        updateScroll();
        renderMenu(false);
    });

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
        runApp(menuIndex);
    });

    btnAction.attachClick([]() {
        notifyUserActivity();

        // Wait for the physical release so the overlay does not see this press.
        while (digitalRead(BUTTON_ACTION) == LOW) {
            delay(10);
            esp_task_wdt_reset();
        }

        showActionGUI();
    });

    btnAction.attachLongPressStart([]() {
        notifyUserActivity();

        showShortcutGUI();

        initMenuButton();
        drawMenu();
    });
}

// ---------------------------------------------------------------------------
// 11. C3-DOS terminal (boot mode BL_BOOT_RCPM)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// 11a. "deploy" - hosts a tiny guess-the-number game server over WiFi
// ---------------------------------------------------------------------------

struct DeploySession {
    String gameName;
    String hostname;
    int port = 80;
    bool isAP = false;
    IPAddress localIP;
};

// "[  12s] message" style log line used by the deploy flow.
static void deployLog(const String& message) {
    Serial.print("  [");
    Serial.print(millis() / 1000);
    Serial.print("s] ");
    Serial.println(message);
}

// Parses "deploy <name> [port]". Returns false when the arguments are invalid
// (the usage message has already been printed in that case).
static bool parseDeployArgs(const String& input, DeploySession& session) {
    String rest = input.substring(7);  // strip the leading "deploy "
    rest.trim();

    int spaceIdx = rest.indexOf(' ');

    if (spaceIdx < 0) {
        session.gameName = rest;
    } else {
        String portStr = rest.substring(spaceIdx + 1);
        portStr.trim();
        session.gameName = rest.substring(0, spaceIdx);

        if (portStr.length() > 0) {
            session.port = portStr.toInt();
        }
    }

    if (session.gameName.length() == 0) {
        Serial.println("Usage: deploy <deployment_name> [port]");
        Serial.println("Example: deploy example 8080");
        return false;
    }

    if (session.port <= 0 || session.port > 65535) {
        Serial.println("ERROR: Invalid port number (1-65535)");
        return false;
    }

    session.hostname = "C3OS-" + session.gameName;
    return true;
}

static void showDeployStartScreen(const DeploySession& session) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, 10, "Deploying Game...");
    display.drawStr(0, 25, ("Game: " + session.gameName).c_str());
    display.drawStr(0, 40, ("Port: " + String(session.port)).c_str());
    display.sendBuffer();
}

// Steps [1/5] and [2/5]: join (or create) a network and set the hostname.
static void deployConnect(DeploySession& session) {
    Serial.print("\n[1/5] Checking WiFi connectivity... ");
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\n  WiFi not connected. Starting AP mode...");
        WiFi.mode(WIFI_AP);
        WiFi.softAP(("C3OS-" + session.gameName).c_str(), NULL, 1, 0, 1);
        Serial.println("  AP started! Connect WiFi to C3OS-" + session.gameName);
    } else {
        Serial.println("CONNECTED");
    }

    session.isAP = (WiFi.status() != WL_CONNECTED);
    session.localIP = session.isAP ? WiFi.softAPIP() : WiFi.localIP();

    Serial.print("  IP: ");
    Serial.println(session.localIP);
    if (!session.isAP) {
        Serial.print("  SSID: ");
        Serial.println(WiFi.SSID());
        Serial.print("  RSSI: ");
        Serial.print(WiFi.RSSI());
        Serial.println(" dBm");
    }

    Serial.print("\n[2/5] Setting hostname... ");
    if (!session.isAP) {
        WiFi.setHostname(session.hostname.c_str());
    }
    Serial.println(session.hostname);
}

// Step [3/5]: probe public resolvers and report the fastest one.
static void deployTestMirrors() {
    Serial.println("\n[3/5] Testing mirrors...");

    const char* mirrorIPs[] = {"8.8.8.8", "1.1.1.1", "208.67.222.222", "9.9.9.9"};
    const char* mirrorNames[] = {"Google", "Cloudflare", "OpenDNS", "Quad9"};
    const int mirrorCount = 4;

    int best = 99999;
    int bestIdx = -1;
    int losses = 0;

    for (int i = 0; i < mirrorCount; i++) {
        Serial.print("  ");
        Serial.print(mirrorNames[i]);
        Serial.print(" (");
        Serial.print(mirrorIPs[i]);
        Serial.print(")... ");

        IPAddress pingIP;
        pingIP.fromString(mirrorIPs[i]);

        WiFiClient c;
        unsigned long start = micros();
        bool ok = c.connect(pingIP, 53, 1000);
        unsigned long elapsed = micros() - start;

        if (ok) {
            c.stop();
            int ms = elapsed / 1000;
            Serial.print(ms);
            Serial.println(" ms");
            if (ms < best) {
                best = ms;
                bestIdx = i;
            }
        } else {
            Serial.println("TIMEOUT");
            losses++;
        }
    }

    int lossPct = (losses * 100) / mirrorCount;
    Serial.print("  Packet loss: ");
    Serial.print(lossPct);
    Serial.println("%");

    if (bestIdx >= 0) {
        Serial.print("  Fastest: ");
        Serial.print(mirrorNames[bestIdx]);
        Serial.print(" (");
        Serial.print(best);
        Serial.println(" ms)");
    }
}

// Step [4/5]: single TCP round-trip to check general connectivity.
static void deployTestPacketTransfer() {
    Serial.println("\n[4/5] Packet transfer check...");

    WiFiClient tc;
    unsigned long t0 = micros();
    if (tc.connect("8.8.8.8", 53, 2000)) {
        tc.stop();
        unsigned long rtt = (micros() - t0) / 1000;
        Serial.print("  RTT: ");
        Serial.print(rtt);
        Serial.println(" ms");
        Serial.println("  Status: OK");
    } else {
        Serial.println("  Status: WARNING (limited connectivity)");
    }
}

// Steps [3/5] + [4/5], skipped entirely when running as an access point.
static void deployRunDiagnostics(const DeploySession& session) {
    if (session.isAP) {
        Serial.println("\n[3/5] AP mode - skipping mirror tests");
        Serial.println("[4/5] AP mode - skipping packet transfer test");
        return;
    }

    deployTestMirrors();
    deployTestPacketTransfer();
}

static void deployPrintSummary(const DeploySession& session) {
    Serial.println("\n========================================");
    Serial.println("  DEPLOYMENT COMPLETE!");
    Serial.println("========================================");
    Serial.print("  Game     : ");
    Serial.println(session.gameName);
    Serial.print("  Address  : ");
    Serial.print(session.localIP);
    Serial.print(":");
    Serial.println(session.port);
    Serial.print("  Hostname : ");
    Serial.println(session.hostname);
    Serial.print("  Mode     : ");
    Serial.println(session.isAP ? "AP (hotspot)" : "STA (WiFi)");
    Serial.println("  Status   : RUNNING");
    Serial.println("----------------------------------------");
    Serial.print("  Connect  : telnet ");
    Serial.print(session.localIP);
    Serial.print(" ");
    Serial.println(session.port);
    Serial.println("========================================\n");
}

static void showDeployOnlineScreen(const DeploySession& session) {
    display.clearBuffer();
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(0, 8, "GAME SERVER ONLINE");
    display.drawHLine(0, 10, 128);
    display.drawStr(0, 20, ("Game: " + session.gameName).c_str());
    display.drawStr(0, 30, (session.localIP.toString() + ":" + String(session.port)).c_str());
    display.drawStr(0, 40, ("Host: " + session.hostname).c_str());
    display.drawStr(0, 55, "Type 'stop' to quit");
    display.sendBuffer();
}

// Accept loop: up to 5 telnet clients play "guess 1-100".
// Stops on the OK button or "stop"/"exit"/"terminate" typed over serial.
static void runDeployServer(WiFiServer& server, const DeploySession& session) {
    int secret = esp_random() % 100 + 1;
    WiFiClient clients[5];
    int nclients = 0;
    bool running = true;
    unsigned long lastLog = 0;

    while (running) {
        esp_task_wdt_reset();

        WiFiClient newc = server.available();
        if (newc) {
            if (nclients < 5) {
                clients[nclients] = newc;
                clients[nclients].println("=== " + session.gameName + " on C3OS ===");
                clients[nclients].println("Guess number 1-100. Type 'guess <n>' or 'quit'");
                nclients++;
                deployLog("[CONNECT] Players: " + String(nclients));
            } else {
                newc.println("Server full (max 5)");
                newc.stop();
            }
        }

        for (int i = 0; i < nclients; i++) {
            if (clients[i] && clients[i].connected()) {
                if (clients[i].available()) {
                    String cmd = clients[i].readStringUntil('\n');
                    cmd.trim();

                    if (cmd == "quit") {
                        clients[i].println("Goodbye!");
                        clients[i].stop();
                        deployLog("[DISCONNECT] Player left (" + String(nclients - 1) + " remain)");
                    } else if (cmd.startsWith("guess ")) {
                        int g = cmd.substring(6).toInt();
                        deployLog("Player guessed: " + String(g));

                        if (g == secret) {
                            clients[i].println("CORRECT! New number chosen.");
                            secret = esp_random() % 100 + 1;
                        } else if (g < secret) {
                            clients[i].println("Higher!");
                        } else {
                            clients[i].println("Lower!");
                        }
                    } else {
                        clients[i].println("Commands: guess <n>, quit");
                    }
                }
            } else {
                // Drop the disconnected client and shift the rest down.
                for (int j = i; j < nclients - 1; j++) {
                    clients[j] = clients[j + 1];
                }
                nclients--;
                i--;
            }
        }

        if (millis() - lastLog > 10000) {
            lastLog = millis();
            deployLog("Server: " + String(nclients) + " active connections");

            Serial.println();
            deployLog("Server: Heap: " + String(ESP.getFreeHeap()) + " bytes");
        }

        btnOK.tick();
        if (digitalRead(BUTTON_OK) == LOW) {
            Serial.println("\n  [TERMINATE] OK button pressed, stopping server...");
            running = false;
        }

        if (Serial.available()) {
            String sc = Serial.readStringUntil('\n');
            sc.trim();
            if (sc.equalsIgnoreCase("stop") || sc.equalsIgnoreCase("exit") ||
                sc.equalsIgnoreCase("terminate")) {
                running = false;
            }
        }

        delay(10);
    }

    server.close();
    for (int i = 0; i < nclients; i++) {
        if (clients[i]) clients[i].stop();
    }
    deployLog("Server stopped.");
}

static void handleDeploy(const String& inputBuffer) {
    DeploySession session;
    if (!parseDeployArgs(inputBuffer, session)) return;

    Serial.println("\n=== C3OS EVVR DEPLOYMENT ===");
    Serial.println("================================");
    Serial.print("Game: ");
    Serial.println(session.gameName);

    showDeployStartScreen(session);

    deployConnect(session);
    deployRunDiagnostics(session);

    Serial.println("\n[5/5] Launching server...");
    WiFiServer server(session.port);
    server.begin();

    deployPrintSummary(session);
    showDeployOnlineScreen(session);

    runDeployServer(server, session);
}

// ---------------------------------------------------------------------------
// 11b. DOS built-in commands
// ---------------------------------------------------------------------------

static void dosCommandVer() {
    Serial.println("C3-DOS [Version 1.0.25]");
    Serial.println("Running on ESP32-C3 RISC-V Architecture");

    display.clearBuffer();
    display.drawStr(0, 10, "A:\\> ver");
    display.drawStr(0, 25, "C3-DOS v1.0");
    display.drawStr(0, 40, "ESP32-C3 Mini OS");
}

static void dosCommandCls() {
    Serial.print("\e[H\e[J");

    display.clearBuffer();
}

static void dosCommandReboot() {
    display.clearBuffer();
    display.drawStr(40, 35, "Rebooting...");
    display.sendBuffer();

    Serial.println("Rebooting...");
    esp_restart();
}

static void dosCommandMem() {
    uint32_t freeHeap = ESP.getFreeHeap();
    Serial.printf("   %d bytes total conventional memory\n", 400000);
    Serial.printf("   %d bytes available to DOS\n", freeHeap);

    display.clearBuffer();
    display.drawStr(0, 10, "A:\\> mem");
    display.setCursor(0, 30);
    display.print("Free RAM:");
    display.setCursor(0, 45);
    display.print(freeHeap);
    display.print(" Bytes");
}

static void dosCommandDir() {
    Serial.println(" Volume in drive A has no label.");
    Serial.println(" Directory of A:\\\n");

    display.clearBuffer();
    display.drawStr(0, 10, "A:\\> dir");
    int oledY = 25;

    File root = LittleFS.open("/");
    File file = root.openNextFile();
    int fileCount = 0;

    while (file) {
        Serial.printf("%-12s\t%d bytes\n", file.name(), file.size());

        if (fileCount < 3) {
            display.setCursor(0, oledY);
            display.print(file.name());
            display.print(" ");
            display.print(file.size());
            oledY += 12;
        }
        fileCount++;
        file = root.openNextFile();
    }
    Serial.printf("\n\t%d File(s) listed.\n", fileCount);
}

static void dosCommandType(const String& inputBuffer) {
    String filename = inputBuffer.substring(5);
    filename.trim();
    if (!filename.startsWith("/")) filename = "/" + filename;

    File f = LittleFS.open(filename, "r");
    if (!f) {
        Serial.println("File not found.");
        return;
    }

    Serial.printf("Reading %s:\n---\n", filename.c_str());
    display.clearBuffer();
    display.setCursor(0, 10);
    display.print("Reading: ");
    display.print(filename);

    while (f.available()) {
        char fileChar = f.read();
        Serial.write(fileChar);
    }
    f.close();
    Serial.println("\n---");
}

static void dosCommandHelp() {
    Serial.println("Supported commands:");
    Serial.println("  DIR          - List files in LittleFS");
    Serial.println("  TYPE         - Display contents (e.g., type boot.txt)");
    Serial.println("  MEM          - Check free memory");
    Serial.println("  VER          - Display version");
    Serial.println("  CLS          - Clear screen");
    Serial.println("  DEPLOY       - Host game server (deploy <name> [port])");
    Serial.println("  EEPROM       - EEPROM info/status");
    Serial.println("  EEPROM SAVE  - Save settings to EEPROM");
    Serial.println("  EEPROM LOAD  - Load settings from EEPROM");
    Serial.println("  READ EEPROM  - Raw hex dump (e.g., read EEPROM 0 32)");
    Serial.println("  WRITE EEPROM - Raw byte write (e.g., write EEPROM 0 48 65)");
    Serial.println("  FLASH EEPROM - Erase entire EEPROM chip");
    Serial.println("  I2CSCAN      - Scan the working I2C slave");
    Serial.println("  PLUGINS      - List installed Lua plugins");
    Serial.println("  EXIT         - Return to Main OS Menu");
    Serial.println("\nLua plugins:");
    DOSPlugins::list();
}

// "read EEPROM <address> <length>" - hex dump of a raw EEPROM range.
static void dosCommandEepromRead(const String& inputBuffer) {
    String rest = inputBuffer.substring(11);
    rest.trim();

    int spaceIdx = rest.indexOf(' ');
    if (spaceIdx <= 0) {
        Serial.println("Usage: read EEPROM [address] [length]");
        return;
    }

    String addrStr = rest.substring(0, spaceIdx);
    String lenStr = rest.substring(spaceIdx + 1);
    addrStr.trim();
    lenStr.trim();

    uint16_t addr = (uint16_t)strtoul(addrStr.c_str(), NULL, 0);
    uint16_t len = (uint16_t)strtoul(lenStr.c_str(), NULL, 0);

    if (len == 0) {
        Serial.println("Error: length must be > 0");
        return;
    }

    if (addr + len > EEPROM_SIZE) len = EEPROM_SIZE - addr;
    if (len > 256) len = 256;

    uint8_t buffer[256];
    if (!eep.readBlock(addr, buffer, len)) {
        Serial.println("Error reading EEPROM");
        display.clearBuffer();
        display.drawStr(0, 10, "EEPROM Read Error");
        return;
    }

    Serial.printf("EEPROM dump @0x%04X (%d bytes):\n", addr, len);
    for (uint16_t i = 0; i < len; i++) {
        if (i % 16 == 0) {
            if (i > 0) Serial.println();
            Serial.printf("  %04X: ", addr + i);
        }
        Serial.printf("%02X ", buffer[i]);
    }
    Serial.println();

    display.clearBuffer();
    char line[32];
    snprintf(line, sizeof(line), "EEPROM @0x%04X", addr);
    display.drawStr(0, 10, line);

    int oledY = 25;
    for (uint16_t i = 0; i < min(len, (uint16_t)16); i++) {
        if (i % 8 == 0) {
            display.setCursor(0, oledY);
            oledY += 12;
        }
        display.print(buffer[i], HEX);
        display.print(" ");
    }
}

// "write EEPROM <address> <byte1> <byte2> ..." - raw byte write.
static void dosCommandEepromWrite(const String& inputBuffer) {
    String rest = inputBuffer.substring(12);
    rest.trim();

    int spaceIdx = rest.indexOf(' ');
    if (spaceIdx <= 0) {
        Serial.println("Usage: write EEPROM [address] [byte1] [byte2] ...");
        return;
    }

    String addrStr = rest.substring(0, spaceIdx);
    String dataStr = rest.substring(spaceIdx + 1);
    addrStr.trim();
    dataStr.trim();

    uint16_t addr = (uint16_t)strtoul(addrStr.c_str(), NULL, 0);

    uint8_t data[256];
    uint16_t dataLen = 0;
    int pos = 0;

    while (pos < dataStr.length() && dataLen < 256) {
        while (pos < dataStr.length() && dataStr[pos] == ' ') pos++;
        if (pos >= dataStr.length()) break;

        int endPos = pos;
        while (endPos < dataStr.length() && dataStr[endPos] != ' ') endPos++;

        String token = dataStr.substring(pos, endPos);
        data[dataLen++] = (uint8_t)strtoul(token.c_str(), NULL, 16);
        pos = endPos + 1;
    }

    if (dataLen == 0) {
        Serial.println("Error: no data bytes specified");
        return;
    }
    if (addr + dataLen > EEPROM_SIZE) {
        Serial.println("Error: data exceeds EEPROM bounds");
        return;
    }

    if (eep.writeBlock(addr, data, dataLen)) {
        Serial.printf("Wrote %d bytes to EEPROM @0x%04X\n", dataLen, addr);

        display.clearBuffer();
        char line[32];
        snprintf(line, sizeof(line), "Wrote %d bytes", dataLen);
        display.drawStr(0, 10, line);
        snprintf(line, sizeof(line), "to 0x%04X", addr);
        display.drawStr(0, 25, line);
    } else {
        Serial.println("Error writing EEPROM");
        display.clearBuffer();
        display.drawStr(0, 10, "EEPROM Write Error");
    }
}

// "EEPROM" / "EEPROM INFO" - capacity, block usage and settings presence.
static void dosCommandEepromInfo() {
    uint16_t totalBlocks = EEPROM_SIZE / BLOCK_SIZE;
    uint16_t usedBlocks = 0;
    for (uint16_t b = 0; b < totalBlocks; b++) {
        uint8_t marker;
        eep.readBlock(b * BLOCK_SIZE, &marker, 1);
        if (marker != 0xFF) usedBlocks++;
    }

    Serial.printf("EEPROM: %d KB (%d bytes)\n", EEPROM_SIZE / 1024, EEPROM_SIZE);
    Serial.printf("Block size: %d bytes, Total blocks: %d\n", BLOCK_SIZE, totalBlocks);
    Serial.printf("Used blocks: %d, Free blocks: %d\n", usedBlocks, totalBlocks - usedBlocks);

    bool hasSettings = false;
    if (Settings::instance) {
        uint8_t buf[BLOCK_SIZE];
        hasSettings = readLastValidBlock(buf, BLOCK_SIZE - 1);
    }
    Serial.printf("Settings on EEPROM: %s\n", hasSettings ? "YES" : "NO");

    display.clearBuffer();
    char line[32];
    snprintf(line, sizeof(line), "EEPROM %dKB", EEPROM_SIZE / 1024);
    display.drawStr(0, 10, line);
    snprintf(line, sizeof(line), "Free: %d blocks", totalBlocks - usedBlocks);
    display.drawStr(0, 25, line);
    display.drawStr(0, 40, hasSettings ? "Settings: SAVED" : "Settings: NONE");
}

static void dosCommandEepromSave() {
    if (!Settings::instance) {
        display.clearBuffer();
        display.drawStr(0, 10, "Settings not avail");
        display.sendBuffer();
        Serial.println("Error: Settings not available");
        return;
    }

    if (Settings::instance->saveToEEPROM()) {
        display.clearBuffer();
        display.drawStr(0, 10, "EEPROM Save OK");
        display.sendBuffer();
        Serial.println("Settings saved to EEPROM");
    } else {
        display.clearBuffer();
        display.drawStr(0, 10, "EEPROM Save FAILED");
        display.sendBuffer();
        Serial.println("Error: Failed to save to EEPROM");
    }
}

static void dosCommandEepromLoad() {
    if (!Settings::instance) {
        display.clearBuffer();
        display.drawStr(0, 10, "Settings not avail");
        display.sendBuffer();
        Serial.println("Error: Settings not available");
        return;
    }

    if (Settings::instance->loadFromEEPROM()) {
        display.clearBuffer();
        display.drawStr(0, 10, "EEPROM Load OK");
        display.sendBuffer();
        Settings::instance->apply();
        Serial.println("Settings loaded from EEPROM and applied");
    } else {
        display.clearBuffer();
        display.drawStr(0, 10, "No EEPROM data");
        display.sendBuffer();
        Serial.println("Error: No valid settings on EEPROM");
    }
}

// "flash EEPROM" - write 0xFF over the whole chip.
static void dosCommandEepromFlash() {
    Serial.println("Flashing EEPROM (writing 0xFF to all bytes)...");
    display.clearBuffer();
    display.drawStr(0, 10, "Flashing EEPROM...");
    display.sendBuffer();

    uint8_t page[64];
    memset(page, 0xFF, 64);

    for (uint16_t addr = 0; addr < EEPROM_SIZE; addr += 64) {
        eep.writeBlock(addr, page, 64);
        if (addr % 4096 == 0) {
            Serial.printf("  Progress: %d/%d bytes\n", addr, EEPROM_SIZE);
            display.clearBuffer();
            char line[32];
            snprintf(line, sizeof(line), "Flash %d/%d", addr, EEPROM_SIZE);
            display.drawStr(0, 10, line);
            display.sendBuffer();
        }
        esp_task_wdt_reset();
    }

    Serial.println("EEPROM flash complete!");
    display.clearBuffer();
    display.drawStr(0, 10, "EEPROM Flash OK");
    display.sendBuffer();
}

static void dosCommandI2cScan() {
    Serial.println("Scanning I2C bus...");
    display.clearBuffer();
    display.drawStr(0, 10, "Scanning I2C bus...");
    display.sendBuffer();

    byte error, address;
    int nDevices = 0;

    for (address = 1; address < 127; address++) {
        Wire.beginTransmission(address);
        error = Wire.endTransmission();

        if (error == 0) {
            Serial.print("I2C slave found at address 0x");
            if (address < 16) Serial.print("0");
            Serial.print(address, HEX);
            Serial.println("  !");

            nDevices++;
        } else if (error == 4) {
            Serial.print("Unknown error at address 0x");
            if (address < 16) Serial.print("0");
            Serial.println(address, HEX);
        }
    }

    if (nDevices > 0) {
        Serial.print(nDevices, DEC);
    } else {
        Serial.print("0. Done\n");
    }
}

// ---------------------------------------------------------------------------
// 11c. Stress test - memory / filesystem / display benchmark
// ---------------------------------------------------------------------------

static void dosRunStressTest() {
    Serial.println("\n=== C3OS STRESS MODE START ===\n");

    int memScore = 0;
    int fsScore = 0;
    int uiScore = 0;

    unsigned long startTime = millis();

    // --- 1. Memory stress ---------------------------------------------------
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

    // --- 2. Filesystem stress ----------------------------------------------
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

    // --- 3. Display stress --------------------------------------------------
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

    // --- Cleanup + report ---------------------------------------------------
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

// ---------------------------------------------------------------------------
// 11d. Command dispatch + shell loop
// ---------------------------------------------------------------------------

// Executes one command line. Returns true when the shell should exit back to
// the OS menu (the "exit" command).
static bool dosExecute(const String& inputBuffer) {
    if (inputBuffer.equalsIgnoreCase("ver")) {
        dosCommandVer();
    } else if (inputBuffer.equalsIgnoreCase("cls")) {
        dosCommandCls();
    } else if (inputBuffer.equalsIgnoreCase("stress")) {
        dosRunStressTest();
    } else if (inputBuffer.equalsIgnoreCase("reboot")) {
        dosCommandReboot();
    } else if (inputBuffer.equalsIgnoreCase("mem")) {
        dosCommandMem();
    } else if (inputBuffer.equalsIgnoreCase("dir")) {
        dosCommandDir();
    } else if (inputBuffer.startsWith("type ")) {
        dosCommandType(inputBuffer);
    } else if (inputBuffer.startsWith("deploy ")) {
        handleDeploy(inputBuffer);
    } else if (inputBuffer.equalsIgnoreCase("help")) {
        dosCommandHelp();
    } else if (inputBuffer.equalsIgnoreCase("plugins")) {
        DOSPlugins::list();
    } else if (inputBuffer.startsWith("read EEPROM") || inputBuffer.startsWith("read eeprom") ||
               inputBuffer.startsWith("READ EEPROM")) {
        dosCommandEepromRead(inputBuffer);
    } else if (inputBuffer.startsWith("write EEPROM") || inputBuffer.startsWith("write eeprom") ||
               inputBuffer.startsWith("WRITE EEPROM")) {
        dosCommandEepromWrite(inputBuffer);
    } else if (inputBuffer.equalsIgnoreCase("EEPROM") ||
               inputBuffer.equalsIgnoreCase("EEPROM INFO")) {
        dosCommandEepromInfo();
    } else if (inputBuffer.equalsIgnoreCase("EEPROM SAVE")) {
        dosCommandEepromSave();
    } else if (inputBuffer.equalsIgnoreCase("EEPROM LOAD")) {
        dosCommandEepromLoad();
    } else if (inputBuffer.equalsIgnoreCase("flash EEPROM")) {
        dosCommandEepromFlash();
    } else if (inputBuffer.equalsIgnoreCase("i2cscan")) {
        dosCommandI2cScan();
    } else if (inputBuffer.equalsIgnoreCase("exit")) {
        Serial.println("Exiting DOS environment...");
        return true;
    } else if (!DOSPlugins::run(inputBuffer)) {
        Serial.println("Bad command or file name");

        display.clearBuffer();
        display.drawStr(0, 10, "Bad command");
    }

    return false;
}

// The C3-DOS environment selected from the bootloader menu (BL_BOOT_RCPM).
// Runs until the user types "exit".
static void runC3DOS() {
    Serial.println("\n\nStarting C3-DOS...");
    delay(500);

    display.clearBuffer();
    DesktopUI::titleBar(display, 0, 0, 128, "C3-DOS Version 1.0");
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(4, 23, "Copyright (C) 2026");
    display.drawStr(4, 33, "LittleFS Mount: OK");
    display.drawStr(4, 43, "RAM Available: OK");
    display.drawStr(0, 58, "A:\\>");
    display.setFontMode(0);
    display.sendBuffer();

    Serial.println("C3-DOS Version 1.0");
    Serial.println("Copyright (C) 2026 Ardyan");
    Serial.print("A:\\>");

    DOSPlugins::load();

    String inputBuffer = "";

    while (true) {
        esp_task_wdt_reset();

        if (Serial.available() > 0) {
            char ch = Serial.read();

            if (ch == '\n' || ch == '\r') {
                Serial.println();
                inputBuffer.trim();

                if (inputBuffer.length() > 0 && dosExecute(inputBuffer)) {
                    break;  // "exit" -> back to the OS menu
                }

                Serial.print("\nA:\\>");
                display.drawStr(0, 58, "A:\\>");
                display.sendBuffer();

                inputBuffer = "";
            } else if (ch == 8 || ch == 127) {
                // Backspace / DEL
                if (inputBuffer.length() > 0) {
                    inputBuffer.remove(inputBuffer.length() - 1);
                    Serial.print("\b \b");
                }
            } else {
                inputBuffer += ch;
                Serial.print(ch);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 12. setup() / loop()
// ---------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
    Serial.println("Boot start");
    esp_reset_reason_t reason = esp_reset_reason();
    Serial.printf("Reset reason: %d\n", reason);

    // --- Bus + display ------------------------------------------------------
    delay(50);
    Wire.begin(SDA_PIN, SCL_PIN, 800000);
    Wire.setTimeOut(50);
    Wire.setClock(800000);

    eep.begin();  // Ensure EEPROM is initialized

    display.setBusClock(800000);
    i2cMutex = xSemaphoreCreateMutex();

    display.begin();
    display.setContrast(200);
    display.setFont(u8g2_font_6x10_tr);
    display.setBitmapMode(1);

    display.sendBuffer();

    lastTick_wd = millis();

    // --- Crash handling -----------------------------------------------------
    CrashEngine::begin();
    SecurityKernel::begin();

    if (CrashEngine::shouldEnterSafeMode()) runCrashManager();

    if (crash_magic == CRASH_MAGIC_PENDING) handle_crash_recovery();

    crash_magic = 0;

    Serial.println("I made to be here!");

    // --- Task watchdog ------------------------------------------------------
    esp_err_t wdt_err = esp_task_wdt_add(NULL);
    if (wdt_err != ESP_OK && wdt_err != ESP_ERR_INVALID_ARG) {
        // ESP_ERR_INVALID_ARG means the task is already subscribed - that is fine.
        Serial.printf("[WDT] Warning: esp_task_wdt_add returned 0x%x\n", wdt_err);
    }
    esp_task_wdt_reset();

    // --- Bootloader menu ----------------------------------------------------
    if (LittleFS.begin(false) && LittleFS.exists("/cfg/force_bootloader")) {
        LittleFS.remove("/cfg/force_bootloader");
        BootloaderUI bl(&display, &btnUp, &btnDown, &btnOK);
        bl.showMenu(3600);
        esp_restart();
    }

    BootloaderUI bootloader(&display, &btnUp, &btnDown, &btnOK);
    BootMode selectedMode = bootloader.showMenu(1);

    switch (selectedMode) {
        case BL_BOOT_NORMAL:
            boot();
            Liveness::Notifications::show("C3OS Ready");
            break;

        case BL_BOOT_RECOVERY:
            SystemRescue::run(&display, &btnUp, &btnDown, &btnOK);
            esp_restart();
            break;

        case BL_BOOT_DFU:
            break;

        case BL_BOOT_RCPM:
            runC3DOS();
            break;
    }
}

void loop() {
    btnUp.tick();
    btnDown.tick();
    btnOK.tick();
    btnAction.tick();

    unsigned long now = millis();

    timerTick();

    anr_update_handler();
    ProcessManager::instance().update();
    if (anrActive) {
        drawANROverlay();
        return;
    }

    if (pendingLockscreen && sysConfig.use_login) {
        pendingLockscreen = false;
        showLockscreen(true);
    }

    gPower.loop();

    // Input redraws immediately. Cap background refresh during animation.
    static unsigned long lastMenuFrame = 0;
    const bool animating = isScrolling || menuFocusAnimating;
    const unsigned long frameInterval = animating ? DesktopUI::animationFrameInterval : 80;
    if (!appRunning && (animating || systemUIActive) && now - lastMenuFrame >= frameInterval) {
        renderMenu(false);
        lastMenuFrame = now;
    }

    handleLongPressScroll();

    if (millis() - lastActive > SLEEP_TIMEOUT) {
        display.clearBuffer();
        enterSleep();
        lastActive = millis();
        isOnSleepMode = true;
    }

    if (dnsRunning && WiFi.softAPgetStationNum() > 0) dnsServer.processNextRequest();

    server.handleClient();
    processSerialInput();

    lastTick_wd = millis();

    esp_task_wdt_reset();
    last_heartbeat = millis();

    delay(1);
}
