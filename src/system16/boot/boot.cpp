#include "component/PhoneService.h"
#include "component/C3EC.h"
#include "system16/prism/Prism.h"
#include "boot.h"
#include <stdarg.h>

#include <string>
#include <vector>

#include "component/hardware/eeprom.h"
#include "component/rp2040link.h"
#include "component/queuer.h"
#include "component/ui_enhancements.h"
#include "component/wifiservice.h"
#include "esp_task_wdt.h"
#include "icons/icon.h"
#include "system16/AT24C256_EEPROM.h"
#include "system16/CrashLog.h"
#include "system16/loader.h"
#include "system16/lua_l/lua_l.h"
#include "system16/oled_animation.h"
#include "system16/state.h"
#include "system16/update.h"
#include "system16/security/Troops.h"
#include "app/Essential/Settings.h"

std::vector<String> bootLogs;
const int MAX_LOG_LINES = 5;

void addBootLog(String msg) {
    bootLogs.push_back("> " + msg);
    if (bootLogs.size() > MAX_LOG_LINES) bootLogs.erase(bootLogs.begin());
}

// Ten single-line messages fit on the 128x64 OLED.
constexpr uint8_t BOOT_ROWS = 10;
constexpr uint8_t BOOT_COLUMNS = 32;
static char bootLines[BOOT_ROWS][BOOT_COLUMNS + 1];
static uint32_t bootLineCount = 0;
static unsigned long lastBootFrame = 0;
static constexpr uint8_t FAST_LOG_PAUSE_MS = 2;
static uint8_t bootLineInterval = 30;
static bool bootSplashVisible = false;
static uint8_t bootProgress = 0;

static void drawBootConsole() {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFontMode(1);
    display.setFont(u8g2_font_4x6_tr);
    const uint32_t first = bootLineCount > BOOT_ROWS ? bootLineCount - BOOT_ROWS : 0;
    for (uint32_t line = first; line < bootLineCount; ++line) {
        display.drawStr(0, 6 + (line - first) * 6, bootLines[line % BOOT_ROWS]);
    }
    display.setFontMode(0);
    display.sendChangedBuffer(bootLineCount == 1);
}

static void pushBootLine(const char* text) {
    const unsigned long elapsed = millis() - lastBootFrame;
    if (bootLineCount && elapsed < bootLineInterval) delay(bootLineInterval - elapsed);

    char* row = bootLines[bootLineCount % BOOT_ROWS];
    snprintf(row, sizeof(bootLines[0]), "%s", text);
    ++bootLineCount;
    drawBootConsole();
    lastBootFrame = millis();
    esp_task_wdt_reset();
}

static void sb_push(const char* text, bool showOnOLED = false) {
    const unsigned long now = millis();
    Serial.printf("[BOOT %lu.%03lu] %s\n", now / 1000, now % 1000, text);
    if (showOnOLED || (!bootSplashVisible && bootLineCount < BOOT_ROWS)) {
        pushBootLine(text);
    }
}

static void drawBootSplash(int logoCenterY, int logoSize, float percent) {
    constexpr int bitmapSize = 11;
    constexpr int barWidth = 78;
    constexpr int barX = (128 - barWidth) / 2;
    constexpr int barY = 43;
    const int logoX = (128 - logoSize) / 2;
    const int logoY = logoCenterY - logoSize / 2;

    display.clearBuffer();
    display.setDrawColor(1);
    for (int y = 0; y < bitmapSize; ++y) {
        const int y0 = y * logoSize / bitmapSize;
        const int y1 = (y + 1) * logoSize / bitmapSize;
        for (int x = 0; x < bitmapSize; ++x) {
            if (pgm_read_byte(&image_C3_bits[y * 2 + x / 8]) & (1u << (x % 8))) {
                const int x0 = x * logoSize / bitmapSize;
                const int x1 = (x + 1) * logoSize / bitmapSize;
                display.drawBox(logoX + x0, logoY + y0, x1 - x0, y1 - y0);
            }
        }
    }

    const int fill = barWidth * percent / 100.0f + 0.5f;
    if (fill > 0) display.drawLine(barX, barY, barX + fill - 1, barY);
    display.sendChangedBuffer();
    esp_task_wdt_reset();
}

static float bootEase(unsigned long started, unsigned long duration) {
    const float t = min(1.0f, (millis() - started) / static_cast<float>(duration));
    return t * t * (3.0f - 2.0f * t);
}

static void showBootProgress(uint8_t percent) {
    constexpr int largeLogoSize = 44;
    constexpr int smallLogoSize = 22;
    constexpr int logoTopY = 17;
    constexpr int logoCenterY = 32;
    constexpr unsigned long introMs = 550;
    constexpr unsigned long progressMs = 140;

    if (!bootSplashVisible) {
        esp_task_wdt_reset();
        delay(240);
        drawBootSplash(logoCenterY, largeLogoSize, 0);
        for (int i = 0; i < 3; ++i) {
            delay(1000);
            esp_task_wdt_reset();
        }

        const unsigned long started = millis();
        while (millis() - started < introMs) {
            const float eased = bootEase(started, introMs);
            const int logoY = logoCenterY - static_cast<int>((logoCenterY - logoTopY) * eased + 0.5f);
            const int logoSize = largeLogoSize -
                                 static_cast<int>((largeLogoSize - smallLogoSize) * eased + 0.5f);
            drawBootSplash(logoY, logoSize, 0);
            delay(16);
        }
        drawBootSplash(logoTopY, smallLogoSize, 0);
        bootSplashVisible = true;
    }

    // Checkpoints only advance once their work is complete.
    if (percent <= bootProgress) return;
    const unsigned long started = millis();
    while (millis() - started < progressMs) {
        const float value = bootProgress + (percent - bootProgress) * bootEase(started, progressMs);
        drawBootSplash(logoTopY, smallLogoSize, value);
        delay(16);
    }
    bootProgress = percent;
    drawBootSplash(logoTopY, smallLogoSize, bootProgress);
}

static void bootNote(const char* format, ...) {
    char message[112];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    sb_push(message);
}

static void beginBootConsole(const char* mode, uint8_t interval) {
    bootLineCount = 0;
    bootLineInterval = interval;
    bootSplashVisible = false;
    bootProgress = 0;
    bootNote("C3OS %s boot (%s)", OS_VERSION, mode);
    bootNote("cpu: %s rev %u", ESP.getChipModel(), (unsigned)ESP.getChipRevision());
    bootNote("cpu: %lu MHz", (unsigned long)ESP.getCpuFreqMHz());
    bootNote("ram: %lu bytes free", (unsigned long)ESP.getFreeHeap());
    bootNote("flash: %lu KiB", (unsigned long)(ESP.getFlashChipSize() / 1024));
    bootNote("reset: reason %d", (int)esp_reset_reason());
    sb_push("console: SSD1315 128x64");
}

static void registerBootService(const char* name, ServiceFunc fn, uint16_t stack) {
    bootNote("svc: register %s", name);
    registerService(name, fn, stack);
    bootNote("svc: %s stack=%u B", name, (unsigned)stack);
}

#define SB_BEGIN(label)                                       \
    do {                                                      \
        char _sb_pre[96];                                     \
        snprintf(_sb_pre, sizeof(_sb_pre), "> %s...", label); \
        sb_push(_sb_pre);                                     \
        esp_task_wdt_reset();                                 \
    } while (0);                                              \
    uint32_t _sb_t0 = millis();                               \
    const char* _sb_label = label;

#define SB_END(status)                                                   \
    do {                                                                 \
        char _sb_post[96];                                               \
        snprintf(_sb_post, sizeof(_sb_post), "< %s %lums %s", _sb_label, \
                 (unsigned long)(millis() - _sb_t0), status);            \
        sb_push(_sb_post);                                               \
        esp_task_wdt_reset();                                            \
    } while (0)

#define SB_NOTE(fmt, ...)                                              \
    do {                                                               \
        char _sb_note[96];                                             \
        snprintf(_sb_note, sizeof(_sb_note), "  " fmt, ##__VA_ARGS__); \
        sb_push(_sb_note);                                             \
    } while (0)
// End of Safe boot logging

void scanI2CBus();
void showSuccessScreen();
void showFinalErrorScreen();
bool eepromAvailable();


#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif

RTC_DATA_ATTR int boot_count = 0;

extern uint32_t SLEEP_TIMEOUT;
extern void enable_pm();
extern uint8_t getBatteryPercent();

uint16_t cpuFrequency = 160;
bool isFastBoot = false;

// EEPROM Recovery and Checking
void initEEPROM_Failed() {
    const unsigned long RECONNECT_TIMEOUT = 10000;
    const unsigned long RETRY_INTERVAL = 500;
    unsigned long startTime = millis();
    int retryCount = 0;

    for (int i = 0; i < 3; i++) {
        bootNote("i2c: EEPROM 0x50 check %d/3", i + 1);
        delay(300);

        if (eepromAvailable()) return;
    }

    scanI2CBus();

    while (millis() - startTime < RECONNECT_TIMEOUT) {
        retryCount++;

        const unsigned long elapsed = millis() - startTime;
        const unsigned long remaining =
            elapsed < RECONNECT_TIMEOUT ? RECONNECT_TIMEOUT - elapsed : 0;
        bootNote("i2c: EEPROM retry %d, %lu ms left", retryCount, remaining);

        if (eepromAvailable()) {
            showSuccessScreen();
            delay(800);
            return;
        }

        delay(RETRY_INTERVAL);
    }

    showFinalErrorScreen();
}

void showSuccessScreen() {
    sb_push("i2c: EEPROM 0x50 responding");
    delay(1400);
}

void showFinalErrorScreen() {
    sb_push("error: EEPROM 0x50 NACK", true);
    sb_push("i2c: check wiring and pull-ups", true);
    sb_push("input: OK to reboot", true);

    btnOK.attachClick([]() { esp_restart(); });
    while (true) {
        btnOK.tick();
        delay(50);
    }
}

bool eepromAvailable() {
    bool available = false;
    if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        Wire.beginTransmission(0x50);
        uint8_t err = Wire.endTransmission();
        available = (err == 0);
        xSemaphoreGive(i2cMutex);
    }
    return available;
}

void scanI2CBus() {
    sb_push("i2c: scan addresses 0x01-0x7e");

    byte foundCount = 0;
    for (byte addr = 1; addr < 127; addr++) {
        Wire.beginTransmission(addr);
        byte error = Wire.endTransmission();
        if (error == 0) {
            ++foundCount;
            bootNote("i2c: ACK at 0x%02X", (unsigned)addr);
        }
        delay(2);
    }
    bootNote("i2c: scan complete, %u found", (unsigned)foundCount);
    delay(800);
}

// Sleep
void enterSleep() {
    Prism::lightSleep(true);
    esp_task_wdt_delete(NULL);
    esp_task_wdt_reset();

    animateOLEDOff();
    esp_task_wdt_reset();

    isOnSleepMode = true;

    stopAllService();
    esp_task_wdt_reset();

    WiFi.mode(WIFI_OFF);

    gpio_deep_sleep_hold_dis();

    gpio_hold_en((gpio_num_t)BUTTON_OK);
    gpio_wakeup_enable((gpio_num_t)BUTTON_OK, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();

    esp_light_sleep_start();

    gpio_hold_dis((gpio_num_t)BUTTON_OK);

    esp_task_wdt_add(NULL);

    esp_task_wdt_reset();
    startService();
    esp_task_wdt_reset();

    isOnSleepMode = false;
    fadeInOLED();
    esp_task_wdt_reset();

    pendingLockscreen = true;
    Prism::lightSleep(false);
    WiFi.mode(WIFI_AP_STA);
    esp_task_wdt_reset();

    drawMenu();
}

// Boot
void log(String msg) {
    Serial.print("[");
    Serial.print("  " + String(millis()));
    Serial.print("] ");

    Serial.println(msg);
    Serial.flush();
}

void fast_boot() {
    pinMode(BUTTON_ACTION, INPUT_PULLUP);
    esp_log_level_set("*", ESP_LOG_INFO);

    fadeInOLED();
    beginBootConsole("fast", FAST_LOG_PAUSE_MS);
    sb_push("svc: init background manager");
    initBackgroundManager();

    esp_reset_reason_t cause = esp_reset_reason();
    if (cause == ESP_RST_BROWNOUT) {
        batteryDead();
    }

    AT24C256 eeprom(0x50);
    eeprom.begin();

    CrashLogger logger;
    logger.begin(eeprom);

    ResetType reset = logger.checkResetReason();

    if (reset == RESET_BROWNOUT) {
        logger.logEvent(RESET_BROWNOUT);

        sb_push("power: brownout recorded");
        sb_push("power: charge the device");
        delay(500);
    }

    sb_push("vfs: mount LittleFS");
    bool fsOk = LittleFS.begin(false);
    sb_push(fsOk ? "vfs: LittleFS mounted" : "vfs: LittleFS mount failed");
    if (fsOk) {
        bootNote("vfs: %u/%u KiB used", (unsigned)(LittleFS.usedBytes() / 1024),
                 (unsigned)(LittleFS.totalBytes() / 1024));
    }
    showBootProgress(25);

    // Load settings (and start BLE) before WiFiCheck spawns WIFI_AP_STA.
    sb_push("cfg: load persistent settings");
    setting.loadSettings();
    SLEEP_TIMEOUT = Settings::instance->effectiveSleepTimeout();
    cpuFrequency = Settings::instance->get().cpuFrequency;
    setCpuFrequencyMhz(cpuFrequency);
    bootNote("pm: CPU %u MHz", (unsigned)cpuFrequency);
    bootNote("pm: sleep after %lu ms", (unsigned long)SLEEP_TIMEOUT);
    showBootProgress(50);

    registerBootService("WiFiCheck", BA_WiFi, 4096);
    registerBootService("WiFiMonitor", WiFiMonitorService, 4096);
    registerBootService("Timer", BA_TIMERTICK, 2048);
    registerBootService("EME_RESTART", BA_EME_RESTART_COMBINATION, 2048);

    sb_push("uart: init ESP8266 link");
    if (esp8266TaskHandle != NULL) vTaskSuspend(esp8266TaskHandle);
    setupESP8266Communication();
    sendCommand("32:start");
    if (esp8266TaskHandle != NULL) vTaskResume(esp8266TaskHandle);
    sb_push("uart: start command sent");
    showBootProgress(75);

    if (!LittleFS.exists("/settings.bin")) {
        sb_push("cfg: /settings.bin missing");
        sb_push("cfg: run automatic repair");
        Settings::instance->loadSettings();
        sb_push(LittleFS.exists("/settings.bin") ? "cfg: settings file present"
                                                 : "cfg: automatic repair failed", true);
        sb_push("input: OK to continue", true);
        while (true) {
            if (digitalRead(BUTTON_OK) == LOW) break;
            esp_task_wdt_reset();
            delay(50);
        }
    }

    if (fsOk) {
        Troops::registerMonitor();
        startServiceByName("Troops");
    }
    sb_push("init: fast boot complete");
    boot_count = 0;
    showBootProgress(100);
    delay(180);

    if (sysConfig.use_login) {
        pendingLockscreen = true;
    } else {
        drawMenu();
    }
}

void safe_boot();
static bool gPowerSaveForced = false;

void full_boot() {
    pinMode(BUTTON_ACTION, INPUT_PULLUP);
    esp_log_level_set("*", ESP_LOG_INFO);

    boot_count++;
    if (boot_count > 3) {
        boot_count = 0;
        panic(PANIC_IPC_DROP, "RECOVERY MODE ACTIVE");
        runBIOS();
        return;
    }

    // Check for brownout or low battery
    {
        esp_reset_reason_t rst_reason = esp_reset_reason();
        if (rst_reason == ESP_RST_BROWNOUT || getBatteryPercent() < 15) {
            sb_push(rst_reason == ESP_RST_BROWNOUT ? "power: brownout detected"
                                                   : "power: low battery", true);
            sb_push("power: enable power save?", true);
            sb_push("input: OK enable / ACT skip", true);

            unsigned long waitStart = millis();
            bool enablePowerSave = false;
            while (millis() - waitStart < 10000) {
                esp_task_wdt_reset();
                if (digitalRead(BUTTON_OK) == LOW) {
                    enablePowerSave = true;
                    break;
                }
                if (digitalRead(BUTTON_ACTION) == LOW) {
                    break;
                }
                delay(50);
            }
            if (enablePowerSave) {
                setCpuFrequencyMhz(80);
                gPower.setProfile(PowerManager::PowerSave);
                gPowerSaveForced = true;
                sb_push("pm: power save enabled", true);
            }
        }
    }

    const bool biosRequested = digitalRead(BUTTON_ACTION) == LOW;
    display.setContrast(255);
    // Keep the original startup pace until the second ACTION check.
    beginBootConsole("normal", 30);
    if (biosRequested || digitalRead(BUTTON_ACTION) == LOW) {
        sb_push("input: ACTION requests BIOS");
        runBIOS();
        return;
    }

    sb_push("boot: hardware discovery");
    bootNote("i2c: SDA GPIO %d, SCL GPIO %d", SDA_PIN, SCL_PIN);
    sb_push("i2c: probe EEPROM at 0x50");
    Wire.beginTransmission(0x50);
    if (Wire.endTransmission() == 0) {
        sb_push("i2c: found device at 0x50 (EEPROM)");
        sb_push("eeprom: AT24C256 identified");
        sb_push("eeprom: AT24C256 32KB detected");
    } else {
        sb_push("i2c: no eeprom found at 0x50");
    }

    if (RP2040Link::detect()) {
        sb_push("rp2040: coprocessor detected");
    } else {
        sb_push("rp2040: not detected");
    }

    sb_push("input: OneButton handler");
    bootNote("input: UP=%d DOWN=%d", BUTTON_UP, BUTTON_DOWN);
    bootNote("input: OK=%d ACTION=%d", BUTTON_OK, BUTTON_ACTION);
    showBootProgress(20);
    sb_push("Mounting LittleFS...");
    if (LittleFS.begin(false)) {
        sb_push("vfs: mounted LittleFS on /");
        bootNote("vfs: total %u KiB", (unsigned)(LittleFS.totalBytes() / 1024));
        bootNote("vfs: used %u KiB", (unsigned)(LittleFS.usedBytes() / 1024));
    } else {
        sb_push("vfs: mount failed!");
    }

    sb_push("Loading configuration...");
    loadConfig();
    sb_push("cfg: system configuration read");
    bootNote("cfg: login %s", sysConfig.use_login ? "on" : "off");
    bootNote("cfg: services %s", sysConfig.init_service ? "on" : "off");
    bootNote("cfg: coprocessor init %s", sysConfig.no_init ? "off" : "on");
    showBootProgress(38);

    sb_push("Initializing background manager...");
    initBackgroundManager();
    sb_push("svc: background manager initialized");

    sb_push("PowerManager: starting...");
    enable_pm();
    gPower.begin(PowerManager::Balanced);
    sb_push("pm: balanced profile active");

    // Load settings (and start BLE) before WiFiCheck spawns WIFI_AP_STA.
    sb_push("Applying system settings...");
    setting.loadSettings();
    esp_task_wdt_reset();  // Reset watchdog after loading settings
    SLEEP_TIMEOUT = Settings::instance->effectiveSleepTimeout();
    cpuFrequency = Settings::instance->get().cpuFrequency;
    setCpuFrequencyMhz(cpuFrequency);
    esp_task_wdt_reset();  // Reset watchdog after setting CPU frequency
    showBootProgress(54);

    if (sysConfig.init_service) {
        sb_push("svc: registering kernel tasks...");
        registerBootService("CPUTemp", BA_CPUTemp, 2048);
        registerBootService("WiFiCheck", BA_WiFi, 4096);
        registerBootService("WiFiMonitor", WiFiMonitorService, 4096);
        registerBootService("Timer", BA_TIMERTICK, 2048);
        registerBootService("Pocket Detection", BA_POCKET_DETECTION, 2048);
        registerBootService("ESP8266 Check", BA_ESP8266_CHECK, 2048);
        sb_push("svc: service registration complete");
    }

    bootNote("pm: CPU %u MHz", (unsigned)cpuFrequency);
    bootNote("pm: sleep after %lu ms", (unsigned long)SLEEP_TIMEOUT);
    sb_push("uart: ESP8266 startup");
    if (!sysConfig.no_init) {
        setupESP8266Communication();
        esp_task_wdt_reset();  // Reset watchdog after ESP8266 setup
        sendCommand("32:start");
        esp_task_wdt_reset();  // Reset watchdog after sending command
        sb_push("uart: start command sent");
    } else {
        sb_push("uart: ESP8266 init skipped");
    }
    showBootProgress(72);

    bool initOK = false;
    if (LittleFS.exists("/init.lua")) {
        sb_push("init: run /init.lua");
        initOK = runLuaScriptArgs("/init.lua", "", [](uint8_t percent) {
            showBootProgress(72 + percent * 18 / 100);
        });
        esp_task_wdt_reset();
    } else {
        sb_push("init: /init.lua missing");
    }
    if (!initOK) C3Update::finishTrial(false);
    if (sysConfig.init_service) Troops::registerMonitor();
    sb_push("svc: start registered services");
    startService();
    esp_task_wdt_reset();  // Reset watchdog after starting services

    bootNote("init: free heap %lu B", (unsigned long)ESP.getFreeHeap());
    sb_push("init: C3OS boot complete");
    sb_push(sysConfig.use_login ? "init: open lock screen" : "init: open desktop");
    showBootProgress(100);
    delay(180);
    esp_task_wdt_reset();

    boot_count = 0;
    if (sysConfig.use_login) {
        pendingLockscreen = true;
    } else {
        drawMenu();
    }
    C3Update::finishTrial(initOK);
}

void safe_boot() {
    Prism::safeBoot();
    pinMode(BUTTON_ACTION, INPUT_PULLUP);
    esp_log_level_set("*", ESP_LOG_ERROR);
    beginBootConsole("safe", 30);

    // ── Display init
    {
        SB_BEGIN("Display");
        fadeInOLED();
        SB_END("OK");
    }

    // ── Chip info
    {
        SB_BEGIN("Chip info");
        uint8_t rev = ESP.getChipRevision();
        uint32_t freq = ESP.getCpuFreqMHz();
        uint32_t flash = ESP.getFlashChipSize() / 1024;
        SB_END("OK");
        SB_NOTE("Rev=%d Freq=%luMHz", rev, (unsigned long)freq);
        SB_NOTE("Flash=%luKB", (unsigned long)flash);
        SB_NOTE("Free=%luB", (unsigned long)ESP.getFreeHeap());
    }

    // ── Wake / BIOS check
    {
        SB_BEGIN("Wake source");
        esp_reset_reason_t reason = esp_reset_reason();
        SB_END("OK");
        SB_NOTE("Reset cause=%d", (int)reason);

        if (digitalRead(BUTTON_ACTION) == LOW) {
            sb_push("! ACTION held — BIOS", true);
            delay(200);
            runBIOS();
            return;
        }
    }
    showBootProgress(15);

    // ── Memory fence (RISC-V safety)
    {
        SB_BEGIN("Memory fence");
        asm volatile("fence");
        asm volatile("fence iorw, iorw");
        SB_END("OK");
    }

    // ── NOPs (pipeline flush)
    {
        SB_BEGIN("Pipeline flush");
        for (int i = 0; i < 1000; i++) asm volatile("nop");
        SB_END("OK");
    }

    // ── CSR snapshot
    {
        SB_BEGIN("CSR init");
        asm volatile("csrr t0, mepc \n csrw mscratch, t0 \n");
        SB_END("OK");
    }

    // ── WiFi off
    {
        SB_BEGIN("WiFi stack");
        WiFi.mode(WIFI_OFF);
        PhoneLink::shutdown();
        SB_END("OFF");
        SB_NOTE("BT stopped");
    }

    // ── LittleFS
    {
        SB_BEGIN("LittleFS");
        bool ok = LittleFS.begin(false);
        SB_END(ok ? "OK" : "FAIL");
        if (ok) {
            SB_NOTE("Total=%zuKB Used=%zuKB", LittleFS.totalBytes() / 1024,
                    LittleFS.usedBytes() / 1024);
            loadConfig();
        } else {
            sb_push("! FS mount failed");
        }
    }
    showBootProgress(40);

    // ── Settings
    {
        SB_BEGIN("Settings");
        setting.loadSettings();
        SLEEP_TIMEOUT = Settings::instance->effectiveSleepTimeout();
        uint16_t cpuMhz = Settings::instance->get().cpuFrequency;
        SB_END("OK");
        SB_NOTE("Sleep=%lus CPU=%dMHz", (unsigned long)(SLEEP_TIMEOUT / 1000), cpuMhz);
    }

    // ── CPU frequency
    {
        uint16_t cpuMhz = gPowerSaveForced ? 80 : Settings::instance->get().cpuFrequency;
        if (cpuMhz < 80 || cpuMhz > 160) cpuMhz = 80;
        SB_BEGIN("CPU freq");
        setCpuFrequencyMhz(cpuMhz);
        SB_END("OK");
        SB_NOTE("Set to %dMHz", cpuMhz);
    }

    // ── Power manager
    {
        SB_BEGIN("PowerManager");
        enable_pm();
        PowerManager::Profile pmProfile =
            gPowerSaveForced ? PowerManager::PowerSave
                             : (Settings::instance->get().gameMode ? PowerManager::Performance
                                                                   : PowerManager::Balanced);
        gPower.begin(pmProfile);
        gPower.setAutoSleepTimeout(Settings::instance->get().sleepTimeout);
        gPower.setPreSleepCallback([]() { stopAllService(); });
        gPower.setPostWakeCallback([]() { startService(); });
        gPower.setDisplayPowerCallback([](bool on) {
            if (on)
                fadeInOLED();
            else
                fadeOutOLED();
        });
        gPower.setDisplayDimCallback([](bool dim) {
            if (dim)
                display.setContrast(20);
            else
                display.setContrast(Settings::instance->get().oledContrast);
        });
        SB_END("OK");
        SB_NOTE("Mode=%s Sleep=%lums",
                pmProfile == PowerManager::Performance ? "Performance"
                : pmProfile == PowerManager::PowerSave ? "PowerSave"
                                                       : "Balanced",
                (unsigned long)gPower.getAutoSleepTimeout());
    }
    showBootProgress(65);

    // ── Background services
    {
        SB_BEGIN("Svc HeapAllocator");
        registerService("Heap Allocator", BA_HEAP_ALLOCATOR, 1024);
        SB_END("OK");
    }
    {
        SB_BEGIN("Svc EME_RESTART");
        registerService("EME_RESTART", BA_EME_RESTART_COMBINATION, 2048);
        SB_END("OK");
    }

    // ── ESP8266 coprocessor
    {
        SB_BEGIN("ESP8266 UART");
        setupESP8266Communication();
        SB_END("OK");
    }
    {
        SB_BEGIN("ESP8266 start cmd");
        sendCommand("32:start");
        SB_END("sent");
    }

    // ── RP2040 coprocessor
    {
        SB_BEGIN("RP2040 UART");
        bool found = RP2040Link::detect();
        SB_END(found ? "OK" : "N/A");
        if (found) SB_NOTE("Found on UART");
    }
    showBootProgress(85);

    // ── Start all services
    {
        SB_BEGIN("startService");
        startService();
        SB_END("OK");
    }

    // ── Final heap report
    SB_NOTE("Heap free=%luB", (unsigned long)ESP.getFreeHeap());
    sb_push("-- safe boot done --");

    showBootProgress(100);
    delay(200);

    if (sysConfig.use_login) {
        pendingLockscreen = true;
    } else {
        drawMenu();
    }
}

void boot() {
    C3EC::stage(EC::Stage::Filesystem);
    if (LittleFS.begin(false)) {
        isFastBoot = Settings::instance->get().fastboot;
    }

    C3EC::stage(EC::Stage::Services);
    if (boot_mode == BOOT_NORMAL && C3Update::trialPending()) isFastBoot = false;
    if (isFastBoot && boot_mode != BOOT_SAFE) {
        fast_boot();
        return;
    } else {
        if (boot_mode == BOOT_SAFE) {
            boot_mode = BOOT_NORMAL;
            safe_boot();
        } else if (boot_mode == BOOT_NORMAL) {
            full_boot();
        }
    }
}
