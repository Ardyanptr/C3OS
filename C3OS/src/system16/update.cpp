#include "update.h"

#include <LittleFS.h>
#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_task_wdt.h>
#include "security/FileDigest.h"

#include <ctime>
#include <memory>

#include "UpdatePlan.h"
#include "UpdateProgress.h"
#include "component/regis.h"
#include "config/config.h"
extern "C" {
#include <lauxlib.h>
#include <lua.h>
esp_err_t esp_crt_bundle_attach(void*);
}
extern void appHeartBeat();

namespace {
using namespace Publisher;
constexpr char active[] = "/.pub/active", trial[] = "/.pub/trial", testing[] = "/.pub/testing",
               draft[] = "/.pub/draft", ready[] = "/.pub/ready";
namespace UI = UpdateProgress;
constexpr uint32_t request = 0xC303AD52;
RTC_NOINIT_ATTR uint32_t requested;
bool inTrial = false;

void screen(const char* title, const String& a, const String& b, const char* keys) {
    display.clearBuffer();
    display.setMaxClipWindow();
    display.setFontMode(1);
    display.setDrawColor(1);
    display.drawRBox(0, 0, 128, 14, 3);
    display.setDrawColor(0);
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(4, 10, title);
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(2, 25, a.c_str());
    display.drawStr(2, 36, b.c_str());
    display.drawHLine(2, 49, 124);
    display.drawStr(2, 61, keys);
    display.sendBuffer();
}
void tick(bool app = false) {
    if (app)
        appHeartBeat();
    else
        esp_task_wdt_reset();
    delay(15);
}
int key(bool app = false) {
    const int pins[] = {BUTTON_ACTION, BUTTON_OK, BUTTON_UP, BUTTON_DOWN};
    for (int p : pins)
        while (!digitalRead(p)) tick(app);
    for (;;) {
        tick(app);
        for (int p : pins)
            if (!digitalRead(p)) {
                tick(app);
                if (!digitalRead(p)) {
                    while (!digitalRead(p)) tick(app);
                    return p;
                }
            }
    }
}
bool confirm(bool app = false) {
    for (;;) {
        int k = key(app);
        if (k == BUTTON_OK || k == BUTTON_ACTION) return k == BUTTON_OK;
    }
}
bool digest(const char* path, char* out) {
    return C3Integrity::fileDigest(path, out, [] {
        esp_task_wdt_reset();
        return true;
    });
}
struct Storage {
    bool exists(const char* p) { return LittleFS.exists(p); }
    bool remove(const char* p) { return LittleFS.remove(p); }
    bool rename(const char* p, const char* q) { return LittleFS.rename(p, q); }
    bool matches(const char* p, const char* expected) {
        if (!*expected) return !exists(p);
        char actual[65];
        return digest(p, actual) && !strcmp(actual, expected);
    }
} disk;
bool writeBytes(const char* path, const void* data, size_t n) {
    File f = LittleFS.open(path, "w");
    return f && f.write(static_cast<const uint8_t*>(data), n) == n;
}
bool checksum(const Journal& j, uint8_t* out) {
    return !mbedtls_sha256_ret(reinterpret_cast<const uint8_t*>(&j), offsetof(Journal, checksum),
                               out, 0);
}
bool readJournal(const char* path, Journal& j) {
    File f = LittleFS.open(path, "r");
    uint8_t sum[32];
    return f && f.size() == sizeof(j) &&
           f.read(reinterpret_cast<uint8_t*>(&j), sizeof(j)) == sizeof(j) && checksum(j, sum) &&
           !memcmp(sum, j.checksum, 32) && j.sane();
}
void cleanup() {
    if (!disk.exists("/.pub")) return;
    for (unsigned i = 0; i <= capacity; i++)
        for (char prefix : {'b', 'n'}) {
            char p[24];
            snprintf(p, sizeof(p), "/.pub/%c%u", prefix, i);
            if (disk.exists(p)) disk.remove(p);
        }
    if (disk.exists(draft)) disk.remove(draft);
    LittleFS.rmdir("/.pub");
}
bool rollback(const char* marker) {
    screen("C3 / RECOVERY", "Restoring backups", "Keep power connected", "Please wait...");
    std::unique_ptr<Journal> j(new (std::nothrow) Journal);
    if (!j || !readJournal(marker, *j) || !transfer(disk, *j, true) || !disk.remove(marker))
        return false;
    cleanup();
    screen("C3 / RESTORED", "Update rolled back", "Backups restored", "Continuing boot...");
    delay(1400);
    return true;
}

struct Reader {
    File f;
    char chunk[384];
};
bool syntax(const char* path) {
    Reader r{LittleFS.open(path, "r")};
    if (!r.f) return false;
    lua_State* L = luaL_newstate();
    if (!L) return false;
    int status = lua_load(
        L,
        [](lua_State*, void* ctx, size_t* n) -> const char* {
            auto& r = *static_cast<Reader*>(ctx);
            esp_task_wdt_reset();
            *n = r.f.read(reinterpret_cast<uint8_t*>(r.chunk), sizeof(r.chunk));
            return *n <= sizeof(r.chunk) ? r.chunk : nullptr;
        },
        &r, path, "t");
    lua_close(L);
    return status == LUA_OK && r.f.position() == r.f.size();
}

const char* failure = "Download failed";
bool cancelled() {
    esp_task_wdt_reset();
    delay(1);
    if (digitalRead(BUTTON_ACTION)) return false;
    failure = "Cancelled";
    return true;
}
// HTTPS only. All URLs are either built in or checked against the pinned commit.
bool fetch(const char* url, size_t limit, String* text, File* file = nullptr, size_t prior = 0,
           size_t bytes = 0) {
    failure = "HTTPS failed";
    esp_http_client_config_t cfg{};
    cfg.url = url;
    cfg.disable_auto_redirect = true;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = 3500;
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return false;
    uint32_t start = millis();
    int length = -1;
    bool ok = !cancelled() && esp_http_client_open(h, 0) == ESP_OK;
    if (ok) {
        esp_task_wdt_reset();
        length = esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h);
        Serial.printf("[Update] HTTP %d, %lld bytes\n", status, (long long)length);
        ok = status == 200 && length >= 0 && length <= limit;
        if (!ok) failure = "HTTP or size error";
    }
    size_t total = 0;
    // A short response can already be buffered by fetch_headers. Drain it
    // even when the HTTP parser has received the complete message.
    while (ok && (!length || total < size_t(length))) {
        if (millis() - start > 45000) {
            failure = "Download timed out";
            ok = false;
            break;
        }
        if (cancelled()) {
            ok = false;
            break;
        }
        char buf[512];
        int n = esp_http_client_read(h, buf, sizeof(buf));
        if (n == 0 && esp_http_client_is_complete_data_received(h)) break;
        if (n <= 0 || total + n > limit) {
            ok = false;
            break;
        }
        total += n;
        if (text)
            ok = !memchr(buf, 0, n) && text->concat(buf, n);
        else
            ok = file && file->write(reinterpret_cast<uint8_t*>(buf), n) == size_t(n);
        if (ok && file && bytes)
            UI::set(UI::Download, std::min<size_t>(29, 30 * (prior + total) / bytes));
    }
    ok = ok && (!length || total == size_t(length)) && esp_http_client_is_complete_data_received(h);
    esp_http_client_cleanup(h);
    return ok && total && (text || total == limit);
}
bool connectNetwork() {
    screen("C3 / NETWORK", "Saved Wi-Fi", "Connecting...", "ACT  Cancel");
    WiFi.mode(WIFI_STA);
    String ssid, pass;
    if (loadWiFi(ssid, pass) && ssid.length())
        WiFi.begin(ssid.c_str(), pass.c_str());
    else
        WiFi.begin();
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (cancelled()) return false;
        if (millis() - start > 20000) {
            failure = "Check saved Wi-Fi";
            return false;
        }
        delay(40);
    }
    screen("C3 / NETWORK", "Wi-Fi connected", "Syncing clock", "ACT  Cancel");
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    start = millis();
    while (time(nullptr) < 1704067200) {
        if (cancelled()) return false;
        if (millis() - start > 15000) {
            failure = "Clock sync failed";
            return false;
        }
        delay(50);
    }
    return true;
}

// LittleFS rename does not create intermediate directories.
bool ensureParents(const char* target) {
    char path[96];
    strcpy(path, target);
    for (char* p = path + 1; *p; ++p) {
        if (*p != '/') continue;
        *p = 0;
        if (!disk.exists(path) && !LittleFS.mkdir(path)) return false;
        *p = '/';
    }
    return true;
}

bool prepare() {
    JsonDocument m;
    String local, body;
    {
        File f = LittleFS.open(config, "r");
        JsonDocument old;
        if (!f || f.size() > maxManifest || deserializeJson(old, f)) {
            failure = "Invalid local config";
            return false;
        }
        local = field(old["ver"]);
    }
    if (!disk.exists("/cfg/user_prefs.lua")) {
        failure = "Missing user_prefs.lua";
        return false;
    }
    if (!connectNetwork()) return false;
    screen("C3 / PUBLISHER", String("Local  ") + local, "Checking GitHub...", "ACT  Cancel");
    if (!fetch((String(raw) + channel).c_str(), maxManifest, &body)) return false;
    failure = "Invalid manifest";
    if (deserializeJson(m, body)) return false;
    if (!m["commit"].is<const char*>()) {
        failure = "No Publisher release";
        return false;
    }
    if (!valid(m.as<JsonVariantConst>())) return false;
    const char* next = field(m["ver"]);
    int order = compare(next, local.c_str());
    if (order < 0) {
        failure = order == -1 ? "Older release" : "Version mismatch";
        return false;
    }
    {
        String meta;
        JsonDocument info;
        if (!fetch(field(m["updates_config"]["url"]), 768, &meta)) return false;
        failure = "Metadata mismatch";
        if (deserializeJson(info, meta)) return false;
        for (auto k : {"ver", "wn", "file_updated"})
            if (strcmp(field(info[k]), field(m[k]))) return false;
    }
    std::unique_ptr<Journal> plan(new (std::nothrow) Journal{});
    if (!plan) {
        failure = "Not enough RAM";
        return false;
    }
    auto& j = *plan;
    auto files = m["updates_file"].as<JsonArrayConst>();
    unsigned indices[capacity], i = 0;
    size_t bytes = 0, space = 24576 + sizeof(j) + body.length();
    for (auto item : files) {
        if (cancelled()) return false;
        const char* p = field(item["local_path"]);
        screen("C3 / CHECK", p, "Local SHA-256", "ACT  Cancel");
        auto& e = j.entries[j.count];
        e.oldHash[0] = 0;
        if (disk.exists(p) && !digest(p, e.oldHash)) {
            failure = "Local read failed";
            return false;
        }
        if (strcmp(e.oldHash, field(item["sha256"]))) {
            strcpy(e.path, p);
            strcpy(e.newHash, field(item["sha256"]));
            indices[j.count++] = i;
            unsigned size = item["size"];
            bytes += size;
            space += ((size + 4095) / 4096 + 1) * 4096;
        }
        ++i;
    }
    if (!j.count && !order) {
        failure = "Up to date";
        return false;
    }
    if (space + LittleFS.usedBytes() > LittleFS.totalBytes()) {
        failure = "Not enough storage";
        return false;
    }
    String stats = String(j.count) + " files / " + bytes + " B";
    unsigned page = 0;
    String title = field(m["wn"]);
    if (!title.length()) {
        failure = "Not enough RAM";
        return false;
    }
    unsigned pages = (title.length() + 23) / 24;
    for (;;) {
        if (page < pages)
            screen(order ? "C3 / NEW RELEASE" : "C3 / REPAIR", local + " > " + next,
                   title.substring(page * 24, page * 24 + 24), "UP/DN Detail  OK >  ACT X");
        else {
            auto& e = j.entries[page - pages];
            String path = e.path;
            screen(*e.oldHash ? "C3 / CHANGED" : "C3 / NEW", path.substring(0, 24),
                   path.substring(24, 48), "UP/DN File    OK >  ACT X");
        }
        int k = key();
        if (k == BUTTON_ACTION) {
            failure = "Cancelled";
            return false;
        }
        if (k == BUTTON_OK) break;
        page = (page + (k == BUTTON_DOWN ? 1 : pages + j.count - 1)) % (pages + j.count);
    }
    screen("C3 / INSTALL?", stats, "Keep power connected", "OK Install   ACT Cancel");
    if (!confirm()) {
        failure = "Cancelled";
        return false;
    }
    if (!disk.exists("/.pub") && !LittleFS.mkdir("/.pub")) {
        failure = "Staging failed";
        return false;
    }
    failure = "Display task failed";
    if (!UI::start(UI::Download, 0)) return false;
    size_t received = 0;
    for (i = 0; i < j.count; i++) {
        auto& e = j.entries[i];
        auto item = files[indices[i]];
        char path[24];
        snprintf(path, sizeof(path), "/.pub/n%u", i);
        File f = LittleFS.open(path, "w");
        if (!f) {
            failure = "Staging write failed";
            return false;
        }
        unsigned size = item["size"];
        if (!fetch(field(item["url"]), size, nullptr, &f, received, bytes)) return false;
        received += size;
        f.close();
        if (!disk.matches(path, e.newHash)) {
            failure = "SHA-256 mismatch";
            return false;
        }
        if (!syntax(path)) {
            failure = "Lua validation failed";
            return false;
        }
    }
    WiFi.mode(WIFI_OFF);
    if (cancelled()) return false;
    char path[24];
    snprintf(path, sizeof(path), "/.pub/n%u", j.count);
    auto& e = j.entries[j.count++];
    strcpy(e.path, config);
    failure = "Config staging failed";
    if (!digest(config, e.oldHash) || !writeBytes(path, body.c_str(), body.length()) ||
        !digest(path, e.newHash))
        return false;
    File readback = LittleFS.open(path);
    if (!readback || readback.readString() != body) return false;
    readback.close();
    failure = "Journal failed";
    if (!j.sane() || !checksum(j, j.checksum) || !writeBytes(draft, &j, sizeof(j)) ||
        !readJournal(draft, j) || !disk.rename(draft, ready))
        return false;
    return true;
}

// No live files change until the complete staged set passes a second check.
bool install(Journal& j) {
    failure = "Invalid staged update";
    if (!readJournal(ready, j)) return false;
    JsonDocument manifest;
    for (unsigned i = 0; i < j.count; ++i) {
        const auto& e = j.entries[i];
        char path[24];
        snprintf(path, sizeof(path), "/.pub/n%u", i);
        if (!disk.matches(path, e.newHash) || !disk.matches(e.path, e.oldHash)) return false;
        if (i + 1 == j.count) {
            File file = LittleFS.open(path);
            if (!file || file.size() > maxManifest || deserializeJson(manifest, file) ||
                !valid(manifest.as<JsonVariantConst>()))
                return false;
        } else if (!syntax(path))
            return false;
        UI::set(UI::Check, 30 + 15 * (i + 1) / j.count);
    }
    auto files = manifest["updates_file"].as<JsonArrayConst>();
    unsigned matched = 0;
    for (auto item : files) {
        for (unsigned i = 0; i + 1 < j.count; ++i) {
            const auto& e = j.entries[i];
            if (!strcmp(e.path, field(item["local_path"]))) {
                if (strcmp(e.newHash, field(item["sha256"]))) return false;
                ++matched;
            }
        }
    }
    if (matched + 1 != j.count || !disk.rename(ready, active)) return false;
    failure = "Install failed";
    UI::finishPhase();
    UI::set(UI::Apply, 45);
    for (unsigned i = 0; i < j.count; ++i)
        if (!ensureParents(j.entries[i].path)) return false;
    if (!transfer(disk, j, false, [](unsigned done, unsigned count) {
            UI::set(UI::Apply, 45 + 40 * done / count);
        }))
        return false;
    failure = "Verification failed";
    unsigned done = 0;
    UI::finishPhase();
    UI::set(UI::Verify, 85);
    for (auto item : files) {
        if (!disk.matches(field(item["local_path"]), field(item["sha256"]))) return false;
        UI::set(UI::Verify, 85 + 14 * ++done / files.size());
    }
    return disk.matches(config, j.entries[j.count - 1].newHash) && disk.rename(active, trial);
}

bool resumeUpdate() {
    std::unique_ptr<Journal> j(new (std::nothrow) Journal);
    failure = "Not enough RAM";
    if (j && UI::start(UI::Check, 30) && install(*j)) UI::restart(100);
    UI::stop();
    j.reset();
    if (disk.exists(active)) return rollback(active);
    if (!disk.remove(ready)) return false;
    cleanup();
    screen("C3 / UPDATE FAILED", failure, "No files replaced", "OK / ACT  Restart");
    key();
    esp_restart();
    return false;
}
}  // namespace

void proceedUpdate() {
    screen("C3 / UPDATE", "Restart for update?", "All apps will close", "OK Continue  ACT Cancel");
    if (!confirm(true)) return;
    requested = request;
    esp_restart();
}

bool C3Update::beforeBoot() {
    bool enter = requested == request && esp_reset_reason() == ESP_RST_SW;
    requested = 0;
    if (!LittleFS.begin(false)) return false;
    for (int p : {BUTTON_ACTION, BUTTON_OK, BUTTON_UP, BUTTON_DOWN}) pinMode(p, INPUT_PULLUP);
    if (disk.exists(active) + disk.exists(trial) + disk.exists(testing) + disk.exists(ready) > 1)
        return false;
    if (disk.exists(ready)) return resumeUpdate();
    if (disk.exists(active)) return rollback(active);
    if (disk.exists(testing)) return rollback(testing);
    if (disk.exists(trial)) {
        std::unique_ptr<Journal> j(new (std::nothrow) Journal);
        if (!j || !readJournal(trial, *j)) return false;
        for (unsigned i = 0; i < j->count; i++)
            if (!disk.matches(j->entries[i].path, j->entries[i].newHash)) return rollback(trial);
        inTrial = true;
        return true;
    }
    cleanup();
    if (!enter) return true;
    // TLS and DNS can take longer than the default watchdog window.
    // The updater always restarts before entering the OS.
    esp_task_wdt_init(15, true);
    if (prepare()) UI::restart(30);
    UI::stop();
    if (!disk.exists(ready)) cleanup();
    screen("C3 / UPDATE", failure, "Return to boot menu", "OK / ACT  Restart");
    key();
    esp_restart();
    return false;
}
bool C3Update::startTrial() { return !inTrial || disk.rename(trial, testing); }
bool C3Update::trialPending() { return inTrial; }
void C3Update::finishTrial(bool healthy) {
    if (!inTrial) return;
    if (!healthy || !disk.remove(testing)) esp_restart();
    inTrial = false;
    cleanup();
}
