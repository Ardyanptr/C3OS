#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "nvram/Layout.h"

extern SemaphoreHandle_t i2cMutex;
class AT24C256 {
    uint8_t addr;
    struct Bus {
        bool held = i2cMutex && xSemaphoreTake(i2cMutex,pdMS_TO_TICKS(250)) == pdTRUE;
        ~Bus() { if (held) xSemaphoreGive(i2cMutex); }
    };
public:
    explicit AT24C256(uint8_t address=0x50) : addr(address) {}
    void begin() {} // setup owns Wire and its configured pins.
    bool writeBlock(uint16_t at, const uint8_t* src, uint16_t len) {
        if (!src || !len || uint32_t(at)+len>NVRAM::Capacity) return false;
        Bus bus;
        if (!bus.held) return false;
        while (len) {
            uint16_t chunk=NVRAM::pageChunk(at,len);
            Wire.beginTransmission(addr);
            Wire.write(uint8_t(at>>8));
            Wire.write(uint8_t(at));
            size_t sent=Wire.write(src,chunk);
            if (Wire.endTransmission()!=0 || sent!=chunk) return false;
            delay(6);
            at+=chunk;
            src+=chunk;
            len-=chunk;
        }
        return true;
    }
    bool readBlock(uint16_t at, uint8_t* dst, uint16_t len) {
        if (!dst || !len || uint32_t(at)+len>NVRAM::Capacity) return false;
        Bus bus;
        if (!bus.held) return false;
        while (len) {
            uint8_t chunk=len>64?64:len;
            Wire.beginTransmission(addr);
            Wire.write(uint8_t(at>>8));
            Wire.write(uint8_t(at));
            if (Wire.endTransmission()!=0 || Wire.requestFrom(addr,chunk)!=chunk) return false;
            for (unsigned i=0;i<chunk;++i) {
                int value=Wire.read();
                if (value<0) return false;
                *dst++=value;
            }
            len-=chunk;
            at+=chunk;
        }
        return true;
    }
};
