#include "Chip8.h"
#include "config/config.h"
#include "component/rp2040link.h"
#include "component/process_manager.h"
#include "system16/Desk.h"
#include "system16/DeskTasks.h"
#include "../../../../shared/ChipLink.h"
#include "../../../../shared/GPUProtocol.h"
#include <LittleFS.h>
#include <algorithm>
#include <atomic>
#include <vector>

namespace {
using namespace ChipLink;
std::atomic<bool> playing{false};
struct GameScope {
    GameScope() { playing = true; }
    ~GameScope() { playing = false; }
};
constexpr uint8_t pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};

bool stopRequested() {
    auto proc = ProcessManager::instance().currentProcess();
    return proc && proc->state == PROC_STOPPING;
}

unsigned buttons() {
    if (stopRequested()) return 8;
    unsigned mask = 0;
    for (unsigned i=0; i<4; ++i)
        if (!digitalRead(pins[i]) || deskPressed(pins[i])) mask |= 1u<<i;
    return mask;
}

void releaseKeys() {
    do { delay(8); } while (!stopRequested() && buttons());
}

void title(const char* name) {
    display.clearBuffer();
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(1, 8, name);
    display.drawHLine(0, 11, 128);
}

void message(const char* text) {
    title("CHIP-8  /  Pico");
    display.drawStr(1, 34, text);
    display.sendBuffer();
}

struct Bus : RP2040Link::BusLock {
    uint32_t hz = 0;
    Bus() {
        if (held) {
            hz = Wire.getClock();
            if (hz != 400000) Wire.setClock(400000);
        }
    }
    ~Bus() { if (hz && hz != 400000) Wire.setClock(hz); }

    bool send(const uint8_t* data, size_t n) {
        if (!held) return false;
        Wire.beginTransmission(RP2040_I2C_ADDR);
        size_t count = Wire.write(data, n);
        auto result = Wire.endTransmission();
        return !result && count == n;
    }

    const char* failure = "Pico I2C timeout";

    // Only repeat read-only queries. A missing ACK on Load or Play does
    // not mean that Pico failed to execute it.
    template<size_t N, size_t M>
    bool query(const uint8_t (&cmd)[N], uint8_t (&out)[M], unsigned settle) {
        if (!held) return false;
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            if (attempt) delayMicroseconds(300);
            if (!send(cmd, N)) continue;
            delayMicroseconds(settle);
            if (Wire.requestFrom(uint8_t(RP2040_I2C_ADDR), uint8_t(M)) != M) continue;
            if (Wire.available() < int(M)) continue;
            for (auto& v : out) v = Wire.read();
            if (cmd[1] == FrameBlock || out[0] == Tag) return true;
        }
        return false;
    }

    bool readFrame(int& sequence, uint8_t* pixels, bool& changed) {
        const uint8_t cmdInfo[] = {Tag, FrameInfo};
        uint8_t info[InfoBytes];
        for (int attempt = 0; attempt < 10; ++attempt) {
            delayMicroseconds(200);
            if (!query(cmdInfo, info, 150)) return false;
            if (info[1] != Loading) break;
        }
        if (info[1] != Running) {
            if (info[1] == Error) failure = "CHIP-8 CPU fault";
            if (info[1] == Idle) failure = "Pico session lost";
            if (info[1] == Loading) failure = "Pico busy";
            return false;
        }
        if (sequence == info[2]) return true;
        // A delta is valid only against the preceding verified snapshot.
        const bool consecutive = sequence >= 0 && uint8_t(sequence + 1) == info[2];
        const uint16_t mask = consecutive ? uint16_t(info[5] | (info[6] << 8)) : 0xffff;
        for (uint8_t i = 0; i < FrameBytes / BlockSize; ++i) {
            if (!(mask & (1u << i))) continue;
            const uint8_t cmd[] = {Tag, FrameBlock, i};
            uint8_t block[BlockSize];
            if (!query(cmd, block, 100)) return false;
            memcpy(pixels + i * BlockSize, block, BlockSize);
        }
        // Leave the previous frame visible and retry on the next tick.
        if (GPUProto::crc16(pixels, FrameBytes) != (info[3] | info[4] << 8)) {
            failure = "Frame CRC failed";
            sequence = -1;
            return false;
        }
        sequence = info[2];
        changed = true;
        return true;
    }

    bool check(int expected, int bytes) {
        const uint8_t cmd[] = {Tag, Status};
        uint8_t r[5];
        for (unsigned attempt = 0; attempt < 10; ++attempt) {
            if (attempt) delay(1);
            if (!query(cmd, r, 180)) return false;
            if (r[1] != Version) {
                failure = "Need Pico ChipLink v3";
                return false;
            }
            if (expected < 0 || (r[2] == expected && (r[3] | (r[4]<<8)) == bytes))
                return true;
        }
        failure = "ROM offset mismatch";
        return false;
    }
};

const char* upload(File& rom) {
    const uint8_t begin[] = {Tag, Begin, uint8_t(u8x8_GetI2CAddress(display.getU8x8()) >> 1)};
    {
        Bus bus;
        if (!bus.check(-1, 0) || !bus.send(begin, sizeof begin)) return bus.failure;
        delay(3);
        if (!bus.check(Loading, 0)) return bus.failure;
    }
    for (unsigned pos=0; pos<rom.size();) {
        uint8_t packet[Chunk+4] = {Tag, Load, uint8_t(pos), uint8_t(pos>>8)};
        unsigned len = std::min(unsigned(Chunk), unsigned(rom.size()-pos));
        if (rom.read(packet+4, len) != len) return "ROM read failed";
        Bus bus;
        // Check the accepted offset even when endTransmission lost its ACK.
        bus.send(packet, len+4);
        pos += len;
        delay(2);
        if (!bus.check(Loading, pos)) return bus.failure;
    }
    return nullptr;
}

bool controls(const String& name, uint8_t* map) {
    // Four physical buttons, with an optional OK+Action chord for the fifth key.
    if (name.equalsIgnoreCase("Tetris.ch8")) {
        map[2]=5; map[3]=7;
    } else if (name.equalsIgnoreCase("Airplane.ch8")) {
        map[2]=8;
    } else if (name.equalsIgnoreCase("AstroDodge.ch8")) {
        map[2]=2; map[3]=8;
    }
    releaseKeys();
    unsigned cursor = 0;
    for (;;) {
        title(name.c_str());
        display.drawStr(2, 23, "     UP  DN  OK  ACT");
        char line[32];
        snprintf(line, sizeof line, "%c    %X   %X   %X   %X", cursor ? ' ' : '>', map[0],map[1],map[2],map[3]);
        display.drawStr(2, 33, line);
        if (cursor) display.drawHLine(27+20*(cursor-1), 35, 5);
        display.drawStr(2, 47, cursor ? "OK:Change  ACT:Back" : "OK:Play   DN:Edit keys");
        display.drawStr(2, 61, "OK+ACT:5  Hold ACT:Exit");
        display.sendBuffer();
        unsigned b;
        while (!(b=buttons())) delay(5);
        releaseKeys();
        if (b&8) {
            if (!cursor) return false;
            cursor = 0;
            continue;
        }
        if (b&2) cursor = (cursor+1)%5;
        if (b&1) cursor = (cursor+4)%5;
        if (b&4) {
            if (!cursor) return true;
            map[cursor-1] = (map[cursor-1]+1)&15;
        }
    }
}
}

bool chip8OwnsAction() { return playing.load(); }

void playChip8(const char* path) {
    GameScope scope;
    DeskProgram program(path);
    String name(path);
    name = name.substring(name.lastIndexOf('/')+1);
    uint8_t map[] = {4,6,5,8};
    if (!controls(name, map)) return;
    File rom = LittleFS.open(path, "r");
    if (!rom || rom.size()<2 || rom.size()>ChipLink::MaxROM) {
        message("ROM must be 2-3584 bytes");
        delay(1400);
        return;
    }
    display.clearBuffer();
    display.sendBuffer();
    int sequence = -1;
    static uint8_t pixels[FrameBytes];
    const char* failure = upload(rom);
    // Restart with Begin rather than replaying a possibly accepted chunk.
    for (int retry = 0; failure && retry < 2 && !stopRequested(); ++retry) {
        delay(40);
        if (!rom.seek(0)) break;
        failure = upload(rom);
    }
    bool ok = !failure;
    uint32_t lastGood = millis();
    rom.close();
    uint32_t held = 0;
    const int foreground = ProcessManager::instance().getForegroundId();
    while (ok && !stopRequested() && ProcessManager::instance().getForegroundId() == foreground) {
        unsigned b = buttons();
        if (b == 8) {
            if (!held) held = millis();
            if (millis()-held > 750) break;
        } else held = 0;
        uint16_t keys = 0;
        for (int i=0; i<4; ++i) if (b & (1<<i)) keys |= 1u << map[i];
        if ((b&12)==12) keys = 1u<<5;
        const uint8_t frame[] = {Tag, Play, uint8_t(keys), uint8_t(keys>>8)};
        bool changed = false;
        {
            Bus bus;
            const bool received = bus.send(frame, sizeof frame) &&
                                  bus.readFrame(sequence, pixels, changed);
            if (received) {
                lastGood = millis();
                failure = nullptr;
            } else {
                // A partial delta may have modified pixels. Fetch a complete
                // snapshot next time and keep the verified OLED image visible.
                sequence = -1;
                failure = bus.failure;
                ok = millis() - lastGood < 1200;
            }
        }
        if (changed && !stopRequested() && ProcessManager::instance().getForegroundId() == foreground) {
            uint8_t* dst = display.getBufferPtr();
            for (unsigned page = 0; page < 8; ++page)
                for (unsigned x = 0; x < 64; ++x) {
                    uint8_t bits = pixels[(page / 2) * 64 + x] >> ((page & 1) * 4);
                    uint8_t expanded = 0;
                    for (unsigned y = 0; y < 4; ++y)
                        if (bits & (1 << y)) expanded |= 3 << (2 * y);
                    *dst++ = expanded;
                    *dst++ = expanded;
                }
            display.sendChangedBuffer();
        }
        delay(failure ? 12 : 1);
    }
    {
        Bus bus;
        const uint8_t stop[] = {Tag, Stop};
        bus.send(stop, sizeof stop);
    }
    if (!ok && !stopRequested()) { message(failure); delay(1800); }
    releaseKeys();
    display.clearBuffer();
    display.sendBuffer();
}

void runChip8() {
    std::vector<String> roms;
    for (const char* base : {"/Game", "/chip8", "/roms", "/"}) {
        if (!LittleFS.exists(base)) continue;
        File dir = LittleFS.open(base);
        if (!dir || !dir.isDirectory()) continue;
        while (File entry = dir.openNextFile()) {
            String path(entry.path());
            String ext = path;
            ext.toLowerCase();
            if (!entry.isDirectory() && ext.endsWith(".ch8")) roms.push_back(path);
        }
    }
    if (roms.empty()) { message("Add .ch8 to /Game"); delay(1800); return; }
    std::sort(roms.begin(), roms.end());
    unsigned pos = 0;
    releaseKeys();
    for (;;) {
        char line[28];
        snprintf(line, sizeof line, "CHIP-8   Pico    %u/%u", pos+1, unsigned(roms.size()));
        title(line);
        for (unsigned i=pos/4*4; i<roms.size() && i<pos/4*4+4; ++i) {
            String label = roms[i].substring(roms[i].lastIndexOf('/')+1);
            display.drawStr(1, 21+10*(i%4), i==pos ? ">" : " ");
            display.drawStr(10, 21+10*(i%4), label.c_str());
        }
        display.drawStr(1, 63, "OK:Select    ACT:Back");
        display.sendBuffer();
        unsigned b;
        while (!(b=buttons())) delay(6);
        releaseKeys();
        if (b&8) return;
        if (b&1) pos = (pos+roms.size()-1)%roms.size();
        if (b&2) pos = (pos+1)%roms.size();
        if (b&4) playChip8(roms[pos].c_str());
    }
}
