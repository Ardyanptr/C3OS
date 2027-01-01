#include "Controller.h"
#include "../../shared/C3ECProtocol.h"
#include <Wire.h>
#include <pico/sync.h>
#include <atomic>
#include "VMRuntime.h"

namespace Controller {
using namespace EC;
static uint8_t ram[Capacity];
static uint8_t response[sizeof(Reply)], pending;
static critical_section_t gate;
static std::atomic<bool> initialized{false};
static Supervisor host;
static uint32_t reads, writes, errors;
static volatile uint32_t hellos, replies, requests;
static bool timedOut, slow;
struct Event {
    uint32_t time, session;
    uint8_t stage, reason;
    uint16_t heapKB;
};
constexpr uint32_t slots = HistorySize / sizeof(Event);
static uint32_t events;
static void record(uint32_t now, uint8_t reason) {
    Event e{now, host.last.session, (uint8_t)host.last.stage, reason,
            (uint16_t)(host.last.heap / 1024)};
    memcpy(ram + HistoryBase + (events++ % slots) * sizeof(e), &e, sizeof(e));
}

void begin() {
    critical_section_init(&gate);
    initialized.store(true);
}

// Called by the I2C interrupt. No serial output, heap allocation or waiting for the main loop.
bool receive(const uint8_t* bytes, int len) {
    pending = 0;
    if (len <= 0 || bytes[0] < Hello || bytes[0] > VM::VM_OUTPUT) return false;
    if (bytes[0] == Hello && len == 1) {
        ++hellos;
        uint8_t hello[] = {Hello, 0xec, Version, 128, 0};
        hello[4] = crc(hello, 4);
        memcpy(response, hello, 5);
        pending = 5;
    } else if (bytes[0] == Pulse && len == sizeof(Report)) {
        Report r;
        memcpy(&r, bytes, sizeof(r));
        uint32_t now = millis();
        critical_section_enter_blocking(&gate);
        bool change = !host.linked || host.last.session != r.session || host.last.stage != r.stage;
        if (host.accept(r, now)) {
            if (change || timedOut) record(now, timedOut ? 2 : 0);
            timedOut = false;
        } else
            ++errors;
        critical_section_exit(&gate);
    } else if (len == sizeof(Request)) {
        Request q;
        Reply result{};
        memcpy(&q, bytes, sizeof(q));
        if (q.op >= VM::VM_LOAD && valid(q)) {
            ++requests;
            vmRequest(q, result);
        } else if (process(ram, q, result)) {
            if (q.op == Put)
                writes += q.length;
            else
                reads += q.length;
        } else
            ++errors;
        memcpy(response, &result, sizeof(result));
        pending = sizeof(result);
    } else
        ++errors;
    return true;
}

bool reply() {
    if (!pending) return false;
    Wire1.write(response, pending);
    ++replies;
    pending = 0;
    return true;
}

void supervise() {
    if (!initialized.load()) return;
    critical_section_enter_blocking(&gate);
    uint32_t now = millis();
    if (host.timeout(now) && !timedOut) {
        timedOut = true;
        record(now, 1);
    }
    if (host.bootSlow(now) && !slow) record(now, 3);
    slow = host.bootSlow(now);
    critical_section_exit(&gate);
}

static void printEvent(uint32_t index) {
    Event e;
    critical_section_enter_blocking(&gate);
    memcpy(&e, ram + HistoryBase + (index % slots) * sizeof(e), sizeof(e));
    critical_section_exit(&gate);
    Serial.printf("[C3EC] %lu ms %08lx %s %s heap=%u KiB\n", (unsigned long)e.time,
                  (unsigned long)e.session, label((Stage)e.stage),
                  e.reason == 1   ? "TIMEOUT"
                  : e.reason == 2 ? "RESUMED"
                  : e.reason == 3 ? "SLOW BOOT"
                                  : "STAGE",
                  e.heapKB);
}

void console() {
    static char line[24];
    static uint8_t used = 0;
    static uint32_t printed = 0;
    if (!Serial) return;
    if (Serial.availableForWrite() >= 64) vmLog();
    critical_section_enter_blocking(&gate);
    auto s = host;
    uint32_t total = events, rd = reads, wr = writes, bad = errors;
    bool lost = timedOut;
    critical_section_exit(&gate);
    static uint32_t lastBad = 0, lastLog = 0;
    if (bad != lastBad && millis() - lastLog >= 1000 && Serial.availableForWrite() >= 48) {
        lastBad = bad;
        lastLog = millis();
        Serial.printf("[C3EC] Invalid frames=%lu\n", (unsigned long)bad);
    }
    if (total - printed > slots) printed = total - slots;
    if (printed != total && Serial.availableForWrite() > 48) printEvent(printed++);
    for (int i = 0; i < 32 && Serial.available(); ++i) {
        int ch = Serial.read();
        if (ch != '\r' && ch != '\n') {
            if (ch >= 32 && used < sizeof(line) - 1) line[used++] = ch;
            continue;
        }
        if (!used) continue;
        line[used] = 0;
        used = 0;
        if (!strcmp(line, "status")) {
            Serial.printf("[I2C] hello=%lu replies=%lu vm=%lu invalid=%lu\n",
                          (unsigned long)hellos, (unsigned long)replies,
                          (unsigned long)requests, (unsigned long)bad);
            vmLog(true);
            auto r = s.last;
            const char* tpm[] = {"UNPROVISIONED", "PROVISIONING",     "READY",
                                 "STORAGE_ERROR", "INTEGRITY_FAILED", "LOCKED"};
            Serial.printf("C3EC v1 | %s | %s | age=%lu ms | rapid boots=%s\n",
                          !s.linked              ? "WAIT"
                          : lost                 ? "TIMEOUT"
                          : s.bootSlow(millis()) ? "SLOW"
                                                 : "LINK",
                          s.linked ? label(r.stage) : "-", (unsigned long)(millis() - s.seen),
                          s.loop ? "YES" : "no");
            Serial.printf("Uptime=%lus CPU=%uMHz heap=%lu tasks=%u Prism=%u C3TPM=%s reset=%u\n",
                          (unsigned long)r.uptime, r.mhz, (unsigned long)r.heap, r.tasks, r.running,
                          r.tpm < 6 ? tpm[r.tpm] : "PENDING", r.reset);
        } else if (!strcmp(line, "vmtest")) {
            vmTest();
        } else if (!strcmp(line, "history")) {
            printed = total > 32 ? total - 32 : 0;
        } else if (!strcmp(line, "cache")) {
            Serial.printf("128 KiB | read=%lu written=%lu invalid=%lu\n", (unsigned long)rd,
                          (unsigned long)wr, (unsigned long)bad);
        } else
            Serial.println("C3EC: status | history | cache | vmtest | help");
    }
}
}  // namespace Controller
