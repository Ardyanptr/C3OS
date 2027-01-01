#ifdef ARDUINO_ARCH_ESP32
#include "component/C3EC.h"
#endif
#include <esp_system.h>

#include <new>

#include "Prism.h"

namespace Prism {
static bool recoveryBoot = false;
void safeBoot() { recoveryBoot = true; }
void lightSleep(bool sleeping) {
    Engine::get().power(sleeping ? 1 : 0);
#ifdef ARDUINO_ARCH_ESP32
    if (sleeping)
        C3EC::sleep(false);
    else
        C3EC::wake();
#endif
}
void shutdown() {
    Engine::get().power(2);
#ifdef ARDUINO_ARCH_ESP32
    C3EC::sleep(true);
#endif
}
static String pinPath(const char* id) { return String("/prism/containers/") + id + ".pin"; }

struct Lock {
    SemaphoreHandle_t m;
    explicit Lock(SemaphoreHandle_t h) : m(h) { xSemaphoreTake(m, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(m); }
};

#ifdef ARDUINO_ARCH_ESP32
struct Archived {
    uint32_t sequence;
    char text[26];
    uint8_t bank, checksum;
};
static_assert(sizeof(Archived) == 32, "C3EC log format");
static uint32_t address(uint8_t bank, uint32_t seq) {
    return EC::PrismBase + (bank * 128u + seq % 128u) * sizeof(Archived);
}
bool Engine::older(int slot, uint32_t sequence, char* text) {
    uint8_t bank = slot < 0 ? 6 : slot;
    if (bank > 6) return false;
    Archived a;
    if (!C3EC::read(address(bank, sequence), &a, sizeof(a)) || a.bank != bank ||
        a.sequence != sequence || EC::crc(&a, sizeof(a) - 1) != a.checksum)
        return false;
    memcpy(text, a.text, 26);
    text[25] = 0;
    return true;
}
#endif

void Instance::log(const char* msg) {
#ifdef ARDUINO_ARCH_ESP32
    // Keep recent logs local. Rate-limit evictions to protect the shared display bus.
    if (view.logs[7][0] && C3EC::online() && millis() - lastArchive >= 100) {
        lastArchive = millis();
        Archived a{};
        a.sequence = view.archiveSeq + 1;
        a.bank = bank;
        memcpy(a.text, view.logs[7], sizeof(a.text));
        a.checksum = EC::crc(&a, sizeof(a) - 1);
        if (C3EC::write(address(bank, a.sequence), &a, sizeof(a))) {
            view.archiveSeq = a.sequence;
            if (view.archived < 128) ++view.archived;
        }
    }
#endif
    memmove(view.logs[1], view.logs[0], sizeof(view.logs) - sizeof(view.logs[0]));
    snprintf(view.logs[0], sizeof(view.logs[0]), "%.25s", msg);
}

Engine& Engine::get() {
    static Engine engine;
    return engine;
}

static String config(int i) { return "/prism/containers/" + String(i); }

static bool load(Instance& c, const String& image, const String& id) {
    if (!image.length() || image.length() > 32 || image.indexOf('/') >= 0 ||
        image.indexOf("..") >= 0 || id.length() != 8)
        return false;
    for (char ch : id)
        if (!isxdigit((unsigned char)ch)) return false;
    String error;
    if (!readImage(pathFor(Images, image), c.spec, error)) return false;
    strcpy(c.view.id, id.c_str());
    strcpy(c.view.name, c.spec.name.c_str());
    c.view.shortcut = c.spec.shortcut;
    File pin = LittleFS.open(pinPath(c.view.id));
    if (pin) c.view.shortcut = pin.read() == 1;
    strcpy(c.view.image, image.c_str());
    c.view.limit = c.spec.runtime == "lua" ? c.spec.memory : 4096;
    c.view.hasDisplay = c.spec.mode != "service" && (c.spec.grants & Screen);
    c.view.state = State::Stopped;
    return true;
}

bool Engine::begin() {
    if (recoveryBoot) return false;
    if (scheduler) return true;
    if (!prepareStorage() || ESP.getFreeHeap() < Reserve + 24576) return false;
    if (!mutex) mutex = xSemaphoreCreateMutex();
    if (!mutex) return false;
    File prefs = LittleFS.open("/prism/settings");
    if (prefs && prefs.size() == 2) {
        int limit = prefs.read();
        if (limit >= 1 && limit <= MaxSlots) cap = limit;
        animations = prefs.read() == 1;
    }
    for (int i = 0; i < MaxSlots; ++i) {
        slots[i].bank = i;
        File f = LittleFS.open(config(i));
        if (f && f.size() <= 41) {
            String id = f.readStringUntil('\n');
            load(slots[i], f.readString(), id);
        }
    }
    history.log("Engine ready");
    return xTaskCreate(
               [](void* arg) {
                   auto& engine = *static_cast<Engine*>(arg);
                   while (true) {
                       {
                           Lock guard(engine.mutex);
                           engine.applyPower();
                       }
                       uint8_t active = 0;
                       for (auto& c : engine.slots) {
                           Lock guard(engine.mutex);
                           uint32_t started = micros();
                           if (!engine.powerState) engine.step(c);
                           uint32_t elapsed = micros() - started;
                           if (c.view.state == State::Running) c.view.workUs += elapsed;
                           engine.metrics.lastTick = millis();
                           if (elapsed > engine.metrics.worstMicros)
                               engine.metrics.worstMicros = elapsed;
                           if (c.view.state == State::Running) ++active;
                           if (c.notice[0]) {
                               snprintf(engine.pending, sizeof(engine.pending), "%.25s", c.notice);
                               c.notice[0] = 0;
                           }
                       }
#ifdef ARDUINO_ARCH_ESP32
                       C3EC::prismCount(active);
#endif
                       vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
                   }
               },
               "Prism", 16384, this, 1, &scheduler) == pdPASS;
}

Profile Engine::profile() {
    Lock guard(mutex);
    metrics.spareStack = uxTaskGetStackHighWaterMark(scheduler);
    return metrics;
}

void Engine::configure(int n, bool animate) {
    Lock guard(mutex);
    cap = n;
    animations = animate;
    File f = LittleFS.open("/prism/settings", "w");
    if (f) {
        f.write((uint8_t)n);
        f.write((uint8_t)animate);
    }
}

int Engine::create(const String& image) {
    Lock guard(mutex);
    for (int i = 0; i < MaxSlots; ++i) {
        auto& c = slots[i];
        if (c.view.state != State::Empty) continue;
        c.bank = i;
        char id[9];
        snprintf(id, sizeof(id), "%08x", (unsigned)esp_random());
        String volume = pathFor(Volumes, id);
        if (LittleFS.exists(volume) || !load(c, image, id)) return -1;
        File f = LittleFS.open(config(i), "w");
        String body = String(id) + "\n" + image;
        if (!f || f.print(body) != body.length() || !LittleFS.mkdir(volume)) {
            f.close();
            LittleFS.remove(config(i));
            c = Instance{};
            return -1;
        }
        history.log(("Created " + String(id)).c_str());
        return i;
    }
    return -1;
}

bool Engine::snapshot(int i, View& out) {
    Lock guard(mutex);
    if (i < 0 || i >= MaxSlots || slots[i].view.state == State::Empty) return false;
    out = slots[i].view;
    return true;
}

void Engine::logs(View& out) {
    Lock guard(mutex);
    out = history.view;
}

bool Engine::inUse(const String& id, bool volume) {
    Lock guard(mutex);
    for (auto& c : slots)
        if (c.view.state != State::Empty && id == (volume ? c.view.id : c.view.image)) return true;
    return false;
}

void Engine::focus(int slot, uint8_t key) {
    Lock guard(mutex);
    for (int i = 0; i < MaxSlots; i++) {
        slots[i].visible = i == slot && slots[i].view.hasDisplay;
        slots[i].key = slots[i].visible && key <= 3 ? key : 0;
        if (slots[i].visible && !key) slots[i].next = millis();
    }
}

bool Engine::request(int i, Action a, const char* expected, uint32_t launched) {
    Lock guard(mutex);
    if (i < 0 || i >= MaxSlots) return false;
    Instance& c = slots[i];
    State s = c.view.state;
    if (s == State::Empty || c.command >= 0) return false;
    if (expected && (strcmp(expected, c.view.id) || launched != c.view.launched ||
                     (s != State::Running && s != State::Paused))) return false;
    if (a == Action::Remove) {
        if ((s != State::Stopped && s != State::Failed) || !LittleFS.remove(config(i)))
            return false;
        if (LittleFS.exists(pinPath(c.view.id))) LittleFS.remove(pinPath(c.view.id));
        history.log("Removed container");
        c = Instance{};
        return true;
    }
    if ((a == Action::Pause && s != State::Running) ||
        (a == Action::Resume && s != State::Paused) ||
        (a == Action::Start && s != State::Stopped && s != State::Failed))
        return false;
    if (requestedPower || powerState) return false;
    c.view.retryPending = false;
    if (a == Action::Start || a == Action::Restart) c.view.retries = 0;
    c.command = (int)a;
    return true;
}

bool Engine::admit(Instance& c) {
    uint32_t required = Reserve + c.view.limit;
    int active = 0;
    for (auto& other : slots) {
        if (!other.vm && !other.worker) continue;
        ++active;
        if (other.vm && other.view.used < other.view.limit)
            required += other.view.limit - other.view.used;
    }
    return active < cap && ESP.getFreeHeap() >= required && ESP.getMaxAllocHeap() >= c.view.limit;
}

void Engine::release(Instance& c, bool failed) {
    if (c.vm) {
        if (!failed) luaCall(c, "onStop");
        luaStop(c);
        metrics.residualBytes += c.view.used;
    }
    if (c.worker) nativeStop(c);
    c.view.used = 0;
    c.view.state = failed ? State::Failed : State::Stopped;
    c.visible = false;
    c.key = 0;
    c.log(failed ? "Failed" : "Stopped");
    history.log((String(c.view.id) + (failed ? " failed" : " stopped")).c_str());
}

void Engine::retry(Instance& c) {
    auto& v = c.view;
    if (v.retries >= c.spec.retries || requestedPower != 0) return;
    ++v.retries;
    v.retryPending = true;
    c.retryAt = millis() + c.spec.retryDelay * v.retries;
    c.log(("Retry " + String(v.retries)).c_str());
}

void Engine::failure(Instance& c) {
    release(c, true);
    retry(c);
    snprintf(pending, sizeof(pending), "%.14s %s", c.view.name,
             c.view.retryPending ? "retry" : "failed");
}

void Engine::step(Instance& c) {
    auto& v = c.view;
    if (v.state == State::Empty) return;
    int cmd = c.command;
    c.command = -1;
    if (cmd < 0 && v.retryPending && (int32_t)(millis() - c.retryAt) >= 0) {
        v.retryPending = false;
        cmd = (int)Action::Start;
    }
    if (cmd == (int)Action::Stop || cmd == (int)Action::Restart) release(c, false);
    if (cmd == (int)Action::Start || cmd == (int)Action::Restart) {
        if (!unchanged(pathFor(Images, c.spec.id), c.spec)) {
            c.log("Image changed");
            v.state = State::Failed;
            return;
        }
        if (!admit(c)) {
            c.log("Resource limit");
            v.state = State::Failed;
            return;
        }
        v.state = State::Starting;
        v.count = 0;
        v.elapsed = 0;
        c.ticks = 0;
        c.completed = false;
        if (!(c.spec.runtime == "lua" ? luaStart(c) : nativeStart(c))) {
            failure(c);
            return;
        }
        v.workUs = 0;
        v.launched = c.next = c.started = millis();
        v.state = State::Running;
        c.log("Started");
        history.log((String(v.id) + " started").c_str());
    }
    if (cmd == (int)Action::Pause || cmd == (int)Action::Resume) {
        bool pause = cmd == (int)Action::Pause;
        if (c.vm && !luaCall(c, pause ? "onPause" : "onResume")) return failure(c);
        if (c.worker && !nativePause(c, pause)) return failure(c);
        v.state = pause ? State::Paused : State::Running;
        c.log(pause ? "Paused" : "Resumed");
    }
    if (v.state != State::Running) return;
    uint32_t now = millis();
    v.elapsed = now - c.started;
    if (v.elapsed >= 60000 && v.retries) v.retries = 0;
    if (c.completed) {
        release(c, false);
        if (c.spec.always) retry(c);
        return;
    }
    if (c.vm && c.visible && c.key && (c.spec.grants & Input)) {
        const char* keys[] = {"", "UP", "DOWN", "OK"};
        bool ok = luaCall(c, "onInput", keys[c.key]);
        c.key = 0;
        if (!ok) return failure(c);
    }
    if ((int32_t)(now - c.next) < 0) return;
    c.next = now + c.spec.interval;
    if (c.worker) {
        if (!nativeTick(c)) return failure(c);
        if (c.visible && (c.spec.grants & Screen)) {
            v.count = 1;
            v.lines[0] = {4, 30, {}};
            snprintf(v.lines[0].text, 26, "Native pulse %u", (unsigned)c.ticks);
        }
    } else {
        if (!luaCall(c, "onTick")) return failure(c);
        if (c.visible && (c.spec.grants & Screen)) {
            v.count = 0;
            if (!luaCall(c, "onDraw")) failure(c);
        }
    }
}
int Engine::links(Link* out, bool pinned) {
    if (!scheduler) return 0;
    Lock guard(mutex);
    int n = 0;
    for (int i = 0; i < MaxSlots; ++i) {
        const View& v = slots[i].view;
        if (v.state == State::Empty || (pinned && !v.shortcut)) continue;
        Link& link = out[n++];
        link.slot = i;
        snprintf(link.label, sizeof(link.label), "%.12s %.4s", v.name, v.id);
    }
    return n;
}

bool Engine::pin(int i) {
    Lock guard(mutex);
    if (i < 0 || i >= MaxSlots || slots[i].view.state == State::Empty) return false;
    View& v = slots[i].view;
    File f = LittleFS.open(pinPath(v.id), "w");
    if (!f || f.write((uint8_t)!v.shortcut) != 1) return false;
    v.shortcut = !v.shortcut;
    return true;
}

bool Engine::notification(char* out, size_t size) {
    if (!scheduler) return false;
    Lock guard(mutex);
    if (!pending[0]) return false;
    snprintf(out, size, "%s", pending);
    pending[0] = 0;
    return true;
}

// The scheduler owns the Lua stack. Power callbacks wait for it to quiesce.
void Engine::power(int mode) {
    if (!scheduler || xTaskGetCurrentTaskHandle() == scheduler) return;
    uint32_t start = millis();
    do {
        {
            Lock guard(mutex);
            requestedPower = mode;
            if (powerState == mode) return;
        }
        delay(5);
    } while (millis() - start < 1500);
    Serial.println("[Prism] Power transition timed out");
}

void Engine::applyPower() {
    if (requestedPower == powerState) return;
    for (Instance& c : slots) {
        View& v = c.view;
        if (v.state == State::Empty) continue;
        if (requestedPower == 2) {
            c.command = -1;
            v.retryPending = false;
            c.pausedBySleep = false;
            if (c.vm || c.worker) release(c, false);
            continue;
        }
        bool pause = requestedPower == 1;
        if (pause ? v.state != State::Running : !c.pausedBySleep) continue;
        c.pausedBySleep = false;
        if ((c.vm && !luaCall(c, pause ? "onPause" : "onResume")) ||
            (c.worker && !nativePause(c, pause))) {
            failure(c);
            continue;
        }
        c.pausedBySleep = pause;
        v.state = pause ? State::Paused : State::Running;
        c.log(pause ? "Sleep pause" : "Wake resume");
    }
    powerState = requestedPower;
}
}  // namespace Prism
