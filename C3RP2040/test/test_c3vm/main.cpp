#include "../../src/C3VM.h"
#include <assert.h>
#include <initializer_list>
#include <stdio.h>

using State = C3VM::State;
static C3VM vm;
constexpr uint32_t stop = 0x00100073;

static void program(std::initializer_list<uint32_t> words) {
    uint8_t image[128];
    size_t n = 0;
    assert(words.size() <= sizeof(image) / 4);
    for (uint32_t word : words)
        for (unsigned i = 0; i < 4; ++i)
            image[n++] = uint8_t(word >> (8 * i));
    assert(vm.load(image, n));
}

int main() {
    assert(vm.run(1) == State::Empty);
    // Sum 3 + 2 + 1 with a backwards BNE, then attempt to overwrite x0.
    program({0x00300093, 0x00110133, 0xfff08093, 0xfe009ce3, 0x00100013, stop});
    assert(vm.run(0) == State::Ready && vm.pc() == 0);
    assert(vm.run(4) == State::Ready && vm.pc() == 4 && vm.reg(2) == 3);
    assert(vm.run(8) == State::Halted && vm.reg(2) == 6 && vm.reg(0) == 0);
    assert(vm.run(1) == State::Halted && vm.pc() == 20);
    program({0x0000006f});
    assert(vm.run(10000) == State::Ready && vm.pc() == 0);

    // JAL to a subroutine and return via JALR.
    program({0x008000ef, stop, 0x00000117, 0x00008067});
    assert(vm.run(4) == State::Halted && vm.reg(1) == 4 && vm.reg(2) == 8);

    // Store -128 in the last word, then load signed and unsigned bytes.
    program({0x000040b7, 0xf8000113, 0xfe20ae23, 0xffc08183, 0xffc0c203, 0xffc0a283, stop});
    assert(vm.run(7) == State::Halted);
    assert(vm.memory()[16380] == 128 && vm.memory()[16383] == 255);
    assert(vm.reg(3) == 0xffffff80 && vm.reg(4) == 128 && vm.reg(5) == vm.reg(3));
    assert(!vm.load(vm.memory(), 16385) && !vm.load(nullptr, 1) && !vm.load(vm.memory(), 0));
    assert(vm.run(1) == State::Halted);

    program({0xfff00093, 0x41f0d113, 0x01f0d193, 0x0000a213, 0x0000b293, stop});
    assert(vm.memory()[16383] == 0 && vm.reg(1) == 0);
    assert(vm.run(6) == State::Halted);
    assert(vm.reg(2) == 0xffffffff && vm.reg(3) == 1 && vm.reg(4) == 1 && vm.reg(5) == 0);

    for (uint32_t bad : {0xffffffffu, 0x02000033u, 0x02001013u, 0x00003003u}) {
        program({bad});
        assert(vm.run(1) == State::IllegalInstruction && vm.pc() == 0);
    }
    program({0xfff02083});
    assert(vm.run(1) == State::OutOfBounds);
    program({0x000040b7, 0x0000a023});
    assert(vm.run(2) == State::OutOfBounds && vm.pc() == 4);
    program({0x000040b7, 0x00008067});
    assert(vm.run(3) == State::OutOfBounds && vm.pc() == 16384);
    program({0x00202083});
    assert(vm.run(1) == State::Misaligned);
    program({0x002000ef});
    assert(vm.run(1) == State::Misaligned && vm.reg(1) == 0);
    puts("PASS C3VM: arithmetic, branches, jumps, budget, RAM, faults, reload");
}
