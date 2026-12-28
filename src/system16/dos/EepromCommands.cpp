#include "system16/security/tpm/C3TPM.h"
#include "Commands.h"

#include <esp_task_wdt.h>
#include "config/var_declare.h"
#include "component/hardware/eeprom.h"

namespace C3DOS {

// "read EEPROM <address> <length>" - hex dump of a raw EEPROM range.
void dosCommandEepromRead(const String& inputBuffer) {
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

    uint32_t addr = strtoul(addrStr.c_str(), NULL, 0);
    uint16_t len = (uint16_t)strtoul(lenStr.c_str(), NULL, 0);

    if (len == 0) {
        Serial.println("Error: length must be > 0");
        return;
    }

    if (addr >= EEPROM_SIZE) {
        Serial.println("Invalid EEPROM address");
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
void dosCommandEepromWrite(const String& inputBuffer) {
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

    uint32_t addr = strtoul(addrStr.c_str(), NULL, 0);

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
    if (addr >= EEPROM_SIZE || addr + dataLen > EEPROM_SIZE) {
        Serial.println("Error: data exceeds EEPROM bounds");
        return;
    }

    if (NVRAM::scratchWrite(addr, data, dataLen)) {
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
void dosCommandEepromInfo() {
    uint16_t totalBlocks = EEPROM_SIZE / BLOCK_SIZE;
    uint16_t usedBlocks = 0;
    for (uint16_t b = 0; b < totalBlocks; b++) {
        uint8_t marker;
        if (!eep.readBlock(b * BLOCK_SIZE, &marker, 1)) {
            Serial.println("EEPROM unavailable");
            return;
        }
        if (marker != 0xFF) usedBlocks++;
    }

    Serial.printf("C3TPM: %s, device ID %s\n", C3TPM::isProvisioned() ? "Ready" : "Inactive",
                  C3TPM::deviceId());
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

void dosCommandEepromSave() {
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

void dosCommandEepromLoad() {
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

void dosCommandEepromFlash() {
    Serial.println(NVRAM::scratchErase() ? "Scratch partition erased" : "Scratch unavailable");
}

}  // namespace C3DOS
