#pragma once
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include "DisplayConfig.h"

namespace GPU {

class Framebuffer {
public:
    Framebuffer() {
        clear(buffer[0]);
        clear(buffer[1]);
        frontIdx = 0;
        backIdx = 1;
        dirtyPages = 0;
    }

    // Get pointer to back buffer for drawing
    uint8_t* backBuffer() { return buffer[backIdx]; }

    // Get pointer to front buffer for reading (display output)
    const uint8_t* frontBuffer() const { return buffer[frontIdx]; }

    // Swap buffer indices atomically (caller provides ISR/core synchronization)
    void swap() {
        uint8_t tmp = frontIdx;
        frontIdx = backIdx;
        backIdx = tmp;
    }

    // Commit only dirty pages from back buffer to front buffer so both buffers
    // remain coherent for subsequent partial-span updates.
    // Returns the bitmask of pages committed.
    uint8_t commitDirty(bool invertDirty = false) {
        uint8_t committed = dirtyPages;
        if (!committed) return 0;
        uint8_t* back = buffer[backIdx];
        uint8_t* front = buffer[frontIdx];
        for (int page = 0; page < PAGES; ++page) {
            if (!(committed & (1u << page))) continue;
            const int base = page * BYTES_PER_PAGE;
            if (invertDirty) {
                for (int x = 0; x < BYTES_PER_PAGE; ++x) {
                    const uint8_t v = static_cast<uint8_t>(~back[base + x]);
                    back[base + x] = v;
                    front[base + x] = v;
                }
            } else {
                memcpy(front + base, back + base, BYTES_PER_PAGE);
            }
        }
        dirtyPages = 0;
        return committed;
    }

    // Write a contiguous horizontal span within a single page into back buffer.
    bool writeSpan(uint8_t page, uint8_t col, const uint8_t* data, uint8_t len) {
        if (page >= PAGES || col >= BYTES_PER_PAGE || len == 0) return false;
        if (static_cast<int>(col) + len > BYTES_PER_PAGE) return false;
        memcpy(&buffer[backIdx][page * BYTES_PER_PAGE + col], data, len);
        markPageDirty(page);
        return true;
    }

    // Copy a byte range from front buffer (for chunked/streaming I2C readback).
    bool copyRange(uint16_t offset, uint8_t* dst, uint16_t len) const {
        if (!dst || len == 0 || static_cast<uint32_t>(offset) + len > FRAME_SIZE) return false;
        memcpy(dst, buffer[frontIdx] + offset, len);
        return true;
    }

    // Copy front buffer to destination (for full I2C transfer)
    void copyFront(uint8_t* dst) const {
        memcpy(dst, buffer[frontIdx], FRAME_SIZE);
    }

    // Copy front buffer into back buffer (used when switching from swap to partial edits)
    void syncBackFromFront() {
        memcpy(buffer[backIdx], buffer[frontIdx], FRAME_SIZE);
        dirtyPages = 0;
    }

    // Clear a buffer
    static void clear(uint8_t* buf) {
        memset(buf, 0, FRAME_SIZE);
    }

    // Clear back buffer and mark all pages dirty
    void clearBack() {
        clear(buffer[backIdx]);
        markAllDirty();
    }

    // Dirty page tracking for partial updates
    void markPageDirty(int page) {
        if (page >= 0 && page < PAGES) {
            dirtyPages |= static_cast<uint8_t>(1u << page);
        }
    }

    uint8_t getDirtyPages() const { return dirtyPages; }
    void clearDirtyPages() { dirtyPages = 0; }
    void markAllDirty() { dirtyPages = 0xFF; }

    // Draw pixel at (x, y) in back buffer
    void setPixel(int x, int y, bool on) {
        if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
        int page = y >> 3;
        int bit = y & 7;
        uint8_t* byte = &buffer[backIdx][page * BYTES_PER_PAGE + x];
        if (on) *byte |= static_cast<uint8_t>(1u << bit);
        else *byte &= static_cast<uint8_t>(~(1u << bit));
        markPageDirty(page);
    }

    // Draw horizontal line (fast path)
    void drawHLine(int x, int y, int w, bool on) {
        if (y < 0 || y >= HEIGHT || w <= 0) return;
        int page = y >> 3;
        int bit = y & 7;
        uint8_t mask = static_cast<uint8_t>(1u << bit);
        int x1 = std::max(0, x);
        int x2 = std::min(WIDTH - 1, x + w - 1);
        if (x1 > x2) return;
        uint8_t* row = &buffer[backIdx][page * BYTES_PER_PAGE];
        if (on) {
            for (int i = x1; i <= x2; ++i) row[i] |= mask;
        } else {
            for (int i = x1; i <= x2; ++i) row[i] &= static_cast<uint8_t>(~mask);
        }
        markPageDirty(page);
    }

    // Blit 1bpp bitmap (MSB first) at (x, y)
    void blit(int x, int y, const uint8_t* src, int w, int h, int srcLen) {
        if (!src || w <= 0 || h <= 0) return;
        const int rowBytes = (w + 7) >> 3;
        for (int row = 0; row < h; ++row) {
            int yPos = y + row;
            if (yPos < 0 || yPos >= HEIGHT) continue;
            int page = yPos >> 3;
            int bit = yPos & 7;
            uint8_t mask = static_cast<uint8_t>(1u << bit);
            for (int col = 0; col < w; ++col) {
                int xPos = x + col;
                if (xPos < 0 || xPos >= WIDTH) continue;
                int srcByte = row * rowBytes + (col >> 3);
                if (srcByte >= srcLen) return;
                int srcBit = 7 - (col & 7);
                bool on = (src[srcByte] & (1u << srcBit)) != 0;
                uint8_t* dst = &buffer[backIdx][page * BYTES_PER_PAGE + xPos];
                if (on) *dst |= mask;
                else *dst &= static_cast<uint8_t>(~mask);
            }
            markPageDirty(page);
        }
    }

    // Backwards-compatible overload
    void blit(int x, int y, const uint8_t* src, int w, int h) {
        blit(x, y, src, w, h, h * ((w + 7) >> 3));
    }

private:
    uint8_t buffer[2][FRAME_SIZE];  // Double buffer
    volatile uint8_t frontIdx = 0;
    volatile uint8_t backIdx = 1;
    volatile uint8_t dirtyPages = 0;
};

// Global instance
extern Framebuffer framebuffer;

} // namespace GPU
