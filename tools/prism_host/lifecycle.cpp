// Deterministic scheduler ticks with the project's real Lua VM and simulated hardware.
#include "Arduino.h"
#include "LittleFS.h"
#define private public
#include "Prism.h"
#undef private
#include "Engine.cpp"
#include "Runtime.cpp"

namespace Prism {
String pathFor(const char* base, const String& id) { return String(base) + "/" + id; }
bool readImage(const String&, Manifest&, String&) { return false; }
bool unchanged(const String&, const Manifest&) { return true; }
bool prepareStorage() { return true; }
int distance() { return 123; }
bool nativeStart(Instance&) { return false; }
bool nativeTick(Instance&) { return false; }
bool nativePause(Instance&, bool) { return false; }
void nativeStop(Instance&) {}
}  // namespace Prism

using namespace Prism;
static void script(const std::string& name) {
    std::ifstream f("data/prism/import/" + name + ".prism/main.lua");
    assert(f.good());
    LittleFS.script.assign(std::istreambuf_iterator<char>(f), {});
}

int main() {
    auto& e = Engine::get();
    auto& c = e.slots[0];
    auto& v = c.view;
    c.spec.runtime = "lua";
    v.state = State::Stopped;
    v.limit = 24576;
    v.hasDisplay = true;
    auto run = [&](Action a) {
        assert(e.request(0, a));
        e.step(c);
    };
    for (auto name : {"Probe", "Counter", "SensorDashboard", "SystemMonitor"}) {
        script(name);
        c.spec.grants = !strcmp(name, "Probe")             ? 15
                        : !strcmp(name, "Counter")         ? 75
                        : !strcmp(name, "SensorDashboard") ? 19
                                                           : 5;
        unsigned peak = 0;
        for (int round = 0; round < 50; round++) {
            run(Action::Start);
            assert(v.state == State::Running);
            e.focus(0);
            for (int tick = 0; tick < 200; ++tick) {
                nowMs += 100;
                if (tick % 10 == 0) e.focus(0, 1 + tick % 3);
                e.step(c);
                assert(v.state == State::Running && v.count > 0 && v.used <= v.limit);
                peak = std::max(peak, v.used);
            }
            e.requestedPower = 1;
            e.applyPower();
            assert(v.state == State::Paused);
            e.requestedPower = 0;
            e.applyPower();
            assert(v.state == State::Running);
            run(Action::Pause);
            e.requestedPower = 1;
            e.applyPower();
            e.requestedPower = 0;
            e.applyPower();
            assert(v.state == State::Paused);
            run(Action::Resume);
            run(Action::Stop);
            assert(!c.vm && !v.used);
        }
        printf("%s 10000 ticks, peak sampled VM bytes %u\n", name, peak);
    }
    c.spec.grants = 0;
    for (auto code : {"prism.save('abc')", "os.exit()", "function f() f() end f()",
                      "local t={} for i=1,100000 do t[i]=i end", "bad lua syntax"}) {
        LittleFS.script = code;
        run(Action::Start);
        assert(v.state == State::Failed && !c.vm);
    }
    freeHeap = 70000;
    run(Action::Start);
    assert(!strcmp(v.logs[0], "Resource limit"));
    freeHeap = 200000;
    script("Budget");
    c.spec.retries = 3;
    run(Action::Start);
    for (int retry = 1; retry <= 3; ++retry) {
        assert(v.state == State::Failed && v.retryPending && v.retries == retry);
        nowMs = c.retryAt - 1;
        e.step(c);
        assert(v.retryPending && v.retries == retry);
        ++nowMs;
        e.step(c);
    }
    assert(!v.retryPending && v.state == State::Failed);
    run(Action::Start);
    run(Action::Stop);
    nowMs += 120000;
    e.step(c);
    assert(!v.retryPending && v.state == State::Stopped);
    LittleFS.script = "function onTick() prism.exit() end";
    c.spec.always = true;
    run(Action::Start);
    e.step(c);
    assert(v.retryPending);
    run(Action::Stop);
    LittleFS.script = "function onTick() end";
    run(Action::Start);
    e.requestedPower = 2;
    e.applyPower();
    assert(!v.retryPending && v.state == State::Stopped && !v.used && !c.vm);
    assert(e.profile().residualBytes == 0);
    puts("PASS");
}
