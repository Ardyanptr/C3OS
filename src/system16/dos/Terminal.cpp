#include "Terminal.h"

#include <LittleFS.h>
#include <Wire.h>
#include <esp_task_wdt.h>

#include "Commands.h"
#include "component/C3EC.h"
#include "UI/desktop.h"
#include "config/config.h"
#include "system16/lua_l/dos_plugins.h"

namespace C3DOS {

// DOS built-in commands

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
    Serial.println("vm load /file.bin | vm start | vm stop | vm status");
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
    Serial.println("  WRITE EEPROM - Scratch only (0x7400-0x7FFF)");
    Serial.println("  FLASH EEPROM - Erase scratch partition only");
    Serial.println("  I2CSCAN      - Scan the working I2C slave");
    Serial.println("  PLUGINS      - List installed Lua plugins");
    Serial.println("  EXIT         - Return to Main OS Menu");
    Serial.println("\nLua plugins:");
    DOSPlugins::list();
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

// Command dispatch + shell loop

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
    } else if (inputBuffer.startsWith("vm ")) {
        VM::Status status{};
        VM::Error error;
        if (inputBuffer.startsWith("vm load ")) {
            error = C3EC::vmLoad(inputBuffer.c_str() + 8, status);
        } else {
            EC::Request request{};
            if (inputBuffer == "vm start") request.op = VM::VM_START;
            else if (inputBuffer == "vm stop") request.op = VM::VM_STOP;
            else if (inputBuffer == "vm status") request.op = VM::VM_STATUS;
            else {
                Serial.println("vm load /file.bin | vm start | vm stop | vm status");
                return false;
            }
            error = C3EC::vmCommand(request, status);
        }
        if (error != VM::Error::Ok) Serial.printf("VM error=%s\n", VM::name(error));
        else Serial.printf("VM %s pc=%lu instructions=%lu fault=%s\n", VM::name(status.phase),
                           (unsigned long)status.pc, (unsigned long)status.instructions,
                           VM::name(status.fault));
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

}  // namespace C3DOS

// The C3-DOS environment selected from the bootloader menu (BL_BOOT_RCPM).
// Runs until the user types "exit".

void runC3DOS() {
    Serial.println("\n\nStarting C3-DOS...");
    delay(500);

    display.clearBuffer();
    DesktopUI::titleBar(display, 0, 0, 128, "C3-DOS Version 1.0");
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(4, 23, "Copyright (C) 2026");
    display.drawStr(4, 33, "LittleFS Mount: OK");
    display.drawStr(4, 43, "RAM Available: OK");
    display.drawStr(0, 58, ">");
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

                if (inputBuffer.length() > 0 && C3DOS::dosExecute(inputBuffer)) {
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
