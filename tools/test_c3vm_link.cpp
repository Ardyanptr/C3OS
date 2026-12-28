#include "../../C3RP2040/src/C3VM.cpp"
#include "../../C3RP2040/src/VMRuntime.cpp"
#include "../../C3RP2040/src/Controller.cpp"
#include "../src/component/C3EC.cpp"
#include "../src/component/C3VMLoader.cpp"
#include "../src/app/Essential/C3VMSamples.h"
#include <string>
#include <fstream>
namespace C3TPM { State state() { return State::Ready; } }

using namespace VM;
static Status snapshot;
static Error sendVM(uint8_t op) {
    EC::Request q{};
    q.op = op;
    return C3EC::vmCommand(q, snapshot);
}
static Error loadVM() { return C3EC::vmLoad("/vmtest.bin", snapshot); }

static void guestTests() {
    for (const auto& sample : C3VMSamples::files) {
        std::ifstream file(std::string("C3OS/data") + sample.path, std::ios::binary);
        assert(file);
        LittleFS.bytes.assign(std::istreambuf_iterator<char>(file), {});
        assert(LittleFS.bytes.size() == sample.size && !memcmp(sample.data, LittleFS.bytes.data(), sample.size));
        assert(C3EC::vmLoad(sample.path, snapshot) == Error::Ok);
        assert(sendVM(VM_START) == Error::Ok);
        for (int i = 0; i < 60000; ++i) Controller::runVM();
        assert(sendVM(VM_STATUS) == Error::Ok && snapshot.fault == Error::Ok);
        std::string out;
        EC::Reply reply{};
        for (;;) {
            assert(C3EC::vmOutput(out.size(), reply) == Error::Ok);
            uint32_t cursor;
            memcpy(&cursor, reply.data, 4);
            assert(cursor == out.size());
            if (reply.length == 4) break;
            out.append((const char*)reply.data + 4, reply.length - 4);
        }
        printf("%s %s pc=%u instructions=%u output=[%s]\n", sample.path, name(snapshot.phase),
               snapshot.pc, snapshot.instructions, out.c_str());
        if (sample.data == C3VMSamples::hello) assert(out == "Hello, C3VM!\n" && snapshot.phase == Phase::Halted);
        if (sample.data == C3VMSamples::counter) assert(out.find("0\n1\n2\n") == 0);
        if (sample.data == C3VMSamples::minios) assert(out.find("MiniOS boot\n2 tasks ready\nmsg 0\nmsg 1\nmsg 2\n") == 0);
        if (sample.data == C3VMSamples::vmtest) assert(snapshot.instructions == 12 && Controller::cpu.reg(2) == 6);
        if (sample.data == C3VMSamples::vmloop) assert(snapshot.pc == 0 && snapshot.instructions == 3840000);
        assert(sendVM(VM_STOP) == Error::Ok);
        Controller::runVM();
    }
    const uint32_t spam[] = {0x100002b7, 0x04100313, 0x00628023, 0xffdff06f};
    LittleFS.bytes.resize(sizeof(spam));
    memcpy(LittleFS.bytes.data(), spam, sizeof(spam));
    assert(loadVM() == Error::Ok && sendVM(VM_START) == Error::Ok);
    for (int i = 0; i < 10; ++i) Controller::runVM();
    EC::Reply reply{};
    Wire.corrupt = true;
    assert(C3EC::vmOutput(0, reply) == Error::Transfer);
    Wire.corrupt = false;
    assert(C3EC::vmOutput(0, reply) == Error::Ok && reply.length == 12);
    uint32_t cursor;
    memcpy(&cursor, reply.data, 4);
    assert(cursor == 64 && !memcmp(reply.data + 4, "AAAAAAAA", 8));
    assert(sendVM(VM_STOP) == Error::Ok);
    Controller::runVM();
}

int main() {
    Controller::begin();
    Wire.present = true;
    Wire.maxHz = 100000;
    C3EC::begin();
    assert(C3EC::online() && Wire.getClock() == 800000);
    Controller::vmTest();
    assert(Controller::cpu.reg(2) == 6 && Controller::cpu.instructions() == 12);
    assert(sendVM(VM_STATUS) == Error::Ok && snapshot.phase == Phase::Empty);
    guestTests();
    LittleFS.bytes.clear();
    assert(loadVM() == Error::InvalidSize);
    LittleFS.bytes.resize(16385);
    assert(loadVM() == Error::InvalidSize);
    LittleFS.bytes.resize(16384);
    LittleFS.fail = true;
    assert(loadVM() == Error::FileRead);
    assert(sendVM(VM_START) == Error::NotReady);
    EC::Request q{};
    q.op = VM_LOAD;
    q.offset = (16384u << 16) | 200;
    q.length = 12;
    assert(C3EC::vmCommand(q, snapshot) == Error::Sequence);
    q.offset = (16385u << 16);
    assert(C3EC::vmCommand(q, snapshot) == Error::InvalidSize);
    LittleFS.fail = false;
    LittleFS.bytes[0] = 0x6f; // JAL x0, 0
    LittleFS.bytes.back() = 123;
    assert(loadVM() == Error::Ok && snapshot.phase == Phase::Ready);
    assert(sendVM(VM_START) == Error::Ok);
    Controller::runVM();
    assert(Controller::cpu.memory()[16383] == 123);
    assert(loadVM() == Error::Busy);
    assert(sendVM(VM_STATUS) == Error::Ok && snapshot.instructions == 64 && snapshot.pc == 0);
    assert(sendVM(VM_STOP) == Error::Ok);
    Controller::runVM();
    assert(sendVM(VM_STATUS) == Error::Ok && snapshot.phase == Phase::Stopped);
    assert(sendVM(VM_START) == Error::Ok);
    Controller::runVM();
    assert(sendVM(VM_STOP) == Error::Ok && snapshot.instructions == 128);
    Controller::runVM();

    const uint32_t image[] = {0x00300093, 0x00110133, 0xfff08093, 0xfe009ce3, 0x00100013, 0x00100073};
    LittleFS.bytes.resize(sizeof(image));
    memcpy(LittleFS.bytes.data(), image, sizeof(image));
    assert(loadVM() == Error::Ok && sendVM(VM_START) == Error::Ok);
    Controller::runVM();
    assert(sendVM(VM_STATUS) == Error::Ok && snapshot.phase == Phase::Halted);
    assert(snapshot.pc == 20 && snapshot.instructions == 12 && snapshot.fault == Error::Ok);
    assert(Controller::cpu.memory()[16383] == 0);
    printf("HALTED pc=%u instructions=%u fault=%s\n", snapshot.pc, snapshot.instructions, name(snapshot.fault));

    for (auto test : {std::make_pair(0xffffffffu, Error::IllegalInstruction),
                      std::make_pair(0xfff02083u, Error::OutOfBounds),
                      std::make_pair(0x00202083u, Error::Misaligned)}) {
        memcpy(LittleFS.bytes.data() + 4, &test.first, 4);
        assert(loadVM() == Error::Ok && sendVM(VM_START) == Error::Ok);
        Controller::runVM();
        assert(sendVM(VM_STATUS) == Error::Ok && snapshot.phase == Phase::Fault);
        assert(snapshot.fault == test.second && snapshot.pc == 4 && snapshot.instructions == 1);
        printf("FAULT pc=%u instructions=%u fault=%s\n", snapshot.pc, snapshot.instructions, name(snapshot.fault));
    }
    Wire.corrupt = true;
    assert(sendVM(VM_STATUS) == Error::Transfer);
    puts("PASS C3VM loader, limits, partial transfer, run, pause/resume, faults, CRC");
}
