#include <ArduinoJson.h>
#include <mbedtls/sha256.h>

#include "Prism.h"

namespace Prism {
String pathFor(const char* base, const String& id) { return String(base) + "/" + id; }

static bool safe(const String& s, size_t maxLen) {
    if (!s.length() || s.length() > maxLen || s[0] == '.' || s.indexOf("..") >= 0) return false;
    for (char ch : s)
        if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_' && ch != '.') return false;
    return true;
}

bool prepareStorage() {
    if (!LittleFS.begin(false)) return false;
    for (const char* p : {Root, Imports, Images, Volumes, "/prism/containers"})
        if (!LittleFS.exists(p) && !LittleFS.mkdir(p)) return false;
    return true;
}

std::vector<String> list(const char* dir, bool imports) {
    std::vector<String> result;
    File f = LittleFS.open(dir);
    while (result.size() < 32) {
        File item = f.openNextFile();
        if (!item) break;
        String name = item.name();
        if (safe(name, 63) && (imports ? name.endsWith(".prism") : item.isDirectory()))
            result.push_back(name);
    }
    return result;
}

bool eraseDir(const String& dir) {
    if (!LittleFS.exists(dir)) return true;
    File folder = LittleFS.open(dir);
    if (!folder || !folder.isDirectory()) return false;
    while (File f = folder.openNextFile()) {
        String path = f.path();
        if (f.isDirectory() || !path.startsWith(dir + "/")) return false;
        f.close();
        if (!LittleFS.remove(path)) return false;
    }
    folder.close();
    return LittleFS.rmdir(dir);
}

// Bind the approval to the exact manifest and executable, including their lengths.
static bool fingerprint(const String& dir, const Manifest& m, uint8_t* out) {
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    bool ok = mbedtls_sha256_starts_ret(&ctx, 0) == 0;
    for (int i = 0; ok && i < (m.runtime == "lua" ? 2 : 1); ++i) {
        File f = LittleFS.open(dir + "/" + (i ? m.entry : String("manifest.json")));
        uint32_t left = f ? f.size() : 0;
        ok = left && left <= (i ? 16384u : 3072u) &&
             !mbedtls_sha256_update_ret(&ctx, (uint8_t*)&left, sizeof(left));
        uint8_t buf[256];
        while (ok && left) {
            size_t n = left < sizeof(buf) ? left : sizeof(buf);
            ok = f.read(buf, n) == n && !mbedtls_sha256_update_ret(&ctx, buf, n);
            left -= n;
        }
    }
    ok = ok && !mbedtls_sha256_finish_ret(&ctx, out);
    mbedtls_sha256_free(&ctx);
    return ok;
}

bool unchanged(const String& dir, const Manifest& m) {
    uint8_t digest[32];
    return fingerprint(dir, m, digest) && !memcmp(digest, m.digest, sizeof(digest));
}

bool readImage(const String& dir, Manifest& m, String& error) {
    error = "Invalid manifest";
    File f = LittleFS.open(dir + "/manifest.json");
    JsonDocument doc;
    if (!f || f.size() > 3072 || deserializeJson(doc, f, DeserializationOption::NestingLimit(5)))
        return false;
    f.close();
    m = Manifest{};
    m.id = doc["id"] | "";
    m.name = doc["name"] | "";
    m.version = doc["version"] | "";
    m.runtime = doc["runtime"] | "";
    m.entry = doc["entrypoint"] | "";
    m.mode = doc["mode"] | "hybrid";
    if (doc["schema"] != 1 || !safe(m.id, 32) || !safe(m.entry, 48) || !m.name.length() ||
        m.name.length() > 32 || !safe(m.version, 16) ||
        (m.mode != "service" && m.mode != "application" && m.mode != "hybrid"))
        return false;
    if (dir != Stage && dir != pathFor(Images, m.id)) return false;
    if (m.runtime == "wasm") {
        error = wasmStatus();
        return false;
    }
    if (m.runtime == "native") {
        if (m.entry != "builtin.pulse" && m.entry != "builtin.http") {
            error = "Unknown native ID";
            return false;
        }
    } else if (m.runtime == "lua") {
        File script = LittleFS.open(dir + "/" + m.entry);
        if (!m.entry.endsWith(".lua") || !script || !script.size() || script.size() > 16384)
            return false;
    } else
        return false;
    auto r = doc["resources"];
    m.memory = r["memory"] | 24576u;
    m.interval = r["interval_ms"] | 100u;
    m.budget = r["instruction_limit"] | 10000u;
    error = "Invalid limits";
    if (m.memory < 16384 || m.memory > 65536 || m.interval < 50 || m.interval > 60000 ||
        m.budget < 100 || m.budget > 25000)
        return false;
    error = "Unsupported permission";
    if (!doc["permissions"].is<JsonArray>()) return false;
    for (JsonVariant v : doc["permissions"].as<JsonArray>()) {
        int i = 0;
        while (i < 7 && v != Permissions[i]) ++i;
        if (i == 7) return false;
        m.grants |= 1 << i;
    }
    const bool http = m.runtime == "native" && m.entry == "builtin.http";
    if (http != bool(m.grants & Network) || (http && !(m.grants & System))) return false;
    m.shortcut = doc["integration"]["launcher_shortcut"] | false;
    String policy = doc["restart"]["policy"] | "never";
    error = "Invalid restart policy";
    if (policy != "never" && policy != "always" && policy != "on-failure") return false;
    m.always = policy == "always";
    if (policy != "never") {
        unsigned n = doc["restart"]["max_retries"] | 3u;
        m.retries = n > 3 ? 3 : n;
        m.retryDelay = doc["restart"]["delay_ms"] | 2000u;
        if (m.retryDelay < 250 || m.retryDelay > 60000) return false;
    }
    error = "Image changed";
    if (!fingerprint(dir, m, m.digest)) return false;
    if (dir != Stage) {
        File receipt = LittleFS.open(dir + "/.approved");
        uint8_t digest[32];
        if (!receipt || receipt.read(digest, 32) != 32 || memcmp(digest, m.digest, 32))
            return false;
    }
    error = "";
    return true;
}

// PRSM v1: little-endian count followed by flat, individually checksummed files.
static bool copyEntry(File& in, const String& name, uint32_t length, uint32_t crc, bool packed) {
    if (!safe(name, 48) || length > 65536) return false;
    String path = pathFor(Stage, name);
    if (LittleFS.exists(path)) return false;
    File out = LittleFS.open(path, "w");
    if (!out) return false;
    uint8_t buf[256];
    uint32_t value = ~0u;
    while (length) {
        size_t n = length > sizeof(buf) ? sizeof(buf) : length;
        if (in.read(buf, n) != n || out.write(buf, n) != n) return false;
        for (size_t i = 0; i < n; ++i) {
            value ^= buf[i];
            for (int j = 0; j < 8; ++j) value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
        }
        length -= n;
        delay(1);
    }
    out.close();
    return !packed || ~value == crc;
}

static bool unpack(File& src) {
    size_t total = 0;
    if (src.isDirectory()) {
        int count = 0;
        while (File f = src.openNextFile()) {
            total += f.size();
            if (++count > 16 || total > 98304 || f.isDirectory() ||
                !copyEntry(f, f.name(), f.size(), 0, false))
                return false;
        }
        return count > 0;
    }
    uint8_t header[6];
    if (src.read(header, 6) != 6 || memcmp(header, "PRSM\1", 5) || !header[5] || header[5] > 16)
        return false;
    for (int i = 0; i < header[5]; ++i) {
        int n = src.read();
        uint32_t length, crc;
        char name[49] = {};
        if (n < 1 || n > 48 || src.read((uint8_t*)&length, 4) != 4 ||
            src.read((uint8_t*)&crc, 4) != 4 || src.read((uint8_t*)name, n) != n ||
            strlen(name) != n || length > 65536 || (total += length) > 98304 ||
            !copyEntry(src, name, length, crc, true))
            return false;
    }
    return src.position() == src.size();
}

bool stagePackage(const String& path, Manifest& m, String& error) {
    error = "Package / CRC error";
    if (!path.endsWith(".prism") || path.indexOf("..") >= 0 || path.startsWith(Stage) ||
        !eraseDir(Stage) || !LittleFS.mkdir(Stage))
        return false;
    File src = LittleFS.open(path);
    if (!src || !unpack(src) || !readImage(Stage, m, error)) {
        eraseDir(Stage);
        return false;
    }
    if (LittleFS.exists(pathFor(Images, m.id))) {
        error = "Already installed";
        eraseDir(Stage);
        return false;
    }
    return true;
}

bool commitPackage(const Manifest& m) {
    String target = pathFor(Images, m.id);
    if (LittleFS.exists(target) || !unchanged(Stage, m)) return false;
    File receipt = LittleFS.open(pathFor(Stage, ".approved"), "w");
    if (!receipt || receipt.write(m.digest, 32) != 32) return false;
    receipt.close();
    return LittleFS.rename(Stage, target);
}

String wasmStatus() {
    return ESP.getMaxAllocHeap() < 65536 || ESP.getFreeHeap() < Reserve + 65536
               ? "WASM: low memory"
               : "WASM: no interpreter";
}
}  // namespace Prism
