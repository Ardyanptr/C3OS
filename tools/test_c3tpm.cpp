// Host-only fault injection. The fake MAC tests record handling, not cryptography.
#include <cassert>
#include <cstdio>
#include "system16/nvram/Store.h"
using namespace NVRAM;

struct FakeMac : C3TPM::CryptoProvider {
    uint8_t key = 17;
    bool hardwareBacked() const override { return false; }
    bool mac(const void* p, size_t n, uint8_t out[32]) const override {
        uint32_t crc = crc32(p, n) ^ key;
        for (int i = 0; i < 8; ++i) memcpy(out + 4 * i, &crc, 4);
        return true;
    }
};
struct FakeChip : Media {
    uint8_t bytes[Capacity];
    int left = 1000000, written = 0;
    bool readable = true;
    FakeChip() { memset(bytes, 255, sizeof(bytes)); }
    bool read(uint16_t a, uint8_t* out, size_t n) override {
        if (!readable || a + n > Capacity) return false;
        memcpy(out, bytes + a, n);
        return true;
    }
    bool write(uint16_t a, const uint8_t* p, size_t n) override {
        assert(a + n <= Capacity);
        while (n--) {
            if (!left) return false;
            --left;
            bytes[a++] = *p++;
            ++written;
        }
        return true;
    }
};
int main() {
    assert(Default.valid());
    assert(crc32("123456789", 9) == 0xcbf43926);
    for (int i = 0; i < Count; ++i) {
        const auto id = (Region)i;
        auto p = Default.entries[i];
        assert(Default.contains(id, 0, p.length));
        assert(!Default.contains(id, p.length - 1, 2));
        assert(!Default.contains(id, UINT32_MAX, 1));
    }
    for (int a = 0; a < 32768; ++a)
        for (int n = 1; n <= 128; ++n) {
            int k = pageChunk(a, n);
            assert(k > 0 && k <= n && a / 64 == (a + k - 1) / 64);
        }
    FakeChip initial;
    FakeMac mac;
    Store store(initial, mac);
    Record r{};
    uint32_t value = 1;
    assert(!store.commit(Legacy, &value, 4));
    assert(!store.commit(Count, &value, 4, true));
    assert(!store.commit(Legacy, &value, 4, true));
    assert(!store.commit(Header, &value, 81));
    assert(store.latest(Header, r) == Result::Missing);
    for (value = 1; value <= 8; value++) assert(store.commit(Header, &value, 4));
    // Header wraps after four records. A torn update must retain generation 8.
    for (int i = 0; i <= 132; ++i) {
        auto chip = initial;
        chip.left = i;
        Store s(chip, mac);
        assert(s.commit(Header, &value, 4) == (i == 132));
        Store reboot(chip, mac);
        assert(reboot.latest(Header, r) == Result::Ok);
        assert(r.generation == (i == 132 ? 9u : 8u));
        assert(!memcmp(chip.bytes, initial.bytes, 4096));
        assert(!memcmp(chip.bytes + 4608, initial.bytes + 4608, Capacity - 4608));
    }
    value = 8;
    int old = initial.written;
    assert(store.commit(Header, &value, 4) && initial.written == old);
    initial.bytes[4096 + 3 * 128 + 100] ^= 1;
    assert(store.latest(Header, r) == Result::Ok && r.generation == 7);
    mac.key++;
    assert(store.latest(Header, r) == Result::Damaged);
    assert(!store.commit(Header, &value, 4));
    initial.readable = false;
    assert(store.latest(Header, r) == Result::IoError);
    assert(!store.commit(Header, &value, 4, true));
    store.layout.entries[System].start--;
    assert(!store.layout.valid() && !store.commit(System, &value, 4, true));
    FakeChip provision;
    Store setup(provision, mac);
    assert(setup.commit(Header, &Default, sizeof(Default), true));
    assert(setup.commit(Header, &Default, sizeof(Default), true));
    for (int cut = 0; cut <= 132; cut++) {
        FakeChip interrupted = provision;
        interrupted.left = cut;
        Store first(interrupted, mac);
        first.commit(Header, &Default, sizeof(Default), true);
        interrupted.left = 512;
        Store resume(interrupted, mac);
        assert(resume.commit(Header, &Default, sizeof(Default), true));
        assert(resume.commit(Header, &Default, sizeof(Default), true));
        assert(resume.latest(Header, r) == Result::Ok &&
               !memcmp(&Default, r.data, sizeof(Default)));
        assert(!memcmp(interrupted.bytes + 4352, initial.bytes + 512, 256));
    }
    puts("PASS: repeated enrollment after 133 interruptions");
    puts("PASS: partitions, page offsets, 133 power cuts, ring wrap, cache, MAC, I/O failure");
}
