#pragma once
#include <stddef.h>
#include <stdint.h>

namespace GPUProto {
// I2C address for RP2040 GPU (slave)
constexpr uint8_t GPU_ADDR = 0x42;

// Protocol framing byte on shared 0x42 I2C bus.
// Keeps GPU traffic distinct from legacy commands (0x01..0x31),
// C3Mind (0x71..0x72), ChipLink (0x74), and C3EC/C3VM (0xC3..0xCB).
constexpr uint8_t Tag = 0x75;
constexpr uint8_t Version = 1;

// Opcodes for ESP32C3 -> RP2040 commands (always sent after Tag byte)
enum Cmd : uint8_t {
    CmdNop        = 0x00,
    CmdClear      = 0x01,   // [] Clear back buffer
    CmdDrawPixel  = 0x02,   // x(1), y(1), on(1)
    CmdDrawHLine  = 0x03,   // x(1), y(1), w(1), on(1)
    CmdDrawVLine  = 0x04,   // x(1), y(1), h(1), on(1)
    CmdDrawRect   = 0x05,   // x(1), y(1), w(1), h(1), on(1)
    CmdFillRect   = 0x06,   // x(1), y(1), w(1), h(1), on(1)
    CmdBlit       = 0x07,   // x(1), y(1), w(1), h(1), data...
    CmdDrawChar   = 0x08,   // x(1), y(1), char(1), [font_id(1)]
    CmdDrawStr    = 0x09,   // x(1), y(1), len(1), str...
    CmdSwap       = 0x0A,   // Commit back buffer to front buffer
    CmdSetFont    = 0x0B,   // font_id(1), font_data...
    CmdSync       = 0x0C,   // Request sync/status

    // Framebuffer span pipeline (ESP32 -> Pico process -> ESP32 OLED)
    OpWriteSpan   = 0x10,   // page(1), col(1), len(1), data[len]
    OpBeginFrame  = 0x11,   // flags(1)
    OpCommit      = 0x12,   // flags(1)
    OpReadRange   = 0x13,   // offsetLo(1), offsetHi(1), len(1)
    OpReadStatus  = 0x14,   // [] -> 8-byte StatusReply
};

// Commit / frame flags
enum Flags : uint8_t {
    FlagNone      = 0x00,
    FlagClear     = 0x01,   // Clear back buffer on OpBeginFrame
    FlagFullFrame = 0x02,   // Mark entire frame dirty
    FlagInvert    = 0x04,   // Invert dirty pages on Pico during OpCommit
};

// Fits comfortably inside ESP32 Wire's default 128-byte I2C_BUFFER_LENGTH
// including the 5-byte header: [Tag, OpWriteSpan, page, col, len].
constexpr uint16_t MAX_SPAN_BYTES = 112;
constexpr uint16_t MAX_CHUNK = 112;

// Framebuffer constants (SSD1315 128x64, 1bpp horizontal page layout)
constexpr int WIDTH = 128;
constexpr int HEIGHT = 64;
constexpr int PAGES = 8;
constexpr int BYTES_PER_PAGE = 128;
constexpr int FRAME_SIZE = WIDTH * PAGES;  // 1024 bytes

// Status reply returned for OpReadStatus
struct __attribute__((packed)) StatusReply {
    uint8_t tag;
    uint8_t version;
    uint8_t ready;
    uint8_t dirtyMask;
    uint16_t frameSeq;
    uint16_t crc16;
};

static_assert(sizeof(StatusReply) == 8, "GPUProto::StatusReply must be 8 bytes");

inline uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = 0xFFFF) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int j = 0; j < 8; ++j) {
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                                 : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

} // namespace GPUProto
