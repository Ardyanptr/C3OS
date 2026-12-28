#include "Session.h"
#include "system16/nvram/Store.h"
#include "system16/AT24C256_EEPROM.h"
#include "app/Essential/Settings.h"
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <nvs.h>
#include <mbedtls/md.h>
#include <memory>
extern "C" {
#include <bootloader_random.h>
}
extern AT24C256 eep;
extern uint8_t crc8(uint8_t*, uint8_t);

namespace {
using namespace NVRAM;
using C3TPM::State;
State current = State::Locked;
constexpr uint32_t Format = 0x31504d54;
constexpr const char* backup = "/c3tpm-pre-v1.bin";
struct Anchor {
    uint32_t format;
    uint8_t key[32], id[16], backupTag[32], complete;
    uint8_t padding[3];
    uint32_t crc;
};
Anchor anchor{};
bool existing = false, available = false, compatible = false, logSafe = false;
bool missingOnDev = false;
char device[33] = {};
SemaphoreHandle_t storageMutex = nullptr;
struct Guard {
    bool held = storageMutex && xSemaphoreTake(storageMutex, pdMS_TO_TICKS(500)) == pdTRUE;
    ~Guard() {
        if (held) xSemaphoreGive(storageMutex);
    }
};
struct EepromMedia final : Media {
    bool read(uint16_t a, uint8_t* d, size_t n) override {
        return n <= Capacity && eep.readBlock(a, d, n);
    }
    bool write(uint16_t a, const uint8_t* d, size_t n) override {
        return n <= Capacity && eep.writeBlock(a, d, n);
    }
} media;

struct SoftwareProvider final : C3TPM::CryptoProvider {
    bool hardwareBacked() const override { return false; }
    bool mac(const void* bytes, size_t size, uint8_t out[32]) const override {
        auto md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        return md && !mbedtls_md_hmac(md, anchor.key, sizeof(anchor.key),
                                      static_cast<const uint8_t*>(bytes), size, out);
    }
} software;
Store store(media, software);

bool selfTest() {
    // RFC 4231, case 1.
    const uint8_t expected[32] = {0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53, 0x5c, 0xa8, 0xaf,
                                  0xce, 0xaf, 0x0b, 0xf1, 0x2b, 0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83,
                                  0x3d, 0xa7, 0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7};
    uint8_t key[20], out[32];
    memset(key, 0x0b, sizeof(key));
    auto md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    return md && !mbedtls_md_hmac(md, key, sizeof(key), (const uint8_t*)"Hi There", 8, out) &&
           !memcmp(out, expected, sizeof(out)) && Default.valid();
}

// A single NVS blob records intent before the first EEPROM write.
bool persist() {
    nvs_handle_t h;
    if (nvs_open("c3tpm", NVS_READWRITE, &h) != ESP_OK) return false;
    anchor.crc = crc32(&anchor, offsetof(Anchor, crc));
    bool ok = nvs_set_blob(h, "dev1", &anchor, sizeof(anchor)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
bool readAnchor() {
    nvs_handle_t h;
    esp_err_t err = nvs_open("c3tpm", NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK) return false;
    size_t len = sizeof(anchor);
    err = nvs_get_blob(h, "dev1", &anchor, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    existing = true;
    return err == ESP_OK && len == sizeof(anchor) && anchor.format == Format &&
           anchor.complete <= 1 && anchor.crc == crc32(&anchor, offsetof(Anchor, crc));
}
bool blank(const uint8_t* p, size_t n) {
    while (n--)
        if (*p++ != 255) return false;
    return true;
}
uint8_t saved[63];
bool hasSettings = false;
int lastUsed = -1;
bool settingsBlock(uint8_t* p) {
    if (memcmp(p, "1TES", 4) || crc8(p, 63) != p[63]) return false;
    uint8_t sum = 0;
    for (unsigned i = 0; i < sizeof(Settings::Data) - 2; ++i) sum ^= p[i];
    return sum == p[sizeof(Settings::Data) - 2] ||
           (p[sizeof(Settings::Data) - 2] <= 1 &&
            (sum ^ p[sizeof(Settings::Data) - 2]) == p[sizeof(Settings::Data) - 1]);
}
void assess(uint8_t* b, int offset) {
    if (blank(b, 64)) return;
    lastUsed = offset;
    if (settingsBlock(b)) {
        memcpy(saved, b, sizeof(saved));
        hasSettings = true;
    } else if (offset >= 4096)
        compatible = false;
}
bool logAreaCompatible() {
    uint8_t bytes[448];
    if (!media.read(0, bytes, sizeof(bytes))) return false;
    if (blank(bytes, sizeof(bytes))) return true;
    if (memcmp(bytes, "\xc3\x05\x00\x01", 4) || bytes[4] >= 40) return false;
    for (unsigned i = 64; i < sizeof(bytes); i += 64)
        if (settingsBlock(bytes + i)) return false;
    return true;
}
bool scan() {
    compatible = true;
    hasSettings = false;
    lastUsed = -1;
    uint8_t page[64];
    for (unsigned off = 0; off < Capacity; off += 64) {
        if (!media.read(off, page, 64)) return false;
        if (!memcmp(page, &Magic, 4) && off >= 4096) {
            current = State::IntegrityFailed;
            return false;
        }
        assess(page, off);
        if (!(off % 1024)) esp_task_wdt_reset();
    }
    return true;
}
bool restoreMetadata() {
    Record rec{};
    store.layout = Default;
    if (store.latest(Header, rec) != Result::Ok || rec.length != sizeof(Layout)) return false;
    Layout layout;
    memcpy(&layout, rec.data, sizeof(layout));
    if (!layout.valid()) return false;
    store.layout = layout;
    if (store.latest(Identity, rec) != Result::Ok || rec.length != sizeof(anchor.id) ||
        memcmp(rec.data, anchor.id, sizeof(anchor.id)))
        return false;
    if (store.latest(Policy, rec) != Result::Ok || rec.length != sizeof(Format) ||
        memcmp(rec.data, &Format, sizeof(Format)))
        return false;
    Result res = store.latest(System, rec);
    if (res == Result::IoError || res == Result::Damaged ||
        (res == Result::Ok && rec.length != sizeof(saved)))
        return false;
    hasSettings = res == Result::Ok;
    if (hasSettings) memcpy(saved, rec.data, sizeof(saved));
    for (int i = 0; i < 16; ++i) snprintf(device + 2 * i, 3, "%02X", anchor.id[i]);
    return true;
}
bool redundant(Region r, const void* p, size_t n) {
    // During resume the active copy determines which of the two slots is written first.
    return store.commit(r, p, n, true) && store.commit(r, p, n, true);
}

bool enrollmentSlot(unsigned at) {
    for (Region region : {Header, Identity, Policy, System}) {
        const auto start = Default.entries[region].start;
        if (at >= start && at - start < 2 * sizeof(Record)) return true;
    }
    return false;
}

bool snapshot(uint8_t* bytes) {
    if (!existing) {
        for (unsigned i = 0; i < Capacity; i += 256) {
            if (!media.read(i, bytes + i, 256)) return false;
            esp_task_wdt_reset();
        }
        // Reuse an identical snapshot after an interrupted preflight.
        if (!LittleFS.exists(backup)) {
            File out = LittleFS.open(backup, "w");
            if (!out || out.write(bytes, Capacity) != Capacity) return false;
            out.close();
        }
        anchor = {};
        anchor.format = Format;
        bootloader_random_enable();
        esp_fill_random(anchor.key, sizeof(anchor.key));
        esp_fill_random(anchor.id, sizeof(anchor.id));
        bootloader_random_disable();
        if (!software.mac(bytes, Capacity, anchor.backupTag)) return false;
    }
    File in = LittleFS.open(backup);
    uint8_t tag[32];
    if (!in || in.size() != Capacity || in.read(bytes, Capacity) != Capacity ||
        !software.mac(bytes, Capacity, tag) || memcmp(tag, anchor.backupTag, 32))
        return false;
    hasSettings = false;
    compatible = true;
    // Refuse to resume on media whose untouched regions differ from the saved chip.
    for (unsigned i = 0; i < Capacity; i += 64) {
        if (existing && !enrollmentSlot(i)) {
            uint8_t now[64];
            if (!media.read(i, now, 64) || memcmp(bytes + i, now, 64)) return false;
        }
        assess(bytes + i, i);
        if (!(i % 1024)) esp_task_wdt_reset();
    }
    return compatible;
}
}  // namespace

namespace C3TPM {
State state() { return current; }
bool optionalDeviceMissing() { return missingOnDev; }
bool pending() { return existing && !anchor.complete; }
bool isProvisioned() { return existing && anchor.complete && current == State::Ready; }
bool canEnroll() {
    return available && (pending() || (current == State::Unprovisioned && compatible));
}
const char* deviceId() { return isProvisioned() ? device : ""; }
void lock() { current = State::Locked; }

State inspect() {
    current = State::StorageError;
    missingOnDev = false;
    available = existing = logSafe = hasSettings = compatible = false;
    anchor = {};
    if (!storageMutex) storageMutex = xSemaphoreCreateMutex();
    if (!storageMutex || !selfTest() || !readAnchor()) return current;
    uint8_t hdr[64];
    if (!media.read(0, hdr, sizeof(hdr))) {
        missingOnDev = !existing;
        return current;
    }
    if (existing) {
        logSafe = logAreaCompatible();
        if (!anchor.complete) {
            available = true;
            return current = State::Provisioning;
        }
        if (!restoreMetadata()) return current = State::IntegrityFailed;
        available = true;
        return current = State::Ready;
    }
    if (scan()) {
        available = true;
        logSafe = !memcmp(hdr, "\xc3\x05\x00\x01", 4) && logAreaCompatible();
        current = State::Unprovisioned;
    }
    return current;
}

bool enroll() {
    if (!canEnroll()) return false;
    std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[Capacity]);
    if (!bytes || !snapshot(bytes.get())) return false;
    if (!existing) {
        current = State::Provisioning;
        if (!persist()) return false;
        existing = true;
    }
    store.layout = Default;
    if (!redundant(Header, &Default, sizeof(Default)) ||
        !redundant(Identity, anchor.id, sizeof(anchor.id)) ||
        !redundant(Policy, &Format, sizeof(Format)) ||
        (hasSettings && !redundant(System, saved, sizeof(saved))) || !restoreMetadata())
        return false;
    anchor.complete = 1;
    if (!persist()) return false;
    return inspect() == State::Ready;
}
}  // namespace C3TPM

namespace NVRAM {
bool legacyLogAllowed() {
    return available && logSafe && (current == State::Unprovisioned || current == State::Ready);
}
bool loadSettings(uint8_t* data, size_t size) {
    Guard guard;
    if (!guard.held || !available || !data || !hasSettings || size > sizeof(saved)) return false;
    memcpy(data, saved, size);
    return true;
}
bool saveSettings(const uint8_t* data, size_t size) {
    Guard guard;
    if (!guard.held || !available || !data || size != sizeof(Settings::Data)) return false;
    uint8_t b[64];
    memset(b, 255, sizeof(b));
    memcpy(b, data, size);
    if (hasSettings && !memcmp(b, saved, 63)) return true;
    if (current == State::Ready) {
        if (!store.commit(System, b, 63)) return false;
    } else if (current == State::Unprovisioned) {
        int off = lastUsed < 512 ? 512 : lastUsed + 64;
        if (off >= 4096) return false;
        uint8_t copy[64];
        b[63] = crc8(b, 63);
        if (!media.read(off, copy, 64) || !blank(copy, 64) || !media.write(off, b, 64) ||
            !media.read(off, copy, 64) || memcmp(copy, b, 64))
            return false;
        lastUsed = off;
    } else
        return false;
    memcpy(saved, b, 63);
    hasSettings = true;
    return true;
}
bool saveRecovery(const char* data, size_t n) {
    Guard guard;
    return guard.held && current == State::Ready && store.commit(Recovery, data, n);
}
bool scratchWrite(uint16_t addr, const uint8_t* bytes, size_t n) {
    Guard guard;
    const auto start = store.layout.entries[Reserved].start;
    return guard.held && current == State::Ready && addr >= start && n <= Capacity &&
           store.layout.contains(Reserved, addr - start, n) && media.write(addr, bytes, n);
}
bool scratchErase() {
    uint8_t page[64];
    memset(page, 255, sizeof(page));
    for (uint32_t i = store.layout.entries[Reserved].start; i < Capacity; i += 64) {
        if (!scratchWrite(i, page, 64)) return false;
        esp_task_wdt_reset();
    }
    return true;
}
}  // namespace NVRAM
