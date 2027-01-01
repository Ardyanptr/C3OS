#pragma once
#include <stdint.h>
#include <string.h>

struct Chip8Core {
    uint8_t memory[4096], V[16], keypad[16], display[64][32];
    uint16_t I, pc, stack[16];
    uint8_t sp, delayTimer, soundTimer;
    bool drawFlag, fault, waiting;
    uint32_t cpuPhase, timerPhase, seed;

    void reset(uint32_t now) {
        memset(this, 0, sizeof(*this));
        pc = 0x200;
        seed = now | 1;
        drawFlag = true;
        uint8_t chip8_fontset[80] = {
            0xF0, 0x90, 0x90, 0x90, 0xF0,  // 0
            0x20, 0x60, 0x20, 0x20, 0x70,  // 1
            0xF0, 0x10, 0xF0, 0x80, 0xF0,  // 2
            0xF0, 0x10, 0xF0, 0x10, 0xF0,  // 3
            0x90, 0x90, 0xF0, 0x10, 0x10,  // 4
            0xF0, 0x80, 0xF0, 0x10, 0xF0,  // 5
            0xF0, 0x80, 0xF0, 0x90, 0xF0,  // 6
            0xF0, 0x10, 0x20, 0x40, 0x40,  // 7
            0xF0, 0x90, 0xF0, 0x90, 0xF0,  // 8
            0xF0, 0x90, 0xF0, 0x10, 0xF0,  // 9
            0xA0, 0xF0, 0xA0, 0xA0, 0xA0,  // A
            0xE0, 0x90, 0xE0, 0x90, 0xE0,  // B
            0xF0, 0x80, 0x80, 0x80, 0xF0,  // C
            0xE0, 0x90, 0x90, 0x90, 0xE0,  // D
            0xF0, 0x80, 0xF0, 0x80, 0xF0,  // E
            0xF0, 0x80, 0xF0, 0x80, 0x80   // F
        };
        memcpy(memory, chip8_fontset, sizeof(chip8_fontset));


    }

    uint8_t randomByte() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed >> 24;
    }

    void advance(uint32_t us, uint16_t keys) {
        for (int i=0; i<16; ++i) keypad[i] = (keys >> i) & 1;
        if (us > 50000) us = 50000;
        timerPhase += us * 60;
        while (timerPhase >= 1000000) {
            timerPhase -= 1000000;
            if (delayTimer) --delayTimer;
            if (soundTimer) --soundTimer;
        }
        cpuPhase += us * 720;
        waiting = false;
        while (cpuPhase >= 1000000 && !fault && !waiting) {
            cpuPhase -= 1000000;
            if (pc > 4094) { fault = true; break; }
            uint16_t op = (memory[pc] << 8) | memory[pc+1];
            pc += 2;
            executeOpcode(op);
        }
        if (waiting) cpuPhase %= 1000000;
    }

    // SSD1315 page layout, one CHIP-8 pixel occupies a 2x2 square.
    void raster(uint8_t* frame) {
        for (unsigned page=0; page<8; ++page) {
            for (unsigned x=0; x<64; ++x) {
                uint8_t bits = 0;
                for (unsigned y=0; y<4; ++y)
                    if (display[x][page*4+y]) bits |= 3 << (2*y);
                *frame++ = bits;
                *frame++ = bits;
            }
        }
        drawFlag = false;
    }

    void executeOpcode(uint16_t opcode) {
        switch (opcode & 0xF000) {
            case 0x0000:
                if (opcode == 0x00E0) {
                    memset(display, 0, sizeof(display));
                    drawFlag = true;
                } else if (opcode == 0x00EE) {
                    if (sp > 0) {
                        pc = stack[--sp];
                    }
                }
                break;

            case 0x1000:
                pc = opcode & 0x0FFF;
                break;
            case 0x2000:
                if (sp < 16) {
                    stack[sp++] = pc;
                    pc = opcode & 0x0FFF;
                }
                break;
            case 0x3000:
                if (V[(opcode & 0x0F00) >> 8] == (opcode & 0x00FF)) pc += 2;
                break;
            case 0x4000:
                if (V[(opcode & 0x0F00) >> 8] != (opcode & 0x00FF)) pc += 2;
                break;
            case 0x5000:
                if ((opcode & 0x000F) == 0) {
                    if (V[(opcode & 0x0F00) >> 8] == V[(opcode & 0x00F0) >> 4]) pc += 2;
                }
                break;
            case 0x6000:
                V[(opcode & 0x0F00) >> 8] = opcode & 0x00FF;
                break;
            case 0x7000:
                V[(opcode & 0x0F00) >> 8] += opcode & 0x00FF;
                break;
            case 0x8000:
                executeArithmetic(opcode);
                break;
            case 0x9000:
                if ((opcode & 0x000F) == 0) {
                    if (V[(opcode & 0x0F00) >> 8] != V[(opcode & 0x00F0) >> 4]) pc += 2;
                }
                break;
            case 0xA000:
                I = opcode & 0x0FFF;
                break;
            case 0xB000:
                pc = (opcode & 0x0FFF) + V[0];
                break;
            case 0xC000:
                V[(opcode & 0x0F00) >> 8] = (randomByte() & 0xFF) & (opcode & 0x00FF);
                break;
            case 0xD000:
                executeDraw(opcode);
                break;
            case 0xE000:
                executeKeypad(opcode);
                break;
            case 0xF000:
                executeMemory(opcode);
                break;

            default:
                fault = true;
                break;
        }
    }

    void executeArithmetic(uint16_t opcode) {
        uint8_t x = (opcode & 0x0F00) >> 8;
        uint8_t y = (opcode & 0x00F0) >> 4;
        uint8_t mode = opcode & 0x000F;

        const uint8_t a = V[x], b = V[y];

        switch (mode) {
            case 0:
                V[x] = V[y];
                break;
            case 1:
                V[x] |= V[y];
                break;
            case 2:
                V[x] &= V[y];
                break;
            case 3:
                V[x] ^= V[y];
                break;
            case 4:
                V[x] = a + b;
                V[15] = a + b > 255;
                break;
            case 5:
                V[x] = a - b;
                V[15] = a >= b;
                break;
            case 6:
                V[x] = b >> 1;
                V[15] = b & 1;
                break;
            case 7:
                V[x] = b - a;
                V[15] = b >= a;
                break;
            case 0xE:
                V[x] = b << 1;
                V[15] = b >> 7;
                break;
        }
    }

    void executeKeypad(uint16_t opcode) {
        uint8_t x = (opcode & 0x0F00) >> 8;
        uint8_t mode = opcode & 0x00FF;
        uint8_t key = V[x] & 0xF;

        if (mode == 0x9E) {
            if (keypad[key]) pc += 2;
        } else if (mode == 0xA1) {
            if (!keypad[key]) pc += 2;
        }
    }

    void executeMemory(uint16_t opcode) {
        uint8_t x = (opcode & 0x0F00) >> 8;
        uint8_t mode = opcode & 0x00FF;

        if (I >= 4096) I &= 0xFFF;

        switch (mode) {
            case 0x07:
                V[x] = delayTimer;
                break;
            case 0x15:
                delayTimer = V[x];
                break;
            case 0x18:
                soundTimer = V[x];
                break;
            case 0x1E:
                I += V[x];
                break;
            case 0x29:
                I = (V[x] & 0xF) * 5;
                break;
            case 0x33:
                if (I + 2 < 4096) {
                    memory[I] = V[x] / 100;
                    memory[I + 1] = (V[x] / 10) % 10;
                    memory[I + 2] = V[x] % 10;
                }
                break;
            case 0x55:
                for (int i = 0; i <= x && I + i < 4096; i++) {
                    memory[I + i] = V[i];
                }
                break;
            case 0x65:
                for (int i = 0; i <= x && I + i < 4096; i++) {
                    V[i] = memory[I + i];
                }
                break;
            case 0x0A: {
                bool pressed = false;
                for (int i = 0; i < 16; i++) {
                    if (keypad[i]) {
                        V[x] = i;
                        pressed = true;
                        break;
                    }
                }
                if (!pressed) { pc -= 2; waiting = true; }
            } break;
        }
    }

    void executeDraw(uint16_t opcode) {
        uint8_t x = V[(opcode & 0x0F00) >> 8] % 64;
        uint8_t y = V[(opcode & 0x00F0) >> 4] % 32;
        uint8_t height = opcode & 0x000F;

        if (I + height > 4096) return;

        V[0xF] = 0;

        for (int row = 0; row < height; row++) {
            uint8_t spriteByte = memory[I + row];
            uint8_t yPos = (y + row) % 32;

            for (int col = 0; col < 8; col++) {
                if (spriteByte & (0x80 >> col)) {
                    uint8_t xPos = (x + col) % 64;

                    if (display[xPos][yPos] == 1) V[0xF] = 1;
                    display[xPos][yPos] ^= 1;
                }
            }
        }

        drawFlag = true;
    }
};
