// Crash / watchdog hook

extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void) {
    // A task handle is invalid after reboot. Only retain scalar data.
    if (crash_magic != CRASH_MAGIC_HANDLED) {
        crash_time = millis();
        crash_magic = CRASH_MAGIC_PENDING;
    }
}

// System helpers

// Only apps that can return cleanly from this exact point may opt into LMK.
static bool checkAppHeartbeat(void (*bindButtons)()) {
    appLastBeat = millis();
    Process* proc = ProcessManager::instance().currentProcess();
    if (!proc) return false;
    if (bindButtons && proc->state == PROC_STOPPING) return true;

    // Sample our own stack. The task manager might draw after this task has exited.
    if (appLastBeat - proc->lastHeartbeat >= 1000 || proc->state == PROC_BACKGROUND) {
        proc->stackFree = uxTaskGetStackHighWaterMark(NULL);
        proc->lastHeartbeat = appLastBeat;
    }

    ProcessState expected = PROC_BACKGROUND;
    const ProcessState paused = bindButtons ? PROC_PARKED : PROC_WAITING;
    if (proc->state.compare_exchange_strong(expected, paused)) {
        // A notification sent just before we block still wakes us up.
        do {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } while (proc->state == paused);
        if (proc->state == PROC_STOPPING) return true;
        // The launcher borrowed the buttons while we were away.
        if (bindButtons) bindButtons();
        esp_task_wdt_reset();
    }
    appLastBeat = millis();
    return false;
}

void appHeartBeat() { checkAppHeartbeat(nullptr); }

bool appShouldClose(void (*bindButtons)()) { return checkAppHeartbeat(bindButtons); }

void enable_pm() {
    esp_pm_config_esp32c3_t pm = {
        .max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = true};

    esp_pm_configure(&pm);
}

// Reserved helpers
// Nothing in the codebase references these yet. They are kept here so the
// intended behaviour (heartbeat ISR, ESP8266 sync, ... ) is not lost - they
// are safe to delete once confirmed unused.

void IRAM_ATTR watchdog_isr() {
    uint32_t now = millis();
    uint32_t elapsed = now - last_heartbeat;

    if (elapsed > HEARTBEAT_TIMEOUT_MS && last_heartbeat != 0) {
        crash_magic = CRASH_MAGIC_PENDING;
        crash_time = now;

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
