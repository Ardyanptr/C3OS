#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_image_format.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>

#include "Session.h"
#include "app/CrashApp/CrashEngine.h"
#include "app/Essential/Settings.h"
#include "component/C3EC.h"
#include "component/process_manager.h"
#include "component/service.h"
#include "component/wifiservice.h"
#include "config/config.h"
#include "system16/prism/Prism.h"
#include "system16/security/tpm/C3TPM.h"
extern uint8_t calculateChecksum(const Settings::Data&);

namespace rcpm {
int config(Session&);
bool prepareServices() {
    if (getServiceCount() != 0) return false;
    registerService("WiFiMonitor", WiFiMonitorService, 4096);
    return getServiceCount() == 1;
}
bool finishServices() {
    if (!stopService("WiFiMonitor")) return false;
    const unsigned long start = millis();
    do {
        if (releasePrebootService("WiFiMonitor", WiFiMonitorService)) return true;
        esp_task_wdt_reset();
        delay(10);
    } while (millis() - start < 2500);
    return false;
}
static int services(Session& s) {
    const Args& a = s.args;
    bool list = a.is("service list");
    int n = getServiceCount();
    if (!n) return s.fail("no registered services in preboot", Unavailable);
    for (int i = 0; i < n; i++) {
        auto info = getServiceInfo(i);
        if (!list && strcmp(info.name, a.get("name"))) continue;
        if (list || a.is("service status")) {
            s.emit("SERVICE", "%s running=%d heartbeat_ms=%u", info.name, info.running,
                   unsigned(info.lastHeartbeat));
            if (!list) return OK;
            continue;
        }
        if (a.is("service start") && info.running) return s.fail("already running");
        if (a.is("service stop") && !info.running) return s.fail("already stopped");
        if (!s.allow()) return OK;
        if (info.running) {
            if (!stopService(info.name)) return s.fail("stop rejected");
            while (getServiceInfo(i).running) {
                if (!s.poll()) return s.interrupted;
                delay(10);
            }
        }
        if (!a.is("service stop") && !startServiceByName(info.name)) return s.fail("start failed");
        return OK;
    }
    return list ? OK : s.fail("not registered", Unavailable);
}
static int records(Session& s) {
    auto& a = s.args;
    unsigned limit = 20;
    if (!a.integer("limit", 1, 100, limit)) return s.fail("limit 1..100", Usage);
    if (!a.is("dmesg")) {
        if (a.is("ec history")) s.emit("EC", "local C3EC stages only; Pico event log private");
        unsigned found = 0;
        for (int i = int(limit > 16 ? 16 : limit) - 1; i >= 0; i--) {
            C3EC::StageRecord r{};
            if (C3EC::recentStage(i, r)) {
                s.emit("BOOT", "ms=%u %s", unsigned(r.ms), EC::label(r.stage));
                found++;
            }
        }
        return found ? OK : s.fail("no local records", Unavailable);
    }
    const char* level = a.get("level", "all");
    if (strcmp(level, "info") && strcmp(level, "error") && strcmp(level, "all"))
        return s.fail("invalid log level", Usage);
    if (limit > 24) limit = 24;
    for (unsigned i = s.events > limit ? s.events - limit : 0; i < s.events; i++) {
        auto& e = s.log[i % 24];
        if (strcmp(level, "all") && strcmp(level, e.status ? "error" : "info")) continue;
        s.emit("LOG", "ms=%lu %s status=%d", e.time, e.command, e.status);
    }
    if (a.has("follow") && !s.dry()) {
        bool previous = C3EC::online();
        while (s.poll()) {
            bool now = C3EC::online();
            if (now != previous &&
                (strcmp(level, "all") == 0 || !strcmp(level, now ? "info" : "error")))
                s.emit("LOG", "C3EC %s", now ? "online" : "offline");
            previous = now;
            delay(100);
        }
    }
    return OK;
}
static int crash(Session& s) {
    unsigned id = 1;
    if (!s.args.integer("id", 1, 1, id)) return s.fail("only latest crash id 1 supported", Usage);
    if (!s.mounted) return s.fail("filesystem unavailable", Unavailable);
    File f = LittleFS.open(CrashEngine::LOG_PATH, "r");
    if (!f) return s.fail("no crash report", Unavailable);
    // CrashEngine::loadLog renames corrupt records. Read only the numeric fields here.
    JsonDocument doc;
    if (f.size() > 1024 || deserializeJson(doc, f, DeserializationOption::NestingLimit(3)) ||
        !doc["code"].is<uint32_t>())
        return s.fail("invalid crash record");
    s.emit("CRASH", "id=1 code=%u reset=%u time_ms=%u heap=%u", doc["code"].as<unsigned>(),
           doc["reason"].as<unsigned>(), doc["time"].as<unsigned>(), doc["heap"].as<unsigned>());
    return OK;
}
int systemCommands(Session& s) {
    const auto& a = s.args;
    const char* name = a.cmd->name;
    if (!strncmp(name, "config ", 7)) return config(s);
    if (!strncmp(name, "service ", 8)) return services(s);
    if (!strncmp(name, "crash ", 6)) return crash(s);
    if (a.is("bootlog") || a.is("dmesg")) return records(s);
    if (a.is("ver") || a.is("kernel info")) {
        s.emit("OS", "C3OS %s SDK %s", OS_VERSION, ESP.getSdkVersion());
        if (s.verbose() || a.is("kernel info"))
            s.emit("KERNEL", "FreeRTOS %s reset=%d uptime_ms=%lu", tskKERNEL_VERSION_NUMBER,
                   int(esp_reset_reason()), millis());
        return OK;
    }
    if (a.is("ps")) {
        auto& procs = ProcessManager::instance().getProcesses();
        s.emit("PS", "tasks=%u applications=%u", unsigned(uxTaskGetNumberOfTasks()),
               unsigned(procs.size()));
        for (auto* p : procs) {
            s.emit("APP", "%d %s state=%d", p->id, p->name, int(p->state.load()));
            if (s.verbose()) s.emit("APP", "stack_free=%u", p->stackFree.load());
        }
        return OK;
    }
    if (a.is("integrity check") || a.is("selftest")) {
        uint8_t digest[32];
        auto* part = esp_ota_get_running_partition();
        if (!part) return s.fail("running partition unknown", Unavailable);
        esp_partition_pos_t pos{part->address, part->size};
        esp_image_metadata_t metadata{};
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &metadata) != ESP_OK)
            return s.fail("app image check failed");
        s.emit("IMAGE", "%s verified", part->label);
        if (s.verbose()) {
            if (esp_partition_get_sha256(part, digest) != ESP_OK)
                return s.fail("digest unavailable");
            char hex[65];
            for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
            s.emit("SHA256", "%s", hex);
        }
        if (a.is("selftest")) {
            bool heap = heap_caps_check_integrity_all(false);
            bool fs =
                s.mounted && LittleFS.totalBytes() && LittleFS.usedBytes() <= LittleFS.totalBytes();
            s.emit("TEST", "heap_ok=%d fs_ok=%d ec_online=%d tpm_state=%d", heap, fs,
                   C3EC::online(), int(C3TPM::state()));
            if (!heap || !fs) return s.fail("heap or filesystem unavailable");
        }
        return OK;
    }
    return s.fail("unavailable", Unavailable);
}
static Session* loading = nullptr;
static bool vmProgress(size_t, size_t) { return loading && loading->poll(); }
static int vm(Session& s) {
    VM::Status state{};
    VM::Error error;
    const auto& a = s.args;
    if (a.is("vm load")) {
        const char* path = a.get("file");
        if (!s.mounted || strncmp(path, "/c3vm/", 6) || strstr(path, "..") || strchr(path, '\\') ||
            !LittleFS.exists(path))
            return s.fail("expected existing /c3vm/ file", Usage);
    }
    if (!s.allow()) return OK;
    if (a.is("vm load")) {
        loading = &s;
        error = C3EC::vmLoad(a.get("file"), state, vmProgress);
        loading = nullptr;
    } else {
        EC::Request r{};
        r.op = a.is("vm start") ? VM::VM_START : a.is("vm stop") ? VM::VM_STOP : VM::VM_STATUS;
        error = C3EC::vmCommand(r, state);
    }
    if (error != VM::Error::Ok) return s.fail(VM::name(error));
    s.emit("VM", "%s pc=%u instructions=%u fault=%s", VM::name(state.phase), unsigned(state.pc),
           unsigned(state.instructions), VM::name(state.fault));
    return OK;
}
int subsystem(Session& s) {
    const auto& a = s.args;
    if (a.is("ec history")) return records(s);
    if (a.is("ec status")) {
        s.emit("EC", "online=%d", C3EC::online());
        if (s.verbose()) s.emit("EC", "protocol=%u address=0x%02x", EC::Version, EC::Address);
        return C3EC::online() ? OK : s.fail("C3EC offline", Unavailable);
    }
    if (a.is("memfusion status")) {
        s.emit("FUSION", "EC online=%d reserved=%u", C3EC::online(), unsigned(EC::FusionSize));
        Settings::Data data{};
        auto bytes = reinterpret_cast<uint8_t*>(&data);
        bool loaded = NVRAM::loadSettings(bytes, sizeof(data));
        if (!loaded && s.mounted) {
            File f = LittleFS.open("/settings.bin", "r");
            loaded = f && f.size() == sizeof(data) && f.read(bytes, sizeof(data)) == sizeof(data);
        }
        if (!loaded || data.signature != 0x53455431 || calculateChecksum(data) != data.checksum)
            return s.fail("no validated settings record", Unavailable);
        s.emit("FUSION", "stored_mode=%u (runtime not started)", data.memFusion);
        return OK;
    }
    if (a.is("tpm status") || a.is("nvram info")) {
        static const char* const states[] = {"unprovisioned", "provisioning",     "ready",
                                             "storage-error", "integrity-failed", "locked"};
        s.emit("TPM", "state=%s provisioned=%d", states[unsigned(C3TPM::state())],
               C3TPM::isProvisioned());
        if (a.is("nvram info"))
            s.emit("NVRAM", "configured=%d page=%d bytes", EEPROM_SIZE, PAGE_SIZE);
        return OK;
    }
    if (a.is("prism list") || a.is("prism status")) {
        unsigned id = 0;
        if (!a.integer("id", 1, Prism::MaxSlots, id)) return s.fail("invalid slot", Usage);
        auto& engine = Prism::Engine::get();
        if (!engine.ready())
            return s.fail("Prism inactive; no scheduler started in recovery", Unavailable);
        unsigned found = 0;
        for (unsigned i = 1; i <= Prism::MaxSlots; i++) {
            Prism::View v{};
            if ((!id || i == id) && engine.snapshot(i - 1, v) && v.state != Prism::State::Empty) {
                s.emit("PRISM", "slot=%u id=%.8s state=%d used=%u", i, v.id, int(v.state),
                       unsigned(v.used));
                ++found;
            }
        }
        if (!found) return s.fail("no active slot", Unavailable);
        return OK;
    }
    if (!strncmp(a.cmd->name, "vm ", 3)) return vm(s);
    return s.fail("unknown subsystem operation", Usage);
}
}  // namespace rcpm
