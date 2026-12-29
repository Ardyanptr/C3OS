#include <LittleFS.h>
#include <mbedtls/sha256.h>

#include "Paths.h"
#include "Policy.h"
#include "Session.h"
#include "system16/prism/Prism.h"

namespace rcpm {
static int stream(Session& s, File& f, File* dst, char* hex) {
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    int rc = OK;
    size_t remaining = f.size();
    if (hex && mbedtls_sha256_starts_ret(&ctx, 0)) rc = Failed;
    while (!rc && remaining) {
        if (!s.poll()) {
            rc = s.interrupted;
            break;
        }
        uint8_t buf[161];
        size_t n = f.read(buf, remaining > 160 ? 160 : remaining);
        if (!n || n > 160 || n > remaining) {
            rc = Failed;
            break;
        }
        remaining -= n;
        if (dst && dst->write(buf, n) != n) rc = Failed;
        if (hex && mbedtls_sha256_update_ret(&ctx, buf, n)) rc = Failed;
        if (!dst && !hex) {
            if (memchr(buf, 0, n)) {
                rc = Usage;
                break;
            }
            buf[n] = 0;
            s.emit("TEXT", "%s", reinterpret_cast<char*>(buf));
        }
    }
    if (hex && !rc) {
        uint8_t digest[32];
        if (mbedtls_sha256_finish_ret(&ctx, digest))
            rc = Failed;
        else
            for (unsigned i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    }
    mbedtls_sha256_free(&ctx);
    if (rc && !s.interrupted) return s.fail("file I/O, digest or text error", rc);
    return rc;
}
static int copyFile(Session& s, const char* src, const char* dst) {
    if ((!inside(src) && strcmp(src, "/init.lua")) || !inside(dst) || LittleFS.exists(dst))
        return s.fail("destination exists or path denied");
    File in = LittleFS.open(src, "r");
    if (!in || in.isDirectory()) return s.fail("expected source file");
    size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
    if (used > total || total - used < 8192 || in.size() > total - used - 8192)
        return s.fail("insufficient space");
    const char* tmp = "/recovery-data/.copy";
    if (LittleFS.exists(tmp)) return s.fail("staging file exists; inspect storage before retry");
    if (s.dry()) return OK;
    File out = LittleFS.open(tmp, "w");
    if (!out) return s.fail("cannot create staging file");
    char before[65], after[65];
    int rc = stream(s, in, &out, before);
    out.close();
    in.close();
    if (!rc) {
        File verify = LittleFS.open(tmp, "r");
        if (!verify || stream(s, verify, nullptr, after) || strcmp(before, after)) rc = Failed;
    }
    if (rc || !s.poll() || LittleFS.exists(dst) || !LittleFS.rename(tmp, dst)) {
        LittleFS.remove(tmp);
        return s.fail("copy not committed");
    }
    return OK;
}
static int snapshot(Session& s, const char* path, bool restore) {
    const char* src = restore ? path : area;
    const char* dst = restore ? area : path;
    if (!inside(path) || strchr(path + strlen(area) + 1, '/'))
        return s.fail("use one snapshot name under /recovery-data", Usage);
    File dir = LittleFS.open(src, "r");
    if (!dir || !dir.isDirectory()) return s.fail("invalid source directory");
    if (!restore && LittleFS.exists(dst)) return s.fail("snapshot already exists");
    if (restore && !s.dry() && !s.allow()) return s.interrupted;
    unsigned count = 0;
    for (;;) {
        if (!s.poll()) return s.interrupted;
        File item = dir.openNextFile();
        if (!item) break;
        if (item.isDirectory()) continue;
        char from[96], to[96];
        if (!pathFor(src, item.name(), from) || !pathFor(dst, item.name(), to))
            return s.fail("invalid snapshot filename");
        item.close();
        if (!count && !restore && !s.dry() && !LittleFS.mkdir(dst))
            return s.fail("cannot create snapshot");
        if (restore && LittleFS.exists(to)) {
            s.emit("SKIP", "existing %s", to);
            continue;
        }
        int rc = copyFile(s, from, to);
        if (rc) return rc;
        if (s.verbose()) s.emit("FILE", "%s", to);
        ++count;
    }
    if (!count) return s.fail("no eligible files");
    s.emit("FILES", "%u files%s", count, s.dry() ? " planned" : " copied");
    return OK;
}
int storage(Session& s) {
    const auto& a = s.args;
    if (a.is("fs mount")) {
        if (a.has("readonly") && a.has("writable")) return s.fail("conflicting modes", Usage);
        if (s.dry()) return OK;
        if (!s.mounted) s.mounted = mount(LittleFS);
        if (!s.mounted) return s.fail("mount failed; storage untouched", Unavailable);
        s.writable = a.has("writable");
        s.emit("FS", "shell policy %s", s.writable ? "writable /recovery-data only" : "read-only");
        return OK;
    }
    if (!s.mounted) return s.fail("not mounted; try fs mount --readonly", Unavailable);
    if (a.is("fs unmount")) {
        if (Prism::Engine::get().ready()) return s.fail("Prism active");
        if (s.allow()) {
            LittleFS.end();
            s.mounted = s.writable = false;
            strcpy(s.cwd, "/");
        }
        return OK;
    }
    if (a.is("fs info") || a.is("fs check")) {
        size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
        s.emit("FS", "total=%u used=%u writable=%d", unsigned(total), unsigned(used), s.writable);
        if (!total || used > total) return s.fail("inconsistent capacity");
        if (a.is("fs info")) return OK;
    }
    if (a.is("pwd")) {
        s.emit("PATH", "%s", s.cwd);
        return OK;
    }
    char path[96], dest[96];
    const char* raw = a.get("path", a.get("file", a.get("source", a.get("destination", s.cwd))));
    if (!pathFor(s.cwd, a.is("fs check") ? "/" : raw, path)) return s.fail("invalid path", Usage);
    if (a.is("dir") || a.is("fs check") || a.is("cd") || a.is("stat") || a.is("type") ||
        a.is("hash")) {
        if ((a.is("type") || a.is("hash")) && !inside(path) && strcmp(path, "/init.lua"))
            return s.fail("protected file");
        File file = LittleFS.open(path, "r");
        if (!file) return s.fail("cannot open path");
        if (a.is("stat")) {
            s.emit("STAT", "%s bytes=%u", file.isDirectory() ? "directory" : "file",
                   unsigned(file.size()));
            return OK;
        }
        if (a.is("type") || a.is("hash")) {
            if (file.isDirectory()) return s.fail("expected file");
            if (a.is("type")) return stream(s, file, nullptr, nullptr);
            if (strcasecmp(a.get("algorithm", "sha256"), "sha256"))
                return s.fail("only sha256", Usage);
            char hex[65];
            int rc = stream(s, file, nullptr, hex);
            if (!rc) s.emit("SHA256", "%s", hex);
            return rc;
        }
        if (!file.isDirectory()) return s.fail("expected directory");
        if (a.is("cd")) {
            if (!s.dry()) strcpy(s.cwd, path);
            return OK;
        }
        unsigned count = 0;
        while (s.poll()) {
            File item = file.openNextFile();
            if (!item) break;
            ++count;
            if (a.is("dir") || s.verbose())
                s.emit("ENTRY", "%s %u %.96s", item.isDirectory() ? "dir" : "file",
                       unsigned(item.size()), item.name());
        }
        s.emit("FS", "entries=%u", count);
        return OK;
    }
    if (!s.writable && !s.dry()) return s.fail("read-only; fs mount --writable required");
    if (!inside(path) && !(a.is("cp") && !strcmp(path, "/init.lua")) &&
        !(a.is("mkdir") && !strcmp(path, area)))
        return s.fail("writes restricted to /recovery-data");
    if (a.is("backup") || a.is("restore")) return snapshot(s, path, a.is("restore"));
    if (a.is("mkdir")) {
        if (LittleFS.exists(path)) return s.fail("path exists");
        return s.dry() || LittleFS.mkdir(path) ? OK : s.fail("mkdir failed");
    }
    if (a.is("rm")) {
        File f = LittleFS.open(path, "r");
        if (!f || f.isDirectory()) return s.fail("expected file");
        f.close();
        return !s.allow() || LittleFS.remove(path) ? OK : s.fail("remove failed");
    }
    if (!a.is("cp") && !a.is("mv")) return s.fail("unknown storage operation", Usage);
    if (!pathFor(s.cwd, a.get("destination"), dest) || !inside(dest))
        return s.fail("invalid destination", Usage);
    if (a.is("cp")) return copyFile(s, path, dest);
    File source = LittleFS.open(path, "r");
    if (!source || source.isDirectory() || LittleFS.exists(dest))
        return s.fail("expected file and unused destination");
    source.close();
    return !s.allow() || LittleFS.rename(path, dest) ? OK : s.fail("rename failed");
}
}  // namespace rcpm
