#pragma once
#include <Arduino.h>
#include <Wire.h>

#ifndef EEPROM_ADDR
#define EEPROM_ADDR 0x50
#endif
#ifndef EEPROM_SIZE
#define EEPROM_SIZE 32768
#endif
#ifndef PAGE_SIZE
#define PAGE_SIZE 32
#endif
#ifndef BLOCK_SIZE
#define BLOCK_SIZE 64
#endif
bool readLastValidBlock(uint8_t* data, uint8_t len);
bool writeBlockSafe(uint8_t* data, uint8_t len);
