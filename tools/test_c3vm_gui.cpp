#include "../../C3RP2040/src/C3VM.cpp"
#include "../../C3RP2040/src/VMRuntime.cpp"
#include "../../C3RP2040/src/Controller.cpp"
#include "../src/component/C3EC.cpp"
#include "../src/component/C3VMLoader.cpp"
#include "../src/app/Essential/C3VMApp.cpp"

namespace C3TPM { State state() { return State::Ready; } }

static void check(const char* label) {
    if (display.log.find(label) == std::string::npos) {
        fprintf(stderr, "Missing %s\n%s", label, display.log.c_str());
        abort();
    }
}
static void play(const char* keys) {
    display.log.clear();
    display.keys = keys;
    runC3VM();
    assert(display.keys.empty());
}
int main() {
    Controller::begin();
    Wire.present = true;
    C3EC::begin();
    play("d.o.o.b.");
    check("Load a program first");
    play("o.o.o.o...o.d.o.o.d.d.o.d.d.d.b.d.o....b.d.o.");
    check("Samples in /c3vm");
    check("hello.bin  50 B");
    check("100%");
    check("Ready / Start VM");
    check("Pico OK  HALTED");
    check("Inst 71");
    check("RAM  16 KiB");
    check("Hello, C3VM!");
    assert(LittleFS.items[1].data.size() == 2);
    // Reinstall skips existing files. Go to page two and cancel MiniOS after chunk one.
    play("o.o.o.d.d.d.d.o..bo.b.");
    check("CANCELLED");
    assert(Controller::status.phase == VM::Phase::Empty);
    play("o.d.o.d.d.d.o...o.d.o.o.d.d.o......................d.b.u.o.o.b.");
    check("Pico OK  RUNNING");
    check("IPS  3200");
    check("STOPPING");
    assert(Controller::status.phase == VM::Phase::Stopped);
    const auto stopped = Controller::status.instructions;
    play("d.o.o.d.o.o.b.");
    assert(Controller::status.phase == VM::Phase::Stopped && Controller::status.instructions > stopped);
    VM::Status missing{};
    assert(C3EC::vmLoad("/gone.bin", missing) == VM::Error::FileOpen);
    auto hello = LittleFS.open("/c3vm/hello.bin", "r");
    hello.item().data.resize(16385);
    play("o.d.o.o.o.b.");
    check("Size must be 1..16384 B");
    hello.item().data.assign(4, 255);
    play("o.d.o.o...o.d.o.o.d.d.o.d.d.d.b.b.");
    check("Invalid instruction");
    hello.item().data = {0x83, 0x20, 0xf0, 0xff};
    play("o.d.o.o...o.d.o.o.d.d.o.d.d.d.b.b.");
    check("Illegal memory access");
    Wire.corrupt = true;
    play("o.d.o.o..o.b.");
    check("I2C transfer failed");
    Wire.corrupt = false;
    Wire.present = false;
    clockMs += 6000;
    C3EC::stage(EC::Stage::Desktop);
    play("d.o.o.b.");
    check("Pico disconnected");
    Wire.present = Wire.legacy = true;
    play("d.o.o.b.");
    check("Update Pico firmware");
    Wire.legacy = false;
    play("d.d.d.o.b.b.");
    check("Pico OK");
    assert(C3EC::online());
    puts("PASS OLED navigation, install, load, monitor, guest output, cancel, oversize, fault, CRC, offline, exit");
}
