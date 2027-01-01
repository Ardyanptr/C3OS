#pragma once
#include "../../shared/FramebufferProtocol.h"
#include "Framebuffer.h"
#include "hardware/i2c.h"

namespace DisplayHost {
using namespace FramebufferProto;
using namespace GPU;

static uint8_t rxBuffer[FRAME_SIZE];
static uint16_t rxOffset = 0;
static uint16_t expectedSize = 0;
static uint8_t frameFlags = 0;
static uint16_t frameCrc = 0;
static bool receiving = false;
static volatile bool frameReady = false;
static volatile uint8_t ackStatus = StatusOk;

// Called from I2C receive interrupt (Wire1.onReceive)
// bytes: frame starting with Tag (0x75)
inline bool receive(const uint8_t* bytes, int len) {
    if (len < 2 || bytes[0] != Tag) return false;

    uint8_t op = bytes[1];
    const uint8_t* payload = bytes + 2;
    int payloadLen = len - 2;

    switch (op) {
        case FrameBegin: {
            if (payloadLen < 3 || receiving) return false;
            FrameHeader hdr;
            memcpy(&hdr, payload, sizeof(hdr));
            if (hdr.size > FRAME_SIZE || hdr.size == 0) {
                ackStatus = StatusSizeError;
                return false;
            }
            expectedSize = hdr.size;
            frameFlags = hdr.flags;
            rxOffset = 0;
            frameCrc = 0xFFFF;
            receiving = true;
            ackStatus = StatusOk;
            frameReady = false;
            return true;
        }

        case FrameData: {
            if (!receiving || payloadLen == 0) return false;
            if (rxOffset + payloadLen > expectedSize) {
                ackStatus = StatusSizeError;
                receiving = false;
                return false;
            }
            memcpy(rxBuffer + rxOffset, payload, payloadLen);
            frameCrc = crc16(payload, payloadLen, frameCrc);
            rxOffset += payloadLen;
            ackStatus = StatusOk;
            return true;
        }

        case FrameEnd: {
            if (!receiving || payloadLen < 2) return false;
            uint16_t receivedCrc;
            memcpy(&receivedCrc, payload, 2);
            if (receivedCrc != frameCrc) {
                ackStatus = StatusCrcError;
                receiving = false;
                return false;
            }
            if (rxOffset != expectedSize) {
                ackStatus = StatusSizeError;
                receiving = false;
                return false;
            }
            // Frame complete - copy directly to back buffer
            memcpy(framebuffer.backBuffer(), rxBuffer, expectedSize);
            framebuffer.markAllDirty();
            receiving = false;
            frameReady = true;
            ackStatus = StatusOk;
            return true;
        }

        default:
            return false;
    }
}

// Called from I2C request interrupt (Wire1.onRequest)
// Send ACK status
inline bool reply() {
    if (ackStatus == 0xFF) return false;  // No pending ACK
    uint8_t response[] = {Tag, FrameAck, ackStatus};
    Wire1.write(response, sizeof(response));
    ackStatus = 0xFF;
    return true;
}

// Call from main loop to check if new frame is ready
inline bool hasNewFrame() {
    return frameReady;
}

// Clear frame ready flag after processing
inline void clearFrameReady() {
    frameReady = false;
}

// Get received frame size
inline uint16_t getFrameSize() {
    return expectedSize;
}

} // namespace DisplayHost