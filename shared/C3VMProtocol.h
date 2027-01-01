#pragma once
#include "C3ECProtocol.h"

namespace VM {
constexpr uint8_t VM_LOAD = 0xc7, VM_START = 0xc8, VM_STOP = 0xc9, VM_STATUS = 0xca;
constexpr uint8_t VM_OUTPUT = 0xcb;
constexpr uint32_t Limit = 16384;
enum class Phase : uint8_t { Empty, Loading, Ready, Running, Stopping, Stopped, Halted, Fault, Testing };
enum class Error : uint8_t {
    Ok, InvalidSize, Sequence, Busy, NotReady, InvalidPacket,
    IllegalInstruction, OutOfBounds, Misaligned, Offline, BusBusy, Transfer, FileOpen, FileRead,
    Cancelled, Firmware
};

struct Status {
    uint32_t pc = 0, instructions = 0;
    Phase phase = Phase::Empty;
    Error fault = Error::Ok, command = Error::Ok;
    uint8_t version = 1;
};
static_assert(sizeof(Status) == EC::Payload, "VM status must fit one reply");

inline const char* name(Phase phase) {
    const char* names[] = {"EMPTY", "LOADING", "READY", "RUNNING", "STOPPING", "STOPPED",
                           "HALTED", "FAULT", "TESTING"};
    unsigned i = unsigned(phase);
    return i < sizeof(names) / sizeof(*names) ? names[i] : "UNKNOWN";
}
inline const char* name(Error error) {
    const char* names[] = {"OK", "INVALID_SIZE", "SEQUENCE", "BUSY", "NOT_READY", "INVALID_PACKET",
                           "ILLEGAL_INSTRUCTION", "OUT_OF_BOUNDS", "MISALIGNED", "OFFLINE",
                           "BUS_BUSY", "TRANSFER", "FILE_OPEN", "FILE_READ", "CANCELLED", "PICO_FIRMWARE"};
    unsigned i = unsigned(error);
    return i < sizeof(names) / sizeof(*names) ? names[i] : "UNKNOWN";
}
}
