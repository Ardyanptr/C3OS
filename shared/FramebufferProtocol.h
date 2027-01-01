#pragma once
#include <stdint.h>

namespace FramebufferProto {
// I2C address for framebuffer transfer (RP2040 slave)
// Uses same bus as ChipLink (0x42) but different tag
constexpr uint8_t Tag = 0x75;
constexpr uint8_t Version = 1;

// Opcodes
enum Op : uint8_t {
    FrameBegin = 0x10,  // Start new frame: payload = uint16_t size, uint8_t flags
    FrameData  = 0x11,  // Frame data chunk: payload = up to 240 bytes
    FrameEnd   = 0x12,  // End frame: payload = uint16_t crc16
    FrameAck   = 0x13,  // Acknowledge: payload = uint8_t status (0=ok, 1=error)
};

// Max payload per I2C transaction (conservative for 400kHz)
constexpr uint16_t MaxChunk = 240;

// Frame flags
enum Flags : uint8_t {
    FlagNone       = 0x00,
    FlagFullFrame  = 0x01,  // Full 1024-byte frame (vs partial/dirty pages)
    FlagCompressed = 0x02,  // Future: compressed frame data
};

// Status codes for FrameAck
enum Status : uint8_t {
    StatusOk = 0,
    StatusCrcError = 1,
    StatusSizeError = 2,
    StatusBusy = 3,
};

// Frame header (sent with FrameBegin)
struct __attribute__((packed)) FrameHeader {
    uint16_t size;      // Total frame size in bytes (typically 1024)
    uint8_t  flags;     // FrameFlags
    uint8_t  reserved;  // For future use
};

// Simple CRC16 for frame integrity
inline uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = 0xFFFF) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
        }
    }
    return crc;
}

} // namespace FramebufferProto