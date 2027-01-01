#pragma once
#include <stdint.h>
#include <string.h>

namespace C3Video {
constexpr uint16_t Size = 1024;
constexpr uint8_t Tag = 0x76, Version = 1, Chunk = 60, Block = 16;
enum Op : uint8_t { Status, Begin, Data, Read };
enum State : uint8_t { Idle, Receiving, Ready, Invalid };

inline uint16_t read16(const uint8_t* p) { return p[0] | (uint16_t(p[1]) << 8); }

inline uint32_t checksum(const uint8_t* frame) {
    uint32_t crc = 0xffffffff;
    for (int i = 0; i < Size; ++i) {
        crc ^= frame[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

// One frame at a time. The Pico I2C callback expands each RLE chunk
// directly into the OLED page buffer so no second encoded buffer is needed.
struct Receiver {
    uint8_t frame[Size]{};
    uint16_t length = 0, received = 0, produced = 0;
    uint8_t id = 0, state = Idle;
    void begin(uint8_t seq, uint16_t n) {
        id = seq;
        length = n;
        received = produced = 0;
        state = n && n <= Size && !(n & 1) ? Receiving : Invalid;
    }
    void append(const uint8_t* src, unsigned n, unsigned offset) {
        if (state != Receiving || offset != received || !n || n > Size ||
            (n & 1) || received + n > length) {
            state = Invalid;
            return;
        }
        if (length == Size) {
            memcpy(frame + produced, src, n);
            produced += n;
        } else {
            for (unsigned i = 0; i < n; i += 2) {
                if (!src[i] || produced + src[i] > Size) {
                    state = Invalid;
                    return;
                }
                memset(frame + produced, src[i+1], src[i]);
                produced += src[i];
            }
        }
        received += n;
        if (received == length) state = produced == Size ? Ready : Invalid;
    }
};
}
