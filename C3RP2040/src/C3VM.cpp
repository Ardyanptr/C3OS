#include "C3VM.h"
#include <string.h>

namespace {
uint32_t extend(uint32_t value, unsigned bits) {
    const uint32_t sign = 1u << (bits - 1);
    return (value ^ sign) - sign;
}

bool lessSigned(uint32_t a, uint32_t b) {
    return (a ^ 0x80000000u) < (b ^ 0x80000000u);
}

uint32_t shiftRightSigned(uint32_t value, unsigned amount) {
    return (value >> 31) ? ~(~value >> amount) : value >> amount;
}
}

size_t C3VM::output(uint32_t& cursor, uint8_t* dst, size_t size) const {
    const uint32_t end = written;
    if (cursor > end) cursor = 0;
    if (end - cursor > 255) cursor = end - 255;
    if (size > end - cursor) size = end - cursor;
    for (size_t i = 0; i < size; ++i) dst[i] = console[(cursor + i) & 255];
    return size;
}

bool C3VM::stageChunk(uint32_t offset, const uint8_t* data, size_t size) {
    if (!data || !size || offset >= RamSize || size > RamSize - offset) return false;
    state = State::Empty;
    if (!offset) written = 0;
    memmove(ram + offset, data, size);
    return true;
}

bool C3VM::load(const uint8_t* image, size_t size) {
    if (!image || !size || size > RamSize) return false;
    memmove(ram, image, size);
    memset(ram + size, 0, RamSize - size);
    memset(x, 0, sizeof(x));
    ip = 0;
    executed = 0;
    written = 0;
    state = State::Ready;
    return true;
}

C3VM::State C3VM::run(uint32_t budget) {
    while (budget && state == State::Ready) {
        --budget;
        step();
        if (state == State::Ready || state == State::Halted) ++executed;
    }
    return state;
}

bool C3VM::check(uint32_t address, unsigned width) {
    if (address > RamSize - width) state = State::OutOfBounds;
    else if (address & (width - 1)) state = State::Misaligned;
    return state == State::Ready;
}

uint32_t C3VM::read(uint32_t address, unsigned width) const {
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= uint32_t(ram[address + i]) << (8 * i);
    return value;
}

void C3VM::step() {
    if (!check(ip, 4)) return;
    const uint32_t ins = read(ip, 4);
    const unsigned op = ins & 127;
    const unsigned rd = (ins >> 7) & 31;
    const unsigned f = (ins >> 12) & 7;
    const unsigned high = ins >> 25;
    const uint32_t a = x[(ins >> 15) & 31];
    const uint32_t b = x[(ins >> 20) & 31];
    const uint32_t imm = extend(ins >> 20, 12);
    uint32_t next = ip + 4;
    uint32_t result = 0;
    bool writeBack = true;

    switch (op) {
    case 0x37: result = ins & 0xfffff000u; break; // LUI
    case 0x17: result = ip + (ins & 0xfffff000u); break; // AUIPC
    case 0x6f: { // JAL
        const uint32_t offset = ((ins >> 31) << 20) | (ins & 0xff000) |
                                ((ins >> 9) & 0x800) | ((ins >> 20) & 0x7fe);
        result = next;
        next = ip + extend(offset, 21);
        break;
    }
    case 0x67: // JALR
        if (f) return illegal();
        result = next;
        next = (a + imm) & ~1u;
        break;
    case 0x63: { // Branch
        bool take;
        switch (f) {
        case 0: take = a == b; break;
        case 1: take = a != b; break;
        case 4: take = lessSigned(a, b); break;
        case 5: take = !lessSigned(a, b); break;
        case 6: take = a < b; break;
        case 7: take = a >= b; break;
        default: return illegal();
        }
        const uint32_t offset = ((ins >> 31) << 12) | ((ins << 4) & 0x800) |
                                ((ins >> 20) & 0x7e0) | ((ins >> 7) & 0x1e);
        if (take) next = ip + extend(offset, 13);
        writeBack = false;
        break;
    }
    case 0x03: { // LB, LH, LW, LBU, LHU
        if (f == 3 || f > 5) return illegal();
        const unsigned width = 1u << (f & 3);
        const uint32_t address = a + imm;
        if (!check(address, width)) return;
        result = read(address, width);
        if (f < 2) result = extend(result, width * 8);
        break;
    }
    case 0x23: { // SB, SH, SW
        if (f > 2) return illegal();
        const unsigned width = 1u << f;
        const uint32_t address = a + extend((high << 5) | rd, 12);
        if (address == 0x10000000u && width == 1) {
            console[written & 255] = uint8_t(b);
            written = written + 1;
            writeBack = false;
            break;
        }
        if (!check(address, width)) return;
        for (unsigned i = 0; i < width; ++i)
            ram[address + i] = uint8_t(b >> (8 * i));
        writeBack = false;
        break;
    }
    case 0x13:
    case 0x33: {
        const bool immediate = op == 0x13;
        const uint32_t rhs = immediate ? imm : b;
        const unsigned shift = rhs & 31;
        if ((!immediate || f == 1 || f == 5) && high != 0 &&
            !(high == 32 && (f == 5 || (!immediate && f == 0))))
            return illegal();
        switch (f) {
        case 0: result = (!immediate && high) ? a - rhs : a + rhs; break;
        case 1: result = a << shift; break;
        case 2: result = lessSigned(a, rhs); break;
        case 3: result = a < rhs; break;
        case 4: result = a ^ rhs; break;
        case 5: result = high ? shiftRightSigned(a, shift) : a >> shift; break;
        case 6: result = a | rhs; break;
        case 7: result = a & rhs; break;
        }
        break;
    }
    case 0x73:
        state = ins == 0x00100073 ? State::Halted : State::IllegalInstruction;
        return;
    default:
        state = State::IllegalInstruction;
        return;
    }

    if (next & 3) {
        state = State::Misaligned;
        return;
    }
    if (writeBack && rd) x[rd] = result;
    ip = next;
}
