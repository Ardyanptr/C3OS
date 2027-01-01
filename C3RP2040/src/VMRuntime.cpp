#include "VMRuntime.h"
#include "Controller.h"
#include "C3VM.h"

namespace Controller {
namespace {
using VM::Error;
using VM::Phase;
static_assert(C3VM::RamSize == VM::Limit, "VM RAM size mismatch");
C3VM cpu;
VM::Status status;
uint16_t loaded, expected;
bool resetPending;

// Wire1 IRQ and loop run on core 0. Only the IRQ writes image bytes.
// A running slice keeps ownership of RAM until STOPPING becomes STOPPED.
Error command(const EC::Request& q) {
    if (q.op != VM::VM_LOAD && (q.length || q.offset)) return Error::InvalidPacket;
    if (q.op == VM::VM_STATUS) return Error::Ok;
    if (status.phase == Phase::Testing || status.phase == Phase::Stopping) return Error::Busy;
    if (q.op == VM::VM_STOP) {
        if (status.phase == Phase::Running) status.phase = Phase::Stopping;
        else if (status.phase == Phase::Loading) status = {};
        return Error::Ok;
    }
    if (status.phase == Phase::Running) return Error::Busy;
    if (q.op == VM::VM_START) {
        if (status.phase != Phase::Ready && status.phase != Phase::Stopped) return Error::NotReady;
        status.phase = Phase::Running;
        return Error::Ok;
    }
    if (q.op != VM::VM_LOAD) return Error::InvalidPacket;
    const uint32_t size = q.offset >> 16;
    const uint32_t at = q.offset & 0xffff;
    if (!size || size > VM::Limit || at >= size || !q.length ||
        q.length > EC::Payload || q.length > size - at) return Error::InvalidSize;
    if (!at) {
        status = {};
        status.phase = Phase::Loading;
        expected = size;
        loaded = 0;
    }
    if (status.phase != Phase::Loading || size != expected || at != loaded) return Error::Sequence;
    if (!cpu.stageChunk(at, q.data, q.length)) return Error::InvalidSize;
    loaded += q.length;
    if (loaded == expected) {
        resetPending = true;
        status.phase = Phase::Ready;
    }
    return Error::Ok;
}
}

void vmRequest(const EC::Request& q, EC::Reply& reply) {
    if (q.op == VM::VM_OUTPUT && !q.length) {
        uint32_t cursor = q.offset;
        reply.op = q.op;
        reply.seq = q.seq;
        reply.length = 4 + cpu.output(cursor, reply.data + 4, EC::Payload - 4);
        memcpy(reply.data, &cursor, 4);
        EC::seal(reply);
        return;
    }
    const auto error = command(q);
    auto snapshot = status;
    snapshot.command = error;
    reply.op = q.op;
    reply.seq = q.seq;
    reply.length = sizeof(snapshot);
    memcpy(reply.data, &snapshot, sizeof(snapshot));
    EC::seal(reply);
}

void runVM() {
    noInterrupts();
    if (status.phase == Phase::Stopping) status.phase = Phase::Stopped;
    const bool active = status.phase == Phase::Running;
    interrupts();
    if (!active) return;

    if (resetPending) {
        cpu.load(cpu.memory(), expected);
        resetPending = false;
    }
    const auto result = cpu.run(64);
    noInterrupts();
    status.pc = cpu.pc();
    status.instructions = cpu.instructions();
    if (result == C3VM::State::Halted) status.phase = Phase::Halted;
    else if (result != C3VM::State::Ready) {
        status.phase = Phase::Fault;
        status.fault = result == C3VM::State::IllegalInstruction ? Error::IllegalInstruction :
                       result == C3VM::State::OutOfBounds ? Error::OutOfBounds : Error::Misaligned;
    } else if (status.phase == Phase::Stopping) status.phase = Phase::Stopped;
    interrupts();
}

// Only print from the USB loop, never from the Wire callback.
void vmLog(bool force) {
    static Phase previous = Phase::Empty;
    static uint32_t last;
    const uint32_t now = millis();
    if (!force && now - last < 100) return;
    last = now;
    noInterrupts();
    const auto s = status;
    const unsigned bytes = loaded;
    interrupts();
    if (!force && s.phase == previous) return;
    previous = s.phase;
    Serial.printf("[VM] %s bytes=%u pc=%08lX inst=%lu fault=%s\n", VM::name(s.phase),
                  s.phase == Phase::Empty ? 0u : bytes, (unsigned long)s.pc,
                  (unsigned long)s.instructions, VM::name(s.fault));
}

void vmTest() {
    noInterrupts();
    const bool free = status.phase == Phase::Empty;
    if (free) status.phase = Phase::Testing;
    interrupts();
    if (!free) {
        Serial.println("VMTEST BUSY");
        return;
    }
    static const uint32_t image[] = {0x00300093, 0x00110133, 0xfff08093,
                                     0xfe009ce3, 0x00100013, 0x00100073};
    cpu.load(reinterpret_cast<const uint8_t*>(image), sizeof(image));
    const auto result = cpu.run(16);
    const bool ok = result == C3VM::State::Halted && cpu.pc() == 20 && cpu.instructions() == 12 &&
                    cpu.reg(2) == 6 && cpu.reg(0) == 0;
    Serial.printf("VMTEST %s pc=%lu instructions=%lu x2=%lu\n", ok ? "PASS" : "FAIL",
                  (unsigned long)cpu.pc(), (unsigned long)cpu.instructions(), (unsigned long)cpu.reg(2));
    noInterrupts();
    status = {};
    interrupts();
}
}
