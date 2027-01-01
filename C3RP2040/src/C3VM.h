#pragma once

#include <stddef.h>
#include <stdint.h>

class C3VM {
public:
    static constexpr uint32_t RamSize = 16 * 1024;
    enum class State { Empty, Ready, Halted, IllegalInstruction, OutOfBounds, Misaligned };

    // Raw little-endian image at address zero. Failed loads preserve the previous VM.
    bool load(const uint8_t* image, size_t size);
    bool stageChunk(uint32_t offset, const uint8_t* data, size_t size);
    uint32_t instructions() const { return executed; }
    State run(uint32_t budget);
    uint32_t pc() const { return ip; }
    uint32_t reg(unsigned index) const { return index < 32 ? x[index] : 0; }
    const uint8_t* memory() const { return ram; }
    size_t output(uint32_t& cursor, uint8_t* dst, size_t size) const;

private:
    uint8_t ram[RamSize]{};
    uint32_t x[32]{};
    uint32_t ip = 0;
    uint32_t executed = 0;
    // Single producer in loop(), read by the Wire IRQ. Leave one slot unpublished.
    volatile uint8_t console[256]{};
    volatile uint32_t written = 0;
    State state = State::Empty;

    bool check(uint32_t address, unsigned width);
    uint32_t read(uint32_t address, unsigned width) const;
    void illegal() { state = State::IllegalInstruction; }
    void step();
};
