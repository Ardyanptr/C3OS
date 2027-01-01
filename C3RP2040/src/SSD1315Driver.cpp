#include "SSD1315Driver.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include <cstring>

namespace GPU {

bool SSD1315Driver::begin(i2c_inst_t* i2c_inst, uint8_t addr, uint sda, uint scl, uint32_t hz) {
    this->i2c = i2c_inst;
    this->addr = addr;

    // Initialize I2C
    i2c_init(i2c, hz);
    gpio_set_function(sda, GPIO_FUNC_I2C);
    gpio_set_function(scl, GPIO_FUNC_I2C);
    gpio_pull_up(sda);
    gpio_pull_up(scl);

    // Wait for OLED to power up
    sleep_ms(50);

    // Mark initialized before initDisplay() sends SSD1315 setup commands.
    initialized = true;
    if (!initDisplay()) {
        initialized = false;
        return false;
    }

    lastErr = 0;
    return true;
}

bool SSD1315Driver::initDisplay() {
    // SSD1315 initialization sequence (same as U8g2 for SSD1315)
    static const uint8_t initSeq[] = {
        0xAE,           // Display off
        0xD5, 0x80,     // Set display clock divide ratio/oscillator frequency
        0xA8, 0x3F,     // Set multiplex ratio (64 - 1)
        0xD3, 0x00,     // Set display offset
        0x40,           // Set display start line (0)
        0x8D, 0x14,     // Charge pump setting
        0x20, 0x00,     // Memory addressing mode: horizontal
        0xA1,           // Segment remap (column 127 mapped to SEG0)
        0xC8,           // COM output scan direction: remapped
        0xDA, 0x12,     // Set COM pins hardware configuration
        0x81, 0xCF,     // Set contrast control (207)
        0xD9, 0xF1,     // Set pre-charge period
        0xDB, 0x40,     // Set VCOMH deselect level
        0xA4,           // Entire display ON (resume)
        0xA6,           // Normal display (not inverted)
        0xAF            // Display ON
    };

    for (size_t i = 0; i < sizeof(initSeq); ) {
        uint8_t cmd = initSeq[i++];
        uint8_t args[2] = {0, 0};
        size_t argCount = 0;

        // Commands with arguments
        if (cmd == 0xD5 || cmd == 0xA8 || cmd == 0xD3 || cmd == 0x8D ||
            cmd == 0x20 || cmd == 0xDA || cmd == 0x81 || cmd == 0xD9 || cmd == 0xDB) {
            argCount = 1;
            args[0] = initSeq[i++];
        }

        uint8_t buf[2] = {cmd, args[0]};
        size_t len = 1 + argCount;
        if (!sendCommand(buf, len)) {
            return false;
        }
    }

    return true;
}

bool SSD1315Driver::sendCommand(const uint8_t* cmd, size_t len) {
    if (!initialized) return false;

    // Co control byte = 0x00 (command), D/C = 0
    uint8_t buf[16];
    buf[0] = 0x00;
    std::memcpy(buf + 1, cmd, len);

    int result = i2c_write_blocking(i2c, addr, buf, len + 1, false);
    if (result != (int)len + 1) {
        lastErr = result;
        return false;
    }
    return true;
}

bool SSD1315Driver::sendData(const uint8_t* data, size_t len) {
    if (!initialized) return false;

    // Co control byte = 0x40 (data), D/C = 1
    // We'll send in chunks with control byte
    static uint8_t buf[130]; // 1 control byte + 128 data bytes max
    size_t offset = 0;

    while (offset < len) {
        size_t chunk = len - offset;
        if (chunk > 128) chunk = 128;

        buf[0] = 0x40;
        std::memcpy(buf + 1, data + offset, chunk);

        int result = i2c_write_blocking(i2c, addr, buf, chunk + 1, false);
        if (result != (int)chunk + 1) {
            lastErr = result;
            return false;
        }
        offset += chunk;
    }
    return true;
}

bool SSD1315Driver::sendFrame(const uint8_t* frame) {
    if (!initialized) return false;

    // Set column address range (0-127)
    uint8_t colCmd[] = {0x21, 0x00, 0x7F};
    if (!sendCommand(colCmd, 3)) return false;

    // Set page address range (0-7)
    uint8_t pageCmd[] = {0x22, 0x00, 0x07};
    if (!sendCommand(pageCmd, 3)) return false;

    // Send all 1024 bytes of frame data
    return sendData(frame, GPU::FRAME_SIZE);
}

bool SSD1315Driver::sendDirtyPages(const uint8_t* frame, uint8_t dirtyPages) {
    if (!initialized || dirtyPages == 0) return true;

    for (int page = 0; page < 8; ++page) {
        if (!(dirtyPages & (1 << page))) continue;

        // Set page address
        uint8_t pageAddr[] = {static_cast<uint8_t>(0xB0 + page), 0x00, 0x10}; // Set page, lower col, upper col
        if (!sendCommand(pageAddr, 3)) return false;

        // Send 128 bytes for this page
        const uint8_t* pageData = frame + page * 128;
        if (!sendData(pageData, 128)) return false;
    }
    return true;
}

bool SSD1315Driver::setContrast(uint8_t contrast) {
    uint8_t cmd[] = {0x81, contrast};
    return sendCommand(cmd, 2);
}

bool SSD1315Driver::setDisplayOn(bool on) {
    uint8_t cmd = on ? 0xAF : 0xAE;
    return sendCommand(&cmd, 1);
}

} // namespace GPU