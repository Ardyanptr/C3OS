#pragma once
#include <LittleFS.h>
#include <mbedtls/sha256.h>

namespace C3Integrity {
inline bool fileDigest(const char* path, char* out, bool (*tick)()) {
    File f = LittleFS.open(path, "r");
    if (!f || f.isDirectory()) return false;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    uint8_t data[512], hash[32];
    bool ok = !mbedtls_sha256_starts_ret(&c, 0);
    size_t left = f.size();
    while (ok && left) {
        if (!tick()) {
            ok = false;
            break;
        }
        size_t n = f.read(data, std::min(left, sizeof(data)));
        ok = n && n <= left && !mbedtls_sha256_update_ret(&c, data, n);
        left -= n;
    }
    ok = ok && !mbedtls_sha256_finish_ret(&c, hash);
    mbedtls_sha256_free(&c);
    if (ok)
        for (unsigned i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", hash[i]);
    return ok;
}
}  // namespace C3Integrity
