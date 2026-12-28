#pragma once
#include "Layout.h"
#include "system16/security/tpm/C3TPM.h"

namespace NVRAM {
enum class Result { Ok, Missing, Damaged, IoError };
struct Media {
    virtual bool read(uint16_t addr, uint8_t* out, size_t n) = 0;
    virtual bool write(uint16_t addr, const uint8_t* in, size_t n) = 0;
};
class Store {
    Media& media;
    const C3TPM::CryptoProvider& crypto;
    bool authentic(const Record& r, Region id) const {
        uint8_t tag[32];
        if (!valid(r, id) || !crypto.mac(&r, offsetof(Record, tag), tag)) return false;
        uint8_t diff = 0;
        for (unsigned i = 0; i < 32; ++i) diff |= tag[i] ^ r.tag[i];
        return !diff;
    }

   public:
    Layout layout = Default;
    Store(Media& m, const C3TPM::CryptoProvider& c) : media(m), crypto(c) {}
    Result latest(Region id, Record& best, int* index = nullptr) {
        if (!layout.valid() || id >= Count || id == Legacy) return Result::Damaged;
        Partition p = layout.entries[id];
        int winner = -1;
        bool dirty = false;
        for (unsigned i = 0; i < p.length / sizeof(Record); ++i) {
            Record r;
            if (!media.read(p.start + i * sizeof(r), (uint8_t*)&r, sizeof(r)))
                return Result::IoError;
            if (!authentic(r, id)) {
                auto raw = reinterpret_cast<const uint8_t*>(&r);
                for (size_t k = 0; k < sizeof(r); ++k)
                    if (raw[k] != 255) {
                        dirty = true;
                        break;
                    }
                continue;
            }
            if (winner < 0 || int32_t(r.generation - best.generation) > 0) {
                best = r;
                winner = i;
            }
        }
        if (index) *index = winner;
        return winner >= 0 ? Result::Ok : dirty ? Result::Damaged : Result::Missing;
    }
    bool commit(Region id, const void* data, size_t n, bool enroll = false) {
        if (!layout.valid() || id >= Count || id == Legacy || !data || !n ||
            n > sizeof(Record::data))
            return false;
        Record old{};
        int index = -1;
        auto result = latest(id, old, &index);
        if (result == Result::IoError || (result == Result::Damaged && !enroll)) return false;
        if (result == Result::Ok && old.length == n && !memcmp(old.data, data, n) && !enroll)
            return true;
        auto p = layout.entries[id];
        uint16_t addr =
            p.start + ((index + 1) % (enroll ? 2 : p.length / sizeof(Record))) * sizeof(Record);
        Record next{};
        next.magic = Magic;
        next.generation = old.generation + 1;
        if (!next.generation) next.generation = 1;
        next.version = 1;
        next.region = id;
        next.length = n;
        memcpy(next.data, data, n);
        next.checksum = crc32(&next, offsetof(Record, checksum));
        if (!crypto.mac(&next, offsetof(Record, tag), next.tag)) return false;
        // Publish the magic only after both pages have been written.
        uint32_t zero = 0;
        auto raw = reinterpret_cast<const uint8_t*>(&next);
        Record verify;
        return media.write(addr, (uint8_t*)&zero, 4) &&
               media.write(addr + 4, raw + 4, sizeof(next) - 4) && media.write(addr, raw, 4) &&
               media.read(addr, (uint8_t*)&verify, sizeof(verify)) &&
               !memcmp(&verify, &next, sizeof(next));
    }
};
}  // namespace NVRAM
