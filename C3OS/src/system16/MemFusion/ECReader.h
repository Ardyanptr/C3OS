#pragma once
#include <LittleFS.h>
#include <mbedtls/sha256.h>
#include <esp_task_wdt.h>
#include "component/C3EC.h"
#include "component/process_manager.h"

namespace MemFusion {
// The source of truth stays in LittleFS. Only execute a cached chunk after the
// whole source has been parsed and its digest matches the local file.
struct Source {
    uint8_t block[240];
    File file;
    size_t length, pos;
    bool cached, failed;
    mbedtls_sha256_context sha;
    Source() : length(0), pos(0), cached(false), failed(false) { mbedtls_sha256_init(&sha); }
    ~Source() { mbedtls_sha256_free(&sha); }
    void heartbeat() {
        if (esp_task_wdt_status(nullptr) == ESP_OK) esp_task_wdt_reset();
        appHeartBeat();
    }
    bool stage(uint8_t* digest) {
        if (!C3EC::online() || !length || length > EC::FusionSize ||
            mbedtls_sha256_starts_ret(&sha, 0))
            return false;
        for (size_t offset = 0; offset < length;) {
            size_t n = min(sizeof(block), length - offset);
            if (file.read(block, n) != n || mbedtls_sha256_update_ret(&sha, block, n) ||
                !C3EC::write(offset, block, n))
                return false;
            offset += n;
            heartbeat();
        }
        return !mbedtls_sha256_finish_ret(&sha, digest) && !mbedtls_sha256_starts_ret(&sha, 0);
    }
    static const char* next(lua_State*, void* ctx, size_t* n) {
        auto& s = *static_cast<Source*>(ctx);
        *n = 0;
        if (s.failed || s.pos >= s.length) return nullptr;
        size_t count = min(sizeof(s.block), s.length - s.pos);
        if (s.cached)
            s.failed = !C3EC::read(s.pos, s.block, count) ||
                       mbedtls_sha256_update_ret(&s.sha, s.block, count);
        else
            s.failed = s.file.read(s.block, count) != count;
        if (s.failed) return nullptr;
        s.pos += count;
        *n = count;
        if (s.cached) s.heartbeat();
        return (const char*)s.block;
    }
};

inline bool loadScript(lua_State* L, const char* path, bool useEC) {
    Source src;
    String name = path;
    if (!name.startsWith("/")) name = "/" + name;
    src.file = LittleFS.open(name, "r");
    if (!src.file || src.file.isDirectory()) return false;
    src.length = src.file.size();
    uint8_t expected[32], actual[32];
    if (useEC && src.stage(expected)) {
        src.cached = true;
        int base = lua_gettop(L);
        int status = lua_load(L, Source::next, &src, name.c_str(), "t");
        if (status == LUA_OK && !src.failed && src.pos == src.length &&
            !mbedtls_sha256_finish_ret(&src.sha, actual) && !memcmp(expected, actual, 32))
            return true;
        lua_settop(L, base);
    }
    src.pos = 0;
    src.cached = false;
    src.failed = false;
    if (!src.file.seek(0)) return false;
    return lua_load(L, Source::next, &src, name.c_str(), nullptr) == LUA_OK && !src.failed;
}
}  // namespace MemFusion
