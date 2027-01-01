#pragma once
#include <stdint.h>
namespace ChipLink {
constexpr uint8_t Tag = 0x74, Version = 3;
enum Op : uint8_t { Status, Begin, Load, Play, Stop, Metrics, FrameInfo, FrameBlock };
enum State : uint8_t { Idle, Loading, Running, Error };
constexpr unsigned Chunk = 24, MaxROM = 3584;
// Native 64x32 monochrome frame. One reply fits the RP2040 TX FIFO.
constexpr unsigned BlockSize = 16, FrameBytes = 256;
constexpr unsigned InfoBytes = 7; // tag, state, sequence, CRC16, changed block mask
}
