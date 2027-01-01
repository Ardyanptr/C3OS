#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace NVRAM {
constexpr uint32_t Capacity = 32768;
enum Region : uint8_t { Legacy, Header, Identity, Policy, PCR, Sealed, Auth, System, Recovery, Reserved, Count };
struct Partition { uint16_t start, length; };
struct Layout {
    Partition entries[Count];
    bool valid() const {
        uint32_t next = 0;
        for (const auto& p : entries) {
            if (p.start != next || p.length < 256 || p.length % 128) return false;
            next += p.length;
        }
        return next == Capacity && entries[Legacy].length == 4096 &&
               entries[Header].length == 512;
    }
    bool contains(Region r, uint32_t off, uint32_t size) const {
        return r < Count && size && off < entries[r].length && size <= entries[r].length - off;
    }
};
constexpr Layout Default = {{{0,4096},{4096,512},{4608,512},{5120,4096},
    {9216,2048},{11264,8192},{19456,2048},{21504,4096},{25600,4096},{29696,3072}}};

inline uint32_t crc32(const void* data, size_t len) {
    const auto* p = static_cast<const uint8_t*>(data);
    uint32_t value = ~0u;
    while (len--) {
        value ^= *p++;
        for (int bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
    }
    return ~value;
}

constexpr uint32_t Magic = 0x4d543343;
struct Record {
    uint32_t magic, generation;
    uint8_t version, region, length, flags;
    uint8_t data[80];
    uint32_t checksum;
    uint8_t tag[32];
};
static_assert(sizeof(Record) == 128, "Two AT24C256 pages per record");
inline bool valid(const Record& r, Region id) {
    return r.magic == Magic && r.version == 1 && r.region == id && r.generation &&
           r.length && r.length <= sizeof(r.data) && r.checksum == crc32(&r, offsetof(Record, checksum));
}
inline uint16_t pageChunk(uint16_t address, uint16_t left) {
    uint16_t room = 64 - (address % 64);
    return left < room ? left : room;
}
}
