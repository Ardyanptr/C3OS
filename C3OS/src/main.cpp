/* This project was created by Ardyan Ardasyah @ 24 / 03 / 2025
 * Any changes, please use the commit and push to main @ GitHub
 * Current main.cpp version: 1.0.10-E1B
 */

#include "component/C3EC.h"
#include "system16/security/tpm/C3TPM.h"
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
#include "component/TextInput.h"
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
#include "system16/dos/Terminal.h"
#include "system16/power.h"
#include "system16/state_manager.h"
#include "system16/update.h"
#include "system16/security/Troops.h"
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

// rust go brr
extern "C" uint32_t c3rust_add(uint32_t a, uint32_t b);

// Declare these functions first because several screens call each other.

void showLockscreen(bool isWake);
void drawMenu();
void boot();
void initMenuButton();
void updateScroll();
void runApp(int index);
void runCrashManager();

static void notifyUserActivity();

// Keep this order. Later files use names defined in earlier ones.
#include "system16/Desk.h"
#include "runtime/RuntimeState.inc"
#include "runtime/SystemHooks.inc"
#include "runtime/AppEntries.inc"
#include "runtime/Launcher.inc"
#include "runtime/MenuInput.inc"

static void initBusAndDisplay() {
    delay(50);
    // SDA carries data and SCL sets the pace. The last number is the clock speed in Hz.
    Wire.begin(SDA_PIN, SCL_PIN, 800000);
    Wire.setTimeOut(50);
    Wire.setClock(800000);

    eep.begin();

    // Think of the mutex as the one key to the bus. Tasks that take it get a turn to talk.
    i2cMutex = xSemaphoreCreateMutex();

    // GPU2Pico: ESP32C3 drives OLED (master), RP2040 is GPU slave (0x42)
    display.begin();
    // Shorten navigation debounce without changing long-press thresholds.
    btnUp.setDebounceTicks(20);
    btnDown.setDebounceTicks(20);
    btnOK.setDebounceTicks(20);
    btnAction.setDebounceTicks(20);
    display.setContrast(200);
    display.setFont(u8g2_font_6x10_tr);
    display.setBitmapMode(1);

    display.sendBuffer();

    lastTick_wd = millis();
}

static void startTaskWatchdog() {
    // The watchdog checks whether this task is still alive. NULL selects the current task.
    // Each reset below tells the watchdog we made it through another checkpoint.
    esp_err_t wdt_err = esp_task_wdt_add(NULL);
    if (wdt_err != ESP_OK && wdt_err != ESP_ERR_INVALID_ARG) {
        // Report unexpected errors when registering this task with the watchdog.
        Serial.printf("[WDT] Warning: esp_task_wdt_add returned 0x%x\n", wdt_err);
    }
    esp_task_wdt_reset();
}

static void runBootMenu(bool storageReady) {
    const char* flag = "/cfg/force_bootloader";
    bool manual = !storageReady || (LittleFS.begin(false) && LittleFS.exists(flag));
    if (storageReady && manual && !LittleFS.remove(flag)) Serial.println("[Boot] Cannot clear menu flag");
    BootloaderUI menu(&display);
    for (;;) {
        C3EC::stage(EC::Stage::BootMenu);
        BootMode target = menu.showMenu(manual ? 0 : 5);
        if (target == BL_BOOT_RCPM) {
            C3EC::stage(EC::Stage::Console);
            ConsoleExit next = runC3DOS();
            manual = true;
            if (next == ConsoleExit::Menu) continue;
            boot_mode = next == ConsoleExit::Safe ? BOOT_SAFE : BOOT_NORMAL;
            target = BL_BOOT_NORMAL;
        }
        manual = true;
        Serial.printf("[Boot] Target %d\n", int(target));
        switch (target) {
            case BL_BOOT_NORMAL:
                if (!storageReady || (boot_mode == BOOT_NORMAL && !C3Update::startTrial())) {
                    display.clearBuffer();
                    display.setFont(u8g2_font_5x7_tr);
                    display.drawStr(3, 24, "LittleFS / update error");
                    display.drawStr(3, 40, "RCPM or Recovery");
                    display.sendBuffer();
                    delay(1800);
                    break;
                }
                boot();
                C3EC::stage(EC::Stage::Desktop);
                Liveness::Notifications::show("C3OS Ready");
                return;
            case BL_BOOT_RECOVERY:
                C3EC::stage(EC::Stage::Recovery);
                SystemRescue::run(&display, &btnUp, &btnDown, &btnOK);
                esp_restart();
                break;
            case BL_BOOT_DFU: {
                const bool sent = RP2040Link::sendCommand(RP2040::System::DFU);
                display.clearBuffer();
                display.setFont(u8g2_font_5x7_tr);
                display.drawStr(2, 15, "RP2040 DFU");
                display.drawStr(2, 30, sent ? "Check RPI-RP2 drive" : "Pico did not respond");
                display.drawStr(2, 43, sent ? "Copy firmware.uf2" : "Check I2C connection");
                display.drawStr(2, 60, "ACTION: Boot menu");
                display.sendBuffer();
                while (digitalRead(BUTTON_ACTION)) {
                    esp_task_wdt_reset();
                    delay(10);
                }
                while (!digitalRead(BUTTON_ACTION)) { esp_task_wdt_reset(); delay(10); }
                break;
            }
            default:
                break;
        }
    }
}

void setup() {
    Serial.begin(115200);
    Serial.println("Boot start");
    esp_reset_reason_t reason = esp_reset_reason();
    Serial.printf("Reset reason: %d\n", reason);

    initBusAndDisplay();
    startTaskWatchdog();
    const bool storageReady = C3Update::beforeBoot();

    C3EC::begin();
    // Each stage tells the Pico how far startup got. If boot freezes, check the last stage.
    C3EC::stage(EC::Stage::NVRAM);
    C3TPM::bootSession();
    C3EC::stage(EC::Stage::TPM);
    C3EC::stage(EC::Stage::Filesystem);
    CrashEngine::begin();
    handle_crash_recovery(reason);
    C3EC::stage(EC::Stage::Security);
    SecurityKernel::begin();

    Serial.println(c3rust_add(20, 22));

    runBootMenu(storageReady);
}

static void refreshMenuIfNeeded(unsigned long now) {
    // Button presses redraw immediately. This timer handles background updates
    constexpr unsigned long idleFrameMs = 80;
    // Why the fuck are there two speeds? Smooth motion needs more frames btw
    // When the menu sits still, we can wait 80 ms between redraws
    const bool animating = isScrolling || menuFocusAnimating;
    const unsigned long frameInterval = animating ? DesktopUI::animationFrameInterval : idleFrameMs;
    // An open app owns the screen. Drawing the menu now would paint over it.
    if (!appRunning && (animating || systemUIActive) && now - lastMenuFrame >= frameInterval) {
        renderMenu(false);
    }
}

void loop() {
    // Each tick checks for changes. A held button needs repeated checks to become a long press.
    btnUp.tick(!digitalRead(BUTTON_UP) || deskPressed(BUTTON_UP));
    btnDown.tick(!digitalRead(BUTTON_DOWN) || deskPressed(BUTTON_DOWN));
    btnOK.tick(!digitalRead(BUTTON_OK) || deskPressed(BUTTON_OK));
    btnAction.tick(!digitalRead(BUTTON_ACTION) || deskPressed(BUTTON_ACTION));

    timerTick();

    anr_update_handler();
    ProcessManager::instance().update();
    // Keep the warning visible while the app is stuck.
    if (anrActive) {
        drawANROverlay();
        return;
    }

    if (pendingLockscreen && sysConfig.use_login) {
        // Clear the request before opening the lock screen so the next loop does not lock us out again.
        pendingLockscreen = false;
        showLockscreen(true);
    }

    gPower.loop();

    LauncherPanels::update();
    if (LauncherPanels::screen == LauncherPanels::Screen::None) {
        handleLongPressScroll();
        refreshMenuIfNeeded(millis());
    }

    if (millis() - lastActive > SLEEP_TIMEOUT) {
        display.clearBuffer();
        enterSleep();
        // Start a fresh idle period when we wake up.
        lastActive = millis();
        isOnSleepMode = true;
    }

    if (dnsRunning && WiFi.softAPgetStationNum() > 0) {
        dnsServer.processNextRequest();
    }

    server.handleClient();
    processSerialInput();

    lastTick_wd = millis();

    esp_task_wdt_reset();
    last_heartbeat = millis();

    delay(1);
}
