#include "C3EC.h"
#include "config/config.h"
#include "system16/security/tpm/C3TPM.h"
#include <Wire.h>
#include "../system16/Desk.h"
#include <atomic>

namespace C3EC {
namespace {
std::atomic<bool> connected{false};
std::atomic<uint8_t> running{0};
EC::Report report;
EC::Stage awakeStage = EC::Stage::Init;
uint32_t nextProbe = 0;
uint8_t sequence = 0;
bool started = false;
uint32_t picoHz = 400000;
uint8_t lastOp;
uint32_t lastFailure = 0;

void linkFailure(const char* step, unsigned actual, unsigned expected) {
    uint32_t now = millis();
    if (lastFailure && now - lastFailure < 1500) return;
    lastFailure = now;
    Serial.printf("[C3EC %lu] op=%02X %s got=%u expected=%u hz=%lu\n",
                  (unsigned long)now, lastOp, step, actual, expected, (unsigned long)picoHz);
}

struct Bus {
    bool acquired;
    uint32_t restoreHz = 0;
    explicit Bus(int ms)
        : acquired(i2cMutex && xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(ms)) == pdTRUE) {
        if (!acquired) return;
        restoreHz = Wire.getClock();
        if (restoreHz != picoHz) Wire.setClock(picoHz);
    }
    ~Bus() {
        if (!acquired) return;
        if (restoreHz && restoreHz != picoHz) Wire.setClock(restoreHz);
        xSemaphoreGive(i2cMutex);
    }
};
bool transmit(const void* src, size_t n) {
    lastOp = *(const uint8_t*)src;
    Wire.beginTransmission(EC::Address);
    size_t written = Wire.write((const uint8_t*)src, n);
    const auto rc = Wire.endTransmission();
    if (!rc && written == n) deskCount(2);
    if (rc) linkFailure("TX rc", rc, 0);
    else if (written != n) linkFailure("TX bytes", written, n);
    return rc == 0 && written == n;
}
bool receive(void* dest, uint8_t n) {
    // Wire1 prepares the reply in the STOP interrupt on the Pico.
    delayMicroseconds(150);
    const auto received = Wire.requestFrom(EC::Address, n);
    if (received != n) {
        linkFailure("RX bytes", received, n);
        return false;
    }
    auto p = (uint8_t*)dest;
    for (unsigned i = 0; i < n; ++i) {
        int value = Wire.read();
        if (value < 0) {
            linkFailure("RX truncated", i, n);
            return false;
        }
        p[i] = value;
        if (i+1 == n) deskCount(3);
    }
    return true;
}

VM::Error helloOnce(uint8_t (&reply)[5]) {
    uint8_t hello = EC::Hello;
    if (!transmit(&hello, 1)) return VM::Error::Offline;
    if (!receive(reply, 5)) return VM::Error::Transfer;
    // The keyboard-only firmware returns its five-byte benchmark result on every read.
    if (reply[0] <= 1) return VM::Error::Firmware;
    if (reply[0] != EC::Hello || reply[1] != 0xec || reply[4] != EC::crc(reply, 4))
        return VM::Error::Transfer;
    return reply[2] == EC::Version && reply[3] == 128 ? VM::Error::Ok : VM::Error::Firmware;
}

// A five-byte HELLO can succeed even when the longer VM reply fails.
// Test only a read-only command, once per connection, under the existing bus lock.
bool checkVM() {
    EC::Request q{};
    EC::Reply r{};
    q.op = VM::VM_STATUS;
    q.seq = ++sequence;
    EC::seal(q);
    return transmit(&q, sizeof(q)) && receive(&r, sizeof(r)) && EC::valid(r) &&
           r.op == q.op && r.seq == q.seq && r.length == sizeof(VM::Status);
}

VM::Error probe() {
    uint8_t reply[5]{};
    auto error = helloOnce(reply);
    bool check = !connected && error == VM::Error::Ok;
    bool vmOK = check && checkVM();
    if ((error == VM::Error::Transfer || (check && !vmOK)) && picoHz > 100000) {
        Serial.printf("[C3EC] Fallback 400->100 kHz HELLO=%s rx=%02X %02X %02X %02X %02X\n",
                      VM::name(error), reply[0], reply[1], reply[2], reply[3], reply[4]);
        picoHz = 100000;
        Wire.setClock(picoHz);
        memset(reply, 0, sizeof(reply));
        error = helloOnce(reply);
        check = !connected && error == VM::Error::Ok;
        vmOK = check && checkVM();
    }
    if (check) Serial.printf("[C3EC] VM_STATUS %s %lu Hz\n", vmOK ? "OK" : "FAILED",
                             (unsigned long)picoHz);
    static int previous = -1;
    static uint32_t lastReport;
    if (previous != int(error) || millis() - lastReport >= 15000) {
        lastReport = millis();
        previous = int(error);
        Serial.printf("[C3EC] HELLO %s %lu Hz rx=%02X %02X %02X %02X %02X\n",
                      VM::name(error), (unsigned long)picoHz, reply[0], reply[1], reply[2],
                      reply[3], reply[4]);
    }
    return error;
}

// Callers own the bus for exactly one packet. Do not acquire the Prism mutex here.
void publish() {
    uint32_t now = millis();
    if ((int32_t)(now - nextProbe) >= 0) {
        connected = probe() == VM::Error::Ok;
        nextProbe = now + 5000;
    }
    if (!connected) return;
    report.uptime = now / 1000;
    report.mhz = getCpuFrequencyMhz();
    report.tasks = uxTaskGetNumberOfTasks();
    report.heap = ESP.getFreeHeap();
    report.running = running.load();
    EC::seal(report);
    if (!transmit(&report, sizeof(report))) connected = false;
}

bool transfer(uint8_t op, uint32_t at, const uint8_t* in, uint8_t* out, size_t length) {
    if (!connected || !EC::range(at, length)) return false;
    unsigned packets = 0;
    while (length) {
        EC::Request request{};
        request.op = op;
        request.offset = at;
        request.length = length < EC::Payload ? length : EC::Payload;
        if (in) memcpy(request.data, in, request.length);
        EC::Reply reply{};
        {
            Bus bus(35);
            if (!bus.acquired || !connected) return false;
            request.seq = ++sequence;
            EC::seal(request);
            if (!transmit(&request, sizeof(request)) || !receive(&reply, sizeof(reply)) ||
                !EC::valid(reply) || reply.op != op || reply.seq != request.seq ||
                reply.length != request.length || (in && memcmp(in, reply.data, request.length))) {
                connected = false;
                return false;
            }
        }
        if (out) {
            memcpy(out, reply.data, reply.length);
            out += reply.length;
        }
        if (in) in += reply.length;
        at += reply.length;
        length -= reply.length;
        if (++packets % 16 == 0) delay(1);
    }
    return true;
}
}  // namespace
bool online() { return connected.load(); }
static VM::Error vmExchange(EC::Request& request, EC::Reply& reply) {
    Bus bus(35);
    if (!bus.acquired) return VM::Error::BusBusy;
    if (!connected) {
        // Refresh immediately after reconnect without replaying a mutating VM command.
        auto error = probe();
        if (error != VM::Error::Ok) return error;
        connected = true;
        nextProbe = millis() + 5000;
    }
    request.seq = ++sequence;
    EC::seal(request);
    const bool received = transmit(&request, sizeof(request)) && receive(&reply, sizeof(reply));
    if (received) {
        if (!EC::valid(reply)) linkFailure("CRC", reply.checksum, EC::crc(&reply, sizeof(reply)-1));
        else if (reply.seq != request.seq) linkFailure("sequence", reply.seq, request.seq);
        else if (reply.op != request.op) linkFailure("opcode", reply.op, request.op);
        else if (reply.length > EC::Payload) linkFailure("length", reply.length, EC::Payload);
        else return VM::Error::Ok;
    }
    auto error = probe();
    connected = error == VM::Error::Ok;
    return connected ? VM::Error::Transfer : error;
}
VM::Error vmOutput(uint32_t cursor, EC::Reply& reply) {
    EC::Request request{};
    request.op = VM::VM_OUTPUT;
    request.offset = cursor;
    auto error = vmExchange(request, reply);
    static uint32_t lastOutput;
    if (error == VM::Error::Ok && reply.length > 4 && (!cursor || millis()-lastOutput >= 2000)) {
        lastOutput = millis();
        Serial.printf("[C3VM] Output cursor=%lu bytes=%u\n", (unsigned long)cursor, reply.length-4);
    }
    if (error != VM::Error::Ok) return error;
    return reply.length >= 4 ? VM::Error::Ok : VM::Error::Transfer;
}
VM::Error vmCommand(EC::Request& request, VM::Status& status) {
    if (request.op < VM::VM_LOAD || request.op > VM::VM_STATUS) return VM::Error::InvalidPacket;
    EC::Reply reply{};
    auto error = vmExchange(request, reply);
    if (error != VM::Error::Ok) return error;
    if (reply.length != sizeof(status)) return VM::Error::Transfer;
    memcpy(&status, reply.data, sizeof(status));
    if (status.version != 1) return VM::Error::InvalidPacket;
    static uint32_t lastStatus;
    if (request.op == VM::VM_START || request.op == VM::VM_STOP ||
        (request.op == VM::VM_STATUS && millis() - lastStatus >= 2000)) {
        lastStatus = millis();
        Serial.printf("[C3VM] op=%02X %s pc=%08lX inst=%lu fault=%s result=%s\n",
                      request.op, VM::name(status.phase), (unsigned long)status.pc,
                      (unsigned long)status.instructions, VM::name(status.fault), VM::name(status.command));
    }
    return status.command;
}
bool read(uint32_t at, void* out, size_t n) {
    return out && transfer(EC::Get, at, nullptr, (uint8_t*)out, n);
}
bool write(uint32_t at, const void* src, size_t n) {
    return src && transfer(EC::Put, at, (const uint8_t*)src, nullptr, n);
}
void prismCount(uint8_t n) { running.store(n); }
// Local boot trace. The Pico history partition is private to the controller.
static StageRecord stages[16];
static unsigned stageCount;
bool recentStage(unsigned age, StageRecord& out) {
    Bus bus(50);
    if (!bus.acquired || age >= 16 || age >= stageCount) return false;
    out = stages[(stageCount-1-age)%16];
    return true;
}
void stage(EC::Stage value) {
    Serial.printf("[C3EC %lu] Stage=%s\n", (unsigned long)millis(), EC::label(value));
    Bus bus(50);
    if (!bus.acquired) return;
    stages[stageCount++%16] = {uint32_t(millis()),value};
    report.stage = value;
    if (value == EC::Stage::TPM) report.tpm = (uint8_t)C3TPM::state();
    publish();
}
void sleep(bool deep) {
    Bus bus(50);
    if (!bus.acquired) return;
    awakeStage = report.stage;
    report.stage = deep ? EC::Stage::DeepSleep : EC::Stage::LightSleep;
    publish();
}
void wake() { stage(awakeStage); }
void begin() {
    if (started || !i2cMutex) return;
    started = true;
    report.session = esp_random();
    report.reset = esp_reset_reason();
    stage(EC::Stage::Init);
    if (xTaskCreate(
            [](void*) {
                while (true) {
                    vTaskDelay(pdMS_TO_TICKS(1000));
                    Bus bus(20);
                    if (bus.acquired) publish();
                }
            },
            "C3EC", 3072, nullptr, 1, nullptr) != pdPASS)
        Serial.println("[C3EC] Heartbeat task unavailable");
}
}  // namespace C3EC
