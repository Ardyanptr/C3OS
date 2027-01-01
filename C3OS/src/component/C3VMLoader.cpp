#include "C3EC.h"
#include <LittleFS.h>
#include <esp_task_wdt.h>

namespace C3EC {
static char lastFile[256];
const char* vmFile() { return lastFile; }
static VM::Error loadImage(const char* path, VM::Status& status, VMProgress progress, size_t& offset) {
    const size_t n = path ? strlen(path) : 0;
    if (n < 6 || path[0] != '/' || strcasecmp(path + n - 4, ".bin")) return VM::Error::FileOpen;
    auto file = LittleFS.open(path, "r");
    if (!file || file.isDirectory()) return VM::Error::FileOpen;
    const size_t size = file.size();
    Serial.printf("[C3VM] LittleFS size=%u limit=%u\n", unsigned(size), unsigned(VM::Limit));
    if (!size || size > VM::Limit) return VM::Error::InvalidSize;

    uint8_t buffer[EC::Payload * 16];
    EC::Request q{};
    q.op = VM::VM_LOAD;
    unsigned quarter = 1;
    const char* name = strrchr(path, '/') + 1;
    if (strlen(name) >= sizeof(lastFile)) return VM::Error::FileOpen;
    if (progress && !progress(0, size)) return VM::Error::Cancelled;
    while (offset < size) {
        const size_t count = size - offset < sizeof(buffer) ? size - offset : sizeof(buffer);
        if (file.read(buffer, count) != count) return VM::Error::FileRead;
        for (size_t i = 0; i < count; i += EC::Payload) {
            q.length = count - i < EC::Payload ? count - i : EC::Payload;
            q.offset = (uint32_t(size) << 16) | offset;
            memcpy(q.data, buffer + i, q.length);
            const auto error = vmCommand(q, status);
            if (error != VM::Error::Ok) return error;
            if (!offset) lastFile[0] = 0;
            offset += q.length;
            if (status.phase != (offset == size ? VM::Phase::Ready : VM::Phase::Loading))
                return VM::Error::Sequence;
        }
        if (offset < size && offset * 4 >= quarter * size) {
            Serial.printf("[C3VM] Sent %u/%u bytes\n", unsigned(offset), unsigned(size));
            quarter = 1 + offset * 4 / size;
        }
        if (progress && !progress(offset, size) && offset < size) {
            EC::Request stop{};
            stop.op = VM::VM_STOP;
            auto result = vmCommand(stop, status);
            return result == VM::Error::Ok ? VM::Error::Cancelled : result;
        }
        if (esp_task_wdt_status(nullptr) == ESP_OK) esp_task_wdt_reset();
        delay(1);
    }
    strcpy(lastFile, name);
    return VM::Error::Ok;
}
VM::Error vmLoad(const char* path, VM::Status& status, VMProgress progress) {
    size_t offset = 0;
    const uint32_t start = millis();
    Serial.printf("[C3VM] Load %s\n", path ? path : "(null)");
    auto result = loadImage(path, status, progress, offset);
    Serial.printf("[C3VM] Load %s acknowledged=%u elapsed=%lu ms\n", VM::name(result),
                  unsigned(offset), (unsigned long)(millis() - start));
    return result;
}
}
