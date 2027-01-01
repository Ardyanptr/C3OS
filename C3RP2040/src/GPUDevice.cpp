#include "GPUDevice.h"
#include <Wire.h>
#include <hardware/i2c.h>
#include <pico/sync.h>

namespace GPUDevice {
using namespace GPU;
using namespace GPUProto;

namespace {

constexpr uint8_t CMD_QUEUE_SIZE = 8;
constexpr uint16_t CMD_MAX_LEN = 128;

struct QueuedCmd {
    uint8_t data[CMD_MAX_LEN];
    uint8_t len;
};

static critical_section_t gpuLock;
static bool lockReady = false;

static QueuedCmd cmdQueue[CMD_QUEUE_SIZE];
static volatile uint8_t cmdHead = 0;
static volatile uint8_t cmdTail = 0;

// Reply state for Wire1.onRequest()
enum class ReplyMode : uint8_t {
    None,
    FrameRange,
    Status,
};

static volatile ReplyMode replyMode = ReplyMode::None;
static volatile uint16_t readPos = 0;
static volatile uint16_t readEnd = 0;
static StatusReply statusSnap{};

// Commit / tracking state
static volatile uint8_t lastCommitDirty = 0;
static volatile uint16_t frameSeq = 0;
static volatile uint16_t lastCommitCrc = 0xFFFF;

// 5x7 font for text rendering (ASCII 0x20-0x5A)
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // 0x20 space
    {0x00,0x00,0x5F,0x00,0x00}, // 0x21 !
    {0x00,0x07,0x00,0x07,0x00}, // 0x22 "
    {0x14,0x7F,0x14,0x7F,0x14}, // 0x23 #
    {0x24,0x2A,0x7F,0x2A,0x12}, // 0x24 $
    {0x23,0x13,0x08,0x64,0x62}, // 0x25 %
    {0x36,0x49,0x55,0x22,0x50}, // 0x26 &
    {0x00,0x05,0x03,0x00,0x00}, // 0x27 '
    {0x00,0x1C,0x22,0x41,0x00}, // 0x28 (
    {0x00,0x41,0x22,0x1C,0x00}, // 0x29 )
    {0x14,0x08,0x3E,0x08,0x14}, // 0x2A *
    {0x08,0x08,0x3E,0x08,0x08}, // 0x2B +
    {0x00,0x50,0x30,0x00,0x00}, // 0x2C ,
    {0x08,0x08,0x08,0x08,0x08}, // 0x2D -
    {0x00,0x60,0x60,0x00,0x00}, // 0x2E .
    {0x20,0x10,0x08,0x04,0x02}, // 0x2F /
    // 0-9
    {0x3E,0x51,0x49,0x45,0x3E}, // 0x30 0
    {0x00,0x42,0x7F,0x40,0x00}, // 0x31 1
    {0x42,0x61,0x51,0x49,0x46}, // 0x32 2
    {0x21,0x41,0x45,0x4B,0x31}, // 0x33 3
    {0x18,0x14,0x12,0x7F,0x10}, // 0x34 4
    {0x27,0x45,0x45,0x45,0x39}, // 0x35 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 0x36 6
    {0x01,0x71,0x09,0x05,0x03}, // 0x37 7
    {0x36,0x49,0x49,0x49,0x36}, // 0x38 8
    {0x06,0x49,0x49,0x29,0x1E}, // 0x39 9
    {0x00,0x36,0x36,0x00,0x00}, // 0x3A :
    {0x00,0x56,0x36,0x00,0x00}, // 0x3B ;
    {0x08,0x14,0x22,0x41,0x00}, // 0x3C <
    {0x14,0x14,0x14,0x14,0x14}, // 0x3D =
    {0x00,0x41,0x22,0x14,0x08}, // 0x3E >
    {0x02,0x01,0x51,0x09,0x06}, // 0x3F ?
    {0x32,0x49,0x79,0x41,0x3E}, // 0x40 @
    // A-Z
    {0x7E,0x11,0x11,0x11,0x7E}, // 0x41 A
    {0x7F,0x49,0x49,0x49,0x36}, // 0x42 B
    {0x3E,0x41,0x41,0x41,0x22}, // 0x43 C
    {0x7F,0x41,0x41,0x22,0x1C}, // 0x44 D
    {0x7F,0x49,0x49,0x49,0x41}, // 0x45 E
    {0x7F,0x09,0x09,0x09,0x01}, // 0x46 F
    {0x3E,0x41,0x49,0x49,0x7A}, // 0x47 G
    {0x7F,0x08,0x08,0x08,0x7F}, // 0x48 H
    {0x00,0x41,0x7F,0x41,0x00}, // 0x49 I
    {0x20,0x40,0x41,0x3F,0x01}, // 0x4A J
    {0x7F,0x08,0x14,0x22,0x41}, // 0x4B K
    {0x7F,0x40,0x40,0x40,0x40}, // 0x4C L
    {0x7F,0x02,0x0C,0x02,0x7F}, // 0x4D M
    {0x7F,0x04,0x08,0x10,0x7F}, // 0x4E N
    {0x3E,0x41,0x41,0x41,0x3E}, // 0x4F O
    {0x7F,0x09,0x09,0x09,0x06}, // 0x50 P
    {0x3E,0x41,0x51,0x21,0x5E}, // 0x51 Q
    {0x7F,0x09,0x19,0x29,0x46}, // 0x52 R
    {0x46,0x49,0x49,0x49,0x31}, // 0x53 S
    {0x01,0x01,0x7F,0x01,0x01}, // 0x54 T
    {0x3F,0x40,0x40,0x40,0x3F}, // 0x55 U
    {0x1F,0x20,0x40,0x20,0x1F}, // 0x56 V
    {0x3F,0x40,0x38,0x40,0x3F}, // 0x57 W
    {0x63,0x14,0x08,0x14,0x63}, // 0x58 X
    {0x07,0x08,0x70,0x08,0x07}, // 0x59 Y
    {0x61,0x51,0x49,0x45,0x43}, // 0x5A Z
};

inline void drawCharInternal(int x, int y, char ch) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - ('a' - 'A'));
    if (ch < 0x20 || ch > 0x5A) return;
    const uint8_t* glyph = font5x7[ch - 0x20];
    for (int col = 0; col < 5; ++col) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < 7; ++row) {
            if (bits & (1u << row)) {
                framebuffer.setPixel(x + col, y + row, true);
            }
        }
    }
}

inline void commitLocked(uint8_t flags) {
    const uint8_t dirty = framebuffer.commitDirty((flags & FlagInvert) != 0);
    if (dirty || (flags & FlagFullFrame)) {
        lastCommitDirty = (flags & FlagFullFrame) ? 0xFF : dirty;
        uint16_t crc = 0xFFFF;
        const uint8_t* front = framebuffer.frontBuffer();
        for (int page = 0; page < GPU::PAGES; ++page) {
            if (lastCommitDirty & (1u << page)) {
                crc = GPUProto::crc16(front + page * GPU::BYTES_PER_PAGE,
                                      GPU::BYTES_PER_PAGE, crc);
            }
        }
        lastCommitCrc = crc;
        frameSeq = static_cast<uint16_t>(frameSeq + 1);
    }
}

inline bool enqueueDrawCmd(const uint8_t* payload, int len) {
    if (len <= 0 || len > CMD_MAX_LEN) return false;
    uint8_t next = static_cast<uint8_t>((cmdHead + 1) % CMD_QUEUE_SIZE);
    if (next == cmdTail) return false; // Queue full
    memcpy(cmdQueue[cmdHead].data, payload, len);
    cmdQueue[cmdHead].len = static_cast<uint8_t>(len);
    cmdHead = next;
    return true;
}

inline void prepareStatusLocked() {
    statusSnap.tag = GPUProto::Tag;
    statusSnap.version = GPUProto::Version;
    statusSnap.ready = (cmdHead == cmdTail) ? 1 : 0;
    statusSnap.dirtyMask = lastCommitDirty;
    statusSnap.frameSeq = frameSeq;
    statusSnap.crc16 = lastCommitCrc;
    replyMode = ReplyMode::Status;
}

} // namespace

void begin() {
    if (!lockReady) {
        critical_section_init(&gpuLock);
        lockReady = true;
    }
    critical_section_enter_blocking(&gpuLock);
    framebuffer.clearBack();
    framebuffer.commitDirty(false);
    cmdHead = 0;
    cmdTail = 0;
    replyMode = ReplyMode::None;
    readPos = 0;
    readEnd = 0;
    lastCommitDirty = 0;
    frameSeq = 0;
    lastCommitCrc = 0xFFFF;
    critical_section_exit(&gpuLock);
}

void cancelReply() {
    replyMode = ReplyMode::None;
    readPos = 0;
    readEnd = 0;
}

bool receive(const uint8_t* data, int len) {
    if (len < 2 || data[0] != GPUProto::Tag) return false;

    const uint8_t op = data[1];
    const uint8_t* payload = data + 2;
    const int payloadLen = len - 2;

    // Clear any prior unread reply whenever a new GPU packet arrives.
    cancelReply();

    switch (op) {
        case OpBeginFrame: {
            uint8_t flags = payloadLen >= 1 ? payload[0] : FlagNone;
            critical_section_enter_blocking(&gpuLock);
            if (flags & FlagClear) {
                framebuffer.clearBack();
            } else if (flags & FlagFullFrame) {
                framebuffer.markAllDirty();
            }
            critical_section_exit(&gpuLock);
            return true;
        }

        case OpWriteSpan: {
            // [page, col, spanLen, data...]
            if (payloadLen < 4) return true;
            const uint8_t page = payload[0];
            const uint8_t col = payload[1];
            const uint8_t spanLen = payload[2];
            if (spanLen == 0 || spanLen > payloadLen - 3) return true;
            critical_section_enter_blocking(&gpuLock);
            framebuffer.writeSpan(page, col, payload + 3, spanLen);
            critical_section_exit(&gpuLock);
            return true;
        }

        case OpCommit: {
            const uint8_t flags = payloadLen >= 1 ? payload[0] : FlagNone;
            // Flush any queued draw commands first if present so commit reflects
            // the complete frame state without waiting for loop().
            critical_section_enter_blocking(&gpuLock);
            while (cmdTail != cmdHead) {
                QueuedCmd& item = cmdQueue[cmdTail];
                processCommand(item.data, item.len);
                cmdTail = static_cast<uint8_t>((cmdTail + 1) % CMD_QUEUE_SIZE);
            }
            commitLocked(flags);
            critical_section_exit(&gpuLock);
            return true;
        }

        case OpReadRange: {
            // [offsetLo, offsetHi, readLen]
            if (payloadLen < 3) return true;
            const uint16_t offset = static_cast<uint16_t>(payload[0]) |
                                    (static_cast<uint16_t>(payload[1]) << 8);
            const uint16_t wantLen = payload[2] ? payload[2] : 1;
            if (static_cast<uint32_t>(offset) + wantLen <= GPU::FRAME_SIZE) {
                readPos = offset;
                readEnd = static_cast<uint16_t>(offset + wantLen);
                replyMode = ReplyMode::FrameRange;
            }
            return true;
        }

        case OpReadStatus: {
            critical_section_enter_blocking(&gpuLock);
            prepareStatusLocked();
            critical_section_exit(&gpuLock);
            return true;
        }

        case CmdSync: {
            critical_section_enter_blocking(&gpuLock);
            while (cmdTail != cmdHead) {
                QueuedCmd& item = cmdQueue[cmdTail];
                processCommand(item.data, item.len);
                cmdTail = static_cast<uint8_t>((cmdTail + 1) % CMD_QUEUE_SIZE);
            }
            prepareStatusLocked();
            critical_section_exit(&gpuLock);
            return true;
        }

        default:
            // Discrete GPU draw primitives (CmdClear..CmdSwap)
            if (op >= CmdClear && op <= CmdSetFont) {
                enqueueDrawCmd(data + 1, len - 1);
            }
            return true;
    }
}

bool reply() {
    switch (replyMode) {
        case ReplyMode::Status: {
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&statusSnap);
            Wire1.write(bytes, sizeof(StatusReply));
            replyMode = ReplyMode::None;
            return true;
        }

        case ReplyMode::FrameRange: {
            const size_t avail = i2c_get_write_available(i2c1);
            const uint16_t pos = readPos;
            const uint16_t end = readEnd;
            if (pos >= end) {
                replyMode = ReplyMode::None;
                return false;
            }
            size_t count = static_cast<size_t>(end - pos);
            if (count > avail) count = avail;
            if (count == 0) return true;

            // Stream straight from committed front buffer without busy-waiting
            // inside the RP2040 I2C IRQ handler.
            const uint8_t* front = framebuffer.frontBuffer();
            Wire1.write(front + pos, count);
            readPos = static_cast<uint16_t>(pos + count);
            if (readPos >= end) {
                replyMode = ReplyMode::None;
            }
            return true;
        }

        case ReplyMode::None:
        default:
            return false;
    }
}

void poll() {
    if (!lockReady) return;
    while (cmdTail != cmdHead) {
        critical_section_enter_blocking(&gpuLock);
        if (cmdTail == cmdHead) {
            critical_section_exit(&gpuLock);
            break;
        }
        QueuedCmd& item = cmdQueue[cmdTail];
        processCommand(item.data, item.len);
        cmdTail = static_cast<uint8_t>((cmdTail + 1) % CMD_QUEUE_SIZE);
        critical_section_exit(&gpuLock);
    }
}

bool processCommand(const uint8_t* cmd, int len) {
    if (!cmd || len < 1) return false;

    const uint8_t opcode = cmd[0];
    const uint8_t* data = cmd + 1;
    const int dataLen = len - 1;

    switch (opcode) {
        case CmdClear:
            framebuffer.clearBack();
            return true;

        case CmdDrawPixel:
            if (dataLen >= 3) {
                framebuffer.setPixel(data[0], data[1], data[2] != 0);
            }
            return true;

        case CmdDrawHLine:
            if (dataLen >= 4) {
                framebuffer.drawHLine(data[0], data[1], data[2], data[3] != 0);
            }
            return true;

        case CmdDrawVLine:
            if (dataLen >= 4) {
                int x = data[0], y = data[1], h = data[2];
                bool on = data[3] != 0;
                for (int i = 0; i < h; ++i) {
                    framebuffer.setPixel(x, y + i, on);
                }
            }
            return true;

        case CmdDrawRect:
            if (dataLen >= 5) {
                int x = data[0], y = data[1], w = data[2], h = data[3];
                bool on = data[4] != 0;
                if (w > 0 && h > 0) {
                    framebuffer.drawHLine(x, y, w, on);
                    framebuffer.drawHLine(x, y + h - 1, w, on);
                    for (int i = 0; i < h; ++i) {
                        framebuffer.setPixel(x, y + i, on);
                        framebuffer.setPixel(x + w - 1, y + i, on);
                    }
                }
            }
            return true;

        case CmdFillRect:
            if (dataLen >= 5) {
                int x = data[0], y = data[1], w = data[2], h = data[3];
                bool on = data[4] != 0;
                for (int row = 0; row < h; ++row) {
                    framebuffer.drawHLine(x, y + row, w, on);
                }
            }
            return true;

        case CmdBlit:
            if (dataLen >= 5) {
                int x = data[0], y = data[1], w = data[2], h = data[3];
                framebuffer.blit(x, y, data + 4, w, h, dataLen - 4);
            }
            return true;

        case CmdDrawChar:
            if (dataLen >= 3) {
                drawCharInternal(data[0], data[1], static_cast<char>(data[2]));
            }
            return true;

        case CmdDrawStr:
            if (dataLen >= 3) {
                int x = data[0], y = data[1];
                int strLen = data[2];
                const char* str = reinterpret_cast<const char*>(data + 3);
                for (int i = 0; i < strLen && i < dataLen - 3; ++i) {
                    drawCharInternal(x, y, str[i]);
                    x += 6;
                }
            }
            return true;

        case CmdSwap:
            commitLocked(FlagNone);
            return true;

        default:
            return false;
    }
}

} // namespace GPUDevice
