#include "../src/Chip8Core.h"
#include <cassert>
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    Chip8Core cpu;
    cpu.reset(1);
    cpu.memory[512] = 0xf3;
    cpu.memory[513] = 0x0a;
    cpu.delayTimer = 120;
    for (int i=0;i<200;i++) cpu.advance(5000,0);
    assert(cpu.waiting && !cpu.fault && cpu.pc == 512 && cpu.delayTimer == 60);
    cpu.advance(1500, 1u<<13);
    assert(cpu.V[3] == 13 && cpu.pc == 514);
    cpu.executeOpcode(0xe39e);
    assert(cpu.pc == 516);
    cpu.executeOpcode(0xe3a1);
    assert(cpu.pc == 516);
    cpu.advance(0,0);
    cpu.executeOpcode(0xe3a1);
    assert(cpu.pc == 518);
    cpu.reset(8);
    cpu.I = 100;
    cpu.memory[100] = 0x81;
    cpu.V[1] = 63;
    cpu.V[2] = 31;
    cpu.executeOpcode(0xd121);
    uint8_t pixels[1024];
    cpu.raster(pixels);
    assert(pixels[1023]==192 && pixels[1022]==192 && pixels[7*128+12]==192);
    cpu.executeOpcode(0xd121);
    assert(cpu.V[15]==1);
    cpu.raster(pixels);
    for (auto b : pixels) assert(b==0);
    puts("Input, timers, collision, wrapping and OLED layout passed");
    for (int i=1;i<argc;i++) {
        cpu.reset(3);
        std::ifstream file(argv[i],std::ios::binary);
        file.read((char*)cpu.memory+512,3584);
        assert(file.gcount()>=2);
        unsigned draws=0;
        for(int n=0;n<3000;n++) {
            cpu.advance(7500, n%80<32 ? 1u<<((n/80)%16) : 0);
            if(cpu.drawFlag) { cpu.raster(pixels); ++draws; }
            assert(!cpu.fault);
        }
        printf("%s : %u raster updates\n",argv[i],draws);
    }
}
