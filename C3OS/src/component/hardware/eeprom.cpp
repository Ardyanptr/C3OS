#include "system16/security/tpm/C3TPM.h"
#include <Arduino.h>
#include "eeprom.h"
#include "esp_task_wdt.h"

uint8_t crc8(uint8_t* data, uint8_t len) {
    uint8_t crc = 0;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x07;
            else
                crc <<= 1;
        }
    }

    return crc;
}

bool writeBlockSafe(uint8_t* data, uint8_t len) {
    return NVRAM::saveSettings(data, len);
}

bool readLastValidBlock(uint8_t* data, uint8_t len) {
    return NVRAM::loadSettings(data, len);
}
