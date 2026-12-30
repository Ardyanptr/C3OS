// Click to shut down, double-click to restart, or hold to go back.
void showActionGUI() {
    // The power window borrows the buttons. Drop the old actions before assigning new ones.
    isActionActive = true;
    detachCallback();

    btnAction.attachClick(shutdown_now);
    btnAction.setClickTicks(400);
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

    // The main loop is waiting for this function to return. Keep checking buttons here
    // or the Back action will never fire.
    while (isActionActive) {
        btnAction.tick(!digitalRead(BUTTON_ACTION) || deskPressed(BUTTON_ACTION));
        btnOK.tick(!digitalRead(BUTTON_OK) || deskPressed(BUTTON_OK));

        esp_task_wdt_reset();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

// Click to enter DFU mode or double-click to lock the screen.
void showShortcutGUI() {
    detachCallback();

    isGUIActive = true;
    static bool tasks;
    tasks = false;
    btnUp.attachClick([]() {
        tasks = true;
        isGUIActive = false;
    });

    btnOK.attachClick([]() {
        isGUIActive = false;

        // Ask the Pico to enter firmware update mode, then show the instructions on this screen.
        RP2040Link::sendCommand(RP2040::System::DFU);

        display.clearBuffer();
        DesktopUI::window(display, 7, 10, 114, 44, "DFU Mode");
        display.setFont(u8g2_font_5x7_tr);
        display.drawStr(14, 34, "Upload firmware");
        display.drawStr(14, 44, "to proceed.");
        display.setFontMode(0);
        display.sendBuffer();

        // Why the fuck is this loop endless? The update screen stays up until a reset.
        // Keep feeding the watchdog while we wait.
        while (true) {
            esp_task_wdt_reset();
            btnOK.tick(!digitalRead(BUTTON_OK) || deskPressed(BUTTON_OK));
            btnAction.tick(!digitalRead(BUTTON_ACTION) || deskPressed(BUTTON_ACTION));

            vTaskDelay(5);
            yield();
        }
    });

    btnOK.setClickTicks(400);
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
    display.drawStr(12, 43, "OK x2  Lockscreen");
    display.drawStr(12, 55, "UP     Tasks");
    display.setFontMode(0);
    display.sendBuffer();

    while (isGUIActive) {
        btnUp.tick(!digitalRead(BUTTON_UP) || deskPressed(BUTTON_UP));
        btnOK.tick(!digitalRead(BUTTON_OK) || deskPressed(BUTTON_OK));
        btnAction.tick(!digitalRead(BUTTON_ACTION) || deskPressed(BUTTON_ACTION));

        esp_task_wdt_reset();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
    if (tasks) {
        detachCallback();
        showTaskManager();
        lastActive = millis();
    }
}


// Reset the sleep timer. Someone's still here.
static void notifyUserActivity() {
    powerNotifyActivity();
    lastActive = millis();
    gPower.notifyActivity();
}

// Moving up from the first row wraps around to the last.
static void moveMenuSelection(bool moveUp) {
    // With three rows, moving up from 0 gives (0 - 1 + 3) % 3 = 2.
    // Adding the row count first keeps the remainder from going negative.
    if (moveUp) {
        menuIndex = (menuIndex - 1 + menuCount) % menuCount;
    } else {
        // Going down from row 2 gives 3 % 3 = 0. Back to the top.
        menuIndex = (menuIndex + 1) % menuCount;
    }

    updateScroll();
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
        // Run the app selected at click time. The selection can change after setup.
        runApp(menuIndex);
    });

    btnAction.attachClick([]() {
        notifyUserActivity();

        // Wait for release so the same press doesn't trigger the overlay too.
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
