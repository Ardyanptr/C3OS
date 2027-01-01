#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace EC {
constexpr uint8_t Address = 0x42, Hello = 0xc3, Pulse = 0xc4, Get = 0xc5, Put = 0xc6, Version = 1;
constexpr uint32_t KiB = 1024, Capacity = 128 * KiB, FusionSize = 64 * KiB, PrismBase = FusionSize,
                   PrismSize = 32 * KiB, HistoryBase = 96 * KiB, HistorySize = 16 * KiB,
                   Scratch = 112 * KiB;
constexpr uint8_t Payload = 12;
enum class Stage : uint8_t {
    Init = 1,
    NVRAM,
    TPM,
    Filesystem,
    Security,
    BootMenu,
    Services,
    Desktop,
    Recovery,
    Console,
    LightSleep,
    DeepSleep,
    Fault
};
inline const char* label(Stage s) {
    const char* names[] = {"WAIT",     "INIT",        "NVRAM",      "C3TPM",   "FILESYSTEM",
                           "SECURITY", "BOOT MENU",   "SERVICES",   "DESKTOP", "RECOVERY",
                           "C3-DOS",   "LIGHT SLEEP", "DEEP SLEEP", "FAULT"};
    unsigned i = (unsigned)s;
    return i < sizeof(names) / sizeof(names[0]) ? names[i] : "UNKNOWN";
}
inline uint8_t crc(const void* data, size_t n) {
    auto p = (const uint8_t*)data;
    uint8_t x = 0;
    while (n--) {
        x ^= *p++;
        for (int j = 0; j < 8; j++) x = (x & 128) ? (x << 1) ^ 7 : x << 1;
    }
    return x;
}
struct __attribute__((packed)) Report {
    uint8_t op = Pulse, version = Version;
    Stage stage = Stage::Init;
    uint8_t tpm = 255;
    uint32_t session = 0, uptime = 0, heap = 0;
    uint16_t tasks = 0, mhz = 0;
    uint8_t running = 0, reset = 0, checksum = 0;
};
struct __attribute__((packed)) Request {
    uint8_t op, seq;
    uint32_t offset;
    uint8_t length;
    uint8_t data[Payload];
    uint8_t checksum;
};
struct Reply {
    uint8_t op, seq, length, data[Payload], checksum;
};
static_assert(sizeof(Report) == 23 && sizeof(Request) == 20 && sizeof(Reply) == 16,
              "C3EC frame size");
template <class T>
inline void seal(T& frame) {
    frame.checksum = crc(&frame, sizeof(T) - 1);
}
template <class T>
inline bool valid(const T& frame) {
    return frame.checksum == crc(&frame, sizeof(T) - 1);
}
inline bool range(uint32_t offset, size_t n) {
    return n && offset < Capacity && n <= Capacity - offset &&
           (offset + n <= HistoryBase || offset >= Scratch);
}
inline bool process(uint8_t* ram, const Request& q, Reply& r) {
    r = {};
    if (!valid(q) || (q.op != Put && q.op != Get) || q.length > Payload ||
        !range(q.offset, q.length))
        return false;
    r.op = q.op;
    r.seq = q.seq;
    r.length = q.length;
    if (q.op == Put) memcpy(ram + q.offset, q.data, q.length);
    memcpy(r.data, ram + q.offset, q.length);
    seal(r);
    return true;
}
struct Supervisor {
    Report last{};
    uint32_t seen = 0, window = 0, boots = 0, entered = 0;
    bool linked = false, loop = false;
    bool accept(const Report& r, uint32_t now) {
        if (r.op != Pulse || r.version != Version || !valid(r) || r.stage < Stage::Init ||
            r.stage > Stage::Fault)
            return false;
        bool fresh = !linked || r.session != last.session;
        if (!linked || now - window >= 60000) {
            window = now;
            boots = 0;
            loop = false;
        }
        if (fresh) loop = ++boots >= 3;
        if (fresh || last.stage != r.stage) entered = now;
        last = r;
        seen = now;
        linked = true;
        return true;
    }
    bool bootSlow(uint32_t now) const {
        return linked &&
               (last.stage == Stage::Init || last.stage == Stage::NVRAM ||
                last.stage == Stage::Security || last.stage == Stage::Filesystem ||
                last.stage == Stage::Services) &&
               now - entered > 30000;
    }
    bool timeout(uint32_t now) const {
        return linked && last.stage != Stage::LightSleep && last.stage != Stage::DeepSleep &&
               now - seen > 3500;
    }
};
}  // namespace EC
