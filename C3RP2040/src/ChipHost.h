#pragma once
#include "../../shared/ChipLink.h"
#include "Chip8Core.h"
#include "../../shared/GPUProtocol.h"

namespace ChipHost {
using namespace ChipLink;
static Chip8Core cpu;
static uint8_t packedFrame[FrameBytes], sequence, query, blockIndex;
static uint16_t checksum, changedBlocks;
static uint8_t packet[Chunk + 4], state;
static uint16_t loaded;
static uint32_t received, previous;
static volatile uint8_t pending;
static bool responding;
static uint8_t metric;
static volatile uint32_t renderUs, updates;

// IRQ and loop run on core 0. Never change I2C mode inside Wire callbacks.
inline bool receive(const uint8_t* bytes, int len) {
    responding = false;
    if (len < 2 || bytes[0] != Tag) return false;
    metric = 0;
    query = bytes[1];
    if (query == FrameInfo) return responding = true;
    if (query == FrameBlock && len == 3 && bytes[2] < FrameBytes / BlockSize) {
        blockIndex = bytes[2];
        responding = true;
        return true;
    }
    if (bytes[1] == Metrics && len == 3 && bytes[2] >= 1 && bytes[2] <= 3) {
        metric = bytes[2];
        responding = true;
    } else if (bytes[1] == Status) responding = true;
    else if (!pending && len <= int(sizeof packet)) {
        received = micros();
        memcpy(packet, bytes, len);
        pending = len;
    }
    return true;
}

inline bool reply() {
    if (!responding) return false;
    responding = false;
    if (query == FrameInfo) {
        uint8_t info[] = {Tag, pending ? uint8_t(Loading) : state, sequence,
                          uint8_t(checksum), uint8_t(checksum >> 8),
                          uint8_t(changedBlocks), uint8_t(changedBlocks >> 8)};
        Wire1.write(info, sizeof info);
        return true;
    }
    if (query == FrameBlock) {
        Wire1.write(packedFrame + blockIndex * BlockSize, BlockSize);
        return true;
    }
    uint8_t out[] = {Tag, Version, state, uint8_t(loaded), uint8_t(loaded >> 8)};
    if (metric) {
        uint32_t value = metric == 1 ? millis() / 1000 : metric == 2 ? renderUs : updates;
        out[0] = 0xd0 + metric;
        memcpy(out + 1, &value, 4);
    }
    Wire1.write(out, sizeof out);
    return true;
}

// Only Play changes this snapshot. ESP reads it before sending another Play.
inline void publishFrame() {
    if (!cpu.drawFlag) return;
    uint32_t start = micros();
    uint16_t mask = 0;
    for (unsigned page = 0; page < 4; ++page)
        for (unsigned x = 0; x < 64; ++x) {
            uint8_t bits = 0;
            for (unsigned y = 0; y < 8; ++y)
                bits |= cpu.display[x][page * 8 + y] << y;
            const unsigned index = page * 64 + x;
            if (packedFrame[index] != bits) {
                packedFrame[index] = bits;
                mask |= 1u << (index / BlockSize);
            }
        }
    cpu.drawFlag = false;
    // A sprite erased and redrawn in one tick can leave the image identical.
    if (!mask) return;
    changedBlocks = mask;
    checksum = GPUProto::crc16(packedFrame, FrameBytes);
    ++sequence;
    ++updates;
    renderUs += micros() - start;
}

inline void poll() {
    uint8_t len = pending;
    if (!len) return;
    uint32_t now = received;
    switch (packet[1]) {
        case Begin:
            if (len != 3 || (packet[2] != 0x3c && packet[2] != 0x3d)) { state = Error; break; }
            cpu.reset(now);
            memset(packedFrame, 0, sizeof packedFrame);
            changedBlocks = 0;
            checksum = GPUProto::crc16(packedFrame, FrameBytes);
            loaded = 0;
            state = Loading;
            break;
        case Load:
            if (state != Loading || len <= 4 || loaded != (packet[2] | packet[3] << 8) ||
                loaded + len - 4 > MaxROM) { state = Error; break; }
            memcpy(cpu.memory + 512 + loaded, packet + 4, len - 4);
            loaded += len - 4;
            break;
        case Play: {
            if (len != 4 || loaded < 2 || (state != Loading && state != Running)) break;
            cpu.advance(state == Loading ? 6500 : now - previous, packet[2] | packet[3] << 8);
            previous = now;
            state = cpu.fault ? Error : Running;
            publishFrame();
        }
            break;
        case Stop:
            state = Idle;
            break;
    }
    pending = 0;
}

} // namespace ChipHost