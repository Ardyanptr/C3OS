#pragma once
#include <ArduinoJson.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace Publisher {
constexpr char raw[] = "https://raw.githubusercontent.com/Ardyanptr/C3OS/";
constexpr char channel[] = "refs/heads/main/data/cfg/update.json";
constexpr char config[] = "/cfg/update.json";
constexpr unsigned capacity = 16;
constexpr unsigned maxManifest = 4096;
constexpr const char* required[] = {"/init.lua", "/lib/ui.lua", "/security/troops.lua",
                                    "/systemd/rclocal.lua"};

inline bool hex(const char* p, size_t n) {
    return p && strlen(p) == n && strspn(p, "0123456789abcdef") == n;
}
inline bool safe(const char* p) {
    if (!p || strlen(p) > 90 || strlen(p) < 5 || strcmp(p + strlen(p) - 4, ".lua")) return false;
    if (strcmp(p, required[0]) && strcmp(p, required[2]) && strncmp(p, "/commands/", 10) &&
        strncmp(p, "/lib/", 5) && strncmp(p, "/systemd/", 9))
        return false;
    for (++p; *p; ++p) {
        if (p[-1] == '/' && (*p == '.' || *p == '/')) return false;
        if (*p == '/' && (p[-1] == ' ' || p[-1] == '.')) return false;
        if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_- ./", *p))
            return false;
    }
    return true;
}
struct Version {
    uint32_t part[3];
    const char* suffix;
    bool parse(const char* s) {
        if (!s || strlen(s) > 31) return false;
        for (int i = 0; i < 3; i++) {
            if (*s < '0' || *s > '9') return false;
            uint64_t n = 0;
            while (*s >= '0' && *s <= '9') {
                n = n * 10 + (*s++ - '0');
                if (n > 2147483647) return false;
            }
            part[i] = n;
            if (i < 2 && *s++ != '.') return false;
        }
        suffix = s;
        return strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") == strlen(s);
    }
};
inline int compare(const char* next, const char* local) {
    Version a, b;
    if (!a.parse(next) || !b.parse(local) || strcmp(a.suffix, b.suffix)) return -2;
    for (int i = 0; i < 3; i++)
        if (a.part[i] != b.part[i]) return a.part[i] > b.part[i] ? 1 : -1;
    return 0;
}
inline const char* field(JsonVariantConst v) {
    JsonString s = v.as<JsonString>();
    return s && strlen(s.c_str()) == s.size() ? s.c_str() : "";
}
inline bool valid(JsonVariantConst m) {
    const char* rev = field(m["commit"]);
    Version v;
    auto files = m["updates_file"].as<JsonArrayConst>();
    auto cfg = m["updates_config"];
    const char* title = field(m["wn"]);
    if (!hex(rev, 40) || !v.parse(field(m["ver"])) || !*title || strlen(title) > 60 ||
        strcmp(field(m["file_updated"]), required[0]) || files.size() > capacity ||
        strcmp(field(cfg["local_path"]), config))
        return false;
    char url[384];
    snprintf(url, sizeof(url), "%s%s/releases/c3os-version.json", raw, rev);
    if (strcmp(field(cfg["url"]), url)) return false;
    unsigned mask = 0, i = 0;
    for (auto f : files) {
        const char* path = field(f["local_path"]);
        if (!safe(path) || !hex(field(f["sha256"]), 64) || !f["size"].is<unsigned>() ||
            !f["size"].as<unsigned>() || f["size"].as<unsigned>() > 262144)
            return false;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(path, field(files[j]["local_path"]))) return false;
        for (unsigned j = 0; j < 4; j++)
            if (!strcmp(path, required[j])) mask |= 1u << j;
        int n = snprintf(url, sizeof(url), "%s%s/data", raw, rev);
        for (; *path; path++) {
            if (*path == ' ') {
                memcpy(url + n, "%20", 3);
                n += 3;
            } else
                url[n++] = *path;
        }
        url[n] = 0;
        if (strcmp(url, field(f["url"]))) return false;
        ++i;
    }
    return mask == 15;
}

struct Entry {
    char path[96], oldHash[65], newHash[65];
};
struct Journal {
    uint32_t count;
    Entry entries[capacity + 1];
    uint8_t checksum[32];
    bool sane() const {
        if (!count || count > capacity + 1) return false;
        for (unsigned i = 0; i < count; i++) {
            auto& e = entries[i];
            if (e.path[95] || e.oldHash[64] || e.newHash[64] || !hex(e.newHash, 64) ||
                (*e.oldHash && !hex(e.oldHash, 64)) ||
                (i + 1 == count ? strcmp(e.path, config) != 0 : !safe(e.path)))
                return false;
            for (unsigned j = 0; j < i; j++)
                if (!strcmp(e.path, entries[j].path)) return false;
        }
        return true;
    }
};
// A rename within LittleFS replaces the destination atomically. Never retire
// the journal until all original files are accounted for.
template <class Store>
bool transfer(Store& fs, const Journal& j, bool undo,
              void (*progress)(unsigned, unsigned) = nullptr) {
    if (!j.sane()) return false;
    for (unsigned k = 0; k < j.count; k++) {
        unsigned i = undo ? j.count - 1 - k : k;
        const auto& e = j.entries[i];
        char backup[24], stage[24];
        snprintf(backup, sizeof(backup), "/.pub/b%u", i);
        snprintf(stage, sizeof(stage), "/.pub/n%u", i);
        if (!undo) {
            if (fs.exists(backup) || !fs.matches(stage, e.newHash) ||
                !fs.matches(e.path, e.oldHash))
                return false;
            if (*e.oldHash && !fs.rename(e.path, backup)) return false;
            if (!fs.rename(stage, e.path) || !fs.matches(e.path, e.newHash)) return false;
        } else if (*e.oldHash) {
            if (fs.exists(backup) && (!fs.matches(backup, e.oldHash) || !fs.rename(backup, e.path)))
                return false;
            if (!fs.matches(e.path, e.oldHash)) return false;
        } else if (fs.exists(e.path) && (!fs.matches(e.path, e.newHash) || !fs.remove(e.path)))
            return false;
        if (progress) progress(k + 1, j.count);
    }
    return true;
}
}  // namespace Publisher
