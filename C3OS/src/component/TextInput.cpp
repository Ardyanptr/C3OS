#include "TextInput.h"
#include "rp2040link.h"
#include <Preferences.h>

namespace TextInput {
namespace {
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
bool opened, privateInput, pending, ready;
TaskHandle_t owner;
uint32_t generation;
uint8_t request[C3Keys::RequestBytes];
Suggestions reply;
char inbox[RemoteMax + 1];
size_t inboxSize;

constexpr unsigned HistoryCount = 6;
struct History {
    char lines[HistoryCount][RemoteMax + 1];
    uint8_t usage[C3Keys::Learned][3]; // LE word ID, then saturated count
};
History saved{};
bool loaded;

void resetSession() {
    opened = pending = ready = false;
    owner = nullptr;
    inboxSize = 0;
    memset(inbox, 0, sizeof inbox);
    ++generation;
}

void load() {
    if (loaded) return;
    loaded = true;
    Preferences prefs;
    if (prefs.begin("keyboard", false)) {
        if (prefs.getBytesLength("history") == sizeof(saved))
            prefs.getBytes("history", &saved, sizeof(saved));
        prefs.end();
    }
    for (auto& line : saved.lines) line[RemoteMax] = 0;
}

bool addUsage(const char* word) {
    const uint16_t id = C3Keys::wordId(word);
    uint8_t* weakest = saved.usage[0];
    for (auto& entry : saved.usage) {
        if (entry[2] && entry[0] == uint8_t(id) && entry[1] == uint8_t(id >> 8)) {
            if (entry[2] >= 15) return false;
            ++entry[2];
            return true;
        }
        if (entry[2] < weakest[2]) weakest = entry;
    }
    weakest[0] = uint8_t(id);
    weakest[1] = uint8_t(id >> 8);
    weakest[2] = 1;
    return true;
}

bool exchange(const uint8_t* bytes, unsigned count, uint8_t* response = nullptr) {
    if (!i2cMutex || xSemaphoreTake(i2cMutex, 0) != pdTRUE) return false;
    auto timeout = Wire.getTimeOut();
    Wire.setTimeOut(4);
    Wire.beginTransmission(RP2040_I2C_ADDR);
    Wire.write(bytes, count);
    bool ok = Wire.endTransmission() == 0;
    if (ok && response) {
        ok = Wire.requestFrom(uint8_t(RP2040_I2C_ADDR), uint8_t(C3Keys::ReplyBytes)) ==
            C3Keys::ReplyBytes;
        if (ok) for (unsigned i = 0; i < C3Keys::ReplyBytes; ++i) response[i] = Wire.read();
    }
    Wire.setTimeOut(timeout);
    xSemaphoreGive(i2cMutex);
    return ok;
}
}

bool begin(bool sensitive) {
    portENTER_CRITICAL(&lock);
    bool acquired = !opened;
    if (acquired) {
        opened = true;
        privateInput = sensitive;
        owner = xTaskGetCurrentTaskHandle();
    }
    portEXIT_CRITICAL(&lock);
    if (acquired && !sensitive) load();
    return acquired;
}
void end() {
    portENTER_CRITICAL(&lock);
    resetSession();
    portEXIT_CRITICAL(&lock);
}
void cancelOwner(void* task) {
    portENTER_CRITICAL(&lock);
    if (opened && owner == task) resetSession();
    portEXIT_CRITICAL(&lock);
}
bool active() {
    portENTER_CRITICAL(&lock);
    bool value = opened;
    portEXIT_CRITICAL(&lock);
    return value;
}
bool offer(const char* text, size_t size) {
    if (!size || size > RemoteMax) return false;
    for (size_t i = 0; i < size; ++i)
        if (text[i] < 32 || text[i] > 126) return false;
    portENTER_CRITICAL(&lock);
    bool accepted = opened && !privateInput && !inboxSize;
    if (accepted) {
        memcpy(inbox, text, size);
        inboxSize = size;
    }
    portEXIT_CRITICAL(&lock);
    return accepted;
}
size_t take(char (&text)[RemoteMax + 1]) {
    portENTER_CRITICAL(&lock);
    size_t count = inboxSize;
    memcpy(text, inbox, count);
    text[count] = 0;
    inboxSize = 0;
    memset(inbox, 0, count);
    portEXIT_CRITICAL(&lock);
    return count;
}

void predict(const char* prefix, const char* previous) {
    uint8_t frame[C3Keys::RequestBytes]{C3Keys::Tag, C3Keys::Version, C3Keys::Ask};
    memcpy(frame + 4, prefix, C3Keys::Width);
    memcpy(frame + 4 + C3Keys::Width, previous, C3Keys::Width);
    memcpy(frame + 4 + 2 * C3Keys::Width, saved.usage, sizeof saved.usage);
    portENTER_CRITICAL(&lock);
    if (opened && !privateInput) {
        frame[3] = uint8_t(++generation);
        memcpy(request, frame, sizeof request);
        pending = true;
        ready = false;
    }
    portEXIT_CRITICAL(&lock);
}

bool result(Suggestions& suggestions) {
    portENTER_CRITICAL(&lock);
    bool available = ready;
    if (available) suggestions = reply;
    ready = false;
    portEXIT_CRITICAL(&lock);
    return available;
}

void pollPico() {
    // Only the existing SerialRecovery task runs this state machine.
    static uint32_t current, start, next;
    static uint8_t frame[C3Keys::RequestBytes];
    static unsigned stage;
    static Suggestions collected;
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    if (pending) {
        memcpy(frame, request, sizeof frame);
        pending = false;
        current = generation;
        stage = 1;
        start = next = now;
        collected = {};
    }
    if (!opened || generation != current) stage = 0;
    portEXIT_CRITICAL(&lock);
    if (!stage || int32_t(now - next) < 0) return;
    if (now - start > 125) {
        stage = 0;
        return;
    }
    if (stage == 1) {
        if (exchange(frame, sizeof frame)) ++stage;
        next = now + 12;
        return;
    }
    const unsigned index = stage - 2;
    uint8_t read[] = {C3Keys::Tag, C3Keys::Version, C3Keys::Read, frame[3], uint8_t(index)};
    uint8_t data[C3Keys::ReplyBytes]{};
    next = now + 10;
    if (!exchange(read, sizeof read, data) ||
        data[0] != C3Keys::Tag || data[1] != C3Keys::Version ||
        data[2] != frame[3] || data[3] != index || data[4] != 1) return;
    const auto* word = reinterpret_cast<const char*>(data + 5);
    if (!C3Keys::validWord(word, true)) { stage = 0; return; }
    memcpy(collected.words[index], word, C3Keys::Width);
    if (*word && index + 1 < C3Keys::Count) {
        ++stage;
        return;
    }
    stage = 0;
    portENTER_CRITICAL(&lock);
    if (opened && generation == current) {
        reply = collected;
        ready = true;
    }
    portEXIT_CRITICAL(&lock);
}

const char* history(unsigned index) {
    return index < HistoryCount ? saved.lines[index] : "";
}
void remember(const char* text) {
    const size_t n = strlen(text);
    if (!n || n > RemoteMax) return;
    bool changed = strcmp(text, saved.lines[0]) != 0;
    if (changed) {
        unsigned index = 1;
        while (index < HistoryCount - 1 && strcmp(text, saved.lines[index])) ++index;
        memmove(saved.lines + 1, saved.lines, index * sizeof(saved.lines[0]));
        memset(saved.lines[0], 0, sizeof saved.lines[0]);
        memcpy(saved.lines[0], text, n);
    }
    auto lower = [](char c) { return char(tolower(uint8_t(c))); };
    for (const char* p = text; *p;) {
        while (*p && !C3Keys::wordByte(lower(*p))) ++p;
        char word[C3Keys::Width]{};
        unsigned size = 0;
        while (*p && C3Keys::wordByte(lower(*p))) {
            if (size < sizeof(word) - 1) word[size] = lower(*p);
            ++p;
            ++size;
        }
        if (size && size < sizeof(word)) changed |= addUsage(word);
    }
    if (!changed) return;
    Preferences prefs;
    if (prefs.begin("keyboard", false)) {
        prefs.putBytes("history", &saved, sizeof(saved));
        prefs.end();
    }
}
}
