#pragma once
#include <stdint.h>
#include "hardware/i2c.h"
#include "pico/time.h"
#include "DisplayConfig.h"

namespace GPU {

class SSD1315Driver {
public:
    // OLED I2C address (0x3C or 0x3D)
    static constexpr uint8_t DEFAULT_ADDR = 0x3C;

    // Initialize the driver
    // i2c_inst: i2c0 or i2c1
    // addr: OLED I2C address
    // sda, scl: GPIO pins
    // hz: I2C clock frequency (max 400kHz for SSD1315)
    bool begin(i2c_inst_t* i2c_inst = i2c1, uint8_t addr = DEFAULT_ADDR,
               uint sda = 18, uint scl = 19, uint32_t hz = 400000);

    // Send full framebuffer (1024 bytes) to OLED
    // Returns true on success
    bool sendFrame(const uint8_t* frame);

    // Send only dirty pages (optimization)
    // dirtyPages: bitmask of pages to send (bit 0 = page 0, etc.)
    // Returns true on success
    bool sendDirtyPages(const uint8_t* frame, uint8_t dirtyPages);

    // Set display contrast (0-255)
    bool setContrast(uint8_t contrast);

    // Turn display on/off
    bool setDisplayOn(bool on);

    // Check if driver is initialized
    bool isReady() const { return initialized; }

    // Get last error code
    int lastError() const { return lastErr; }

private:
    // Send command byte(s)
    bool sendCommand(const uint8_t* cmd, size_t len);

    // Send data bytes
    bool sendData(const uint8_t* data, size_t len);

    // Initialize SSD1315 registers
    bool initDisplay();

    i2c_inst_t* i2c = nullptr;
    uint8_t addr = DEFAULT_ADDR;
    bool initialized = false;
    int lastErr = 0;

    // Timing constraints from original code
    static constexpr uint32_t DEADLINE_US = 4700;  // Max time for I2C transaction
    static constexpr uint32_t PAGE_BUDGET_US = 900; // Budget per page flush
};

} // namespace GPU