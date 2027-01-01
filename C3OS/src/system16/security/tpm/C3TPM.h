#pragma once
#include <stddef.h>
#include <stdint.h>
namespace C3TPM {
enum class State { Unprovisioned, Provisioning, Ready, StorageError, IntegrityFailed, Locked };
class CryptoProvider {
public:
    virtual ~CryptoProvider() = default;
    virtual bool mac(const void* bytes, size_t size, uint8_t out[32]) const = 0;
    virtual bool hardwareBacked() const = 0;
};
void bootSession();
State state();
bool isProvisioned();
const char* deviceId();
}
namespace NVRAM {
bool saveSettings(const uint8_t* bytes, size_t size);
bool loadSettings(uint8_t* bytes, size_t size);
bool saveRecovery(const char* bytes, size_t size);
bool scratchWrite(uint16_t address, const uint8_t* bytes, size_t size);
bool scratchErase();
bool legacyLogAllowed();
}
