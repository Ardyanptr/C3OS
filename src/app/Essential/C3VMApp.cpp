#include <LittleFS.h>
#include <esp_task_wdt.h>
#include "component/C3EC.h"
#include "component/process_manager.h"
#include "C3VMSamples.h"

namespace {
using VM::Error;
using VM::Phase;
enum Key { None, Up, Down, Ok, Back };

Key button() {
    static Key held = None;
    static uint32_t since;
    const int pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};
    for (int i = 0; i < 4; ++i) {
        if (digitalRead(pins[i])) continue;
        if (held != Key(i + 1)) since = millis();
        held = Key(i + 1);
        return None;
    }
    Key key = held;
    held = None;
    return millis() - since >= 18 ? key : None;
}

void frame() {
    display.sendChangedBuffer();
    appHeartBeat();
    if (esp_task_wdt_status(nullptr) == ESP_OK) esp_task_wdt_reset();
    delay(20);
}

void text(int x, int y, const char* s, int width = 24, bool scroll = false) {
    char visible[26];
    int len = strlen(s);
    if (scroll && len > width) {
        int pos = (millis() / 350) % (len - width + 6);
        if (pos > 2) s += pos - 2 > len - width ? len - width : pos - 2;
    }
    snprintf(visible, sizeof(visible), "%.*s", width, s);
    display.drawStr(x, y, visible);
}

void title(const char* name) {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFontMode(1);
    display.setFont(u8g2_font_5x7_tr);
    display.drawRFrame(1, 1, 12, 10, 2);
    display.drawStr(2, 9, ">_");
    text(17, 10, name, 22, true);
    display.drawHLine(0, 13, 128);
}

void row(int i, const char* s, bool selected) {
    if (selected) {
        display.drawRBox(0, 15 + i * 12, 123, 11, 3);
        display.setDrawColor(2);
    }
    text(3, 23 + i * 12, s, 23, selected);
    display.setDrawColor(1);
}

const char* message(Error e) {
    switch (e) {
    case Error::Offline: return "Pico disconnected";
    case Error::Firmware: return "Update Pico firmware";
    case Error::NotReady: return "Load a program first";
    case Error::InvalidSize: return "Size must be 1..16384 B";
    case Error::FileOpen: return "File not found";
    case Error::FileRead: return "File read failed";
    case Error::Transfer: return "I2C transfer failed";
    case Error::Busy: return "VM busy / stop first";
    case Error::OutOfBounds: return "Illegal memory access";
    case Error::IllegalInstruction: return "Invalid instruction";
    case Error::Misaligned: return "Misaligned access";
    default: return VM::name(e);
    }
}

void note(const char* msg) {
    Serial.printf("[C3VM] Notice: %s\n", msg);
    title("C3VM Lite");
    text(3, 35, msg);
    text(3, 59, "OK / ACTION  Back");
    do { frame(); } while (button() < Ok);
}

Error command(uint8_t op, VM::Status& status) {
    EC::Request q{};
    q.op = op;
    return C3EC::vmCommand(q, status);
}

const char* loadingName;
bool progress(size_t done, size_t total) {
    char info[32];
    title("Loading to Pico");
    text(2, 24, loadingName, 24, true);
    snprintf(info, sizeof(info), "%u / %u B   %u%%", unsigned(done), unsigned(total),
             unsigned(done * 100 / total));
    text(2, 36, info);
    display.drawFrame(2, 41, 124, 8);
    if (done) display.drawBox(4, 43, done * 120 / total, 4);
    text(2, 61, "ACTION  Cancel");
    frame();
    return digitalRead(BUTTON_ACTION) != 0;
}

void install() {
    Serial.println("[C3VM] Installing missing samples");
    if (!LittleFS.exists("/c3vm") && !LittleFS.mkdir("/c3vm")) return note("Cannot create /c3vm");
    for (const auto& file : C3VMSamples::files) {
        if (LittleFS.exists(file.path)) continue;
        auto f = LittleFS.open(file.path, "w");
        if (!f) return note("Cannot create sample");
        const size_t written = f.write(file.data, file.size);
        f.close();
        if (written != file.size) {
            LittleFS.remove(file.path);
            return note("Storage full");
        }
    }
    note("Samples in /c3vm");
}

struct Entry {
    char path[256];
    size_t size;
    bool dir;
    const char* name() const { return strrchr(path, '/') + 1; }
};

// Keep only one OLED page in RAM, even for large directories.
void browser() {
    char folder[256] = "/";
    Entry list[4]{};
    int selected = 0, top = -1, count = 0;
    bool more = false;
    while (true) {
        if (top != selected / 4 * 4) {
            top = selected / 4 * 4;
            int index = 0;
            more = false;
            auto dir = LittleFS.open(folder, "r");
            if (!dir || !dir.isDirectory()) return note("Folder unavailable");
            count = 0;
            if (!strcmp(folder, "/")) {
                if (!top) list[count++] = {};
                ++index;
            }
            while (auto f = dir.openNextFile()) {
                appHeartBeat();
                const char* path = f.path();
                if (!path || !strrchr(path, '/') || strlen(path) >= sizeof(folder)) continue;
                const char* ext = strrchr(path, '.');
                if (!f.isDirectory() && (!ext || strcasecmp(ext, ".bin"))) continue;
                if (index++ < top) continue;
                if (count == 4) { more = true; break; }
                Entry& item = list[count++];
                strcpy(item.path, path);
                item.dir = f.isDirectory();
                item.size = item.dir ? 0 : f.size();
            }
        }
        title(folder);
        if (!count) text(3, 35, "No .bin files");
        for (int i = 0; i < count; ++i) {
            const Entry& item = list[i];
            char label[280];
            if (!item.path[0]) strcpy(label, "+ Install samples");
            else if (item.dir) snprintf(label, sizeof(label), "[%s]", item.name());
            else snprintf(label, sizeof(label), "%s  %u B", item.name(), unsigned(item.size));
            row(i, label, i == selected - top);
        }
        if (more) display.drawBox(125, 56, 3, 6);
        frame();
        Key key = button();
        if (key == Back) {
            if (!strcmp(folder, "/")) return;
            char* slash = strrchr(folder, '/');
            if (slash == folder) folder[1] = 0;
            else *slash = 0;
            top = -1;
            selected = 0;
        } else if (key == Up && selected) --selected;
        else if (key == Down && (selected + 1 < top + count || more)) ++selected;
        else if (key == Ok && selected - top < count) {
            auto& item = list[selected - top];
            if (!item.path[0]) {
                install();
                if (LittleFS.exists("/c3vm")) strcpy(folder, "/c3vm");
            } else if (item.dir) strcpy(folder, item.path);
            else {
                loadingName = item.name();
                VM::Status status{};
                Error e = C3EC::vmLoad(item.path, status, progress);
                return note(e == Error::Ok ? "Ready / Start VM" : message(e));
            }
            top = -1;
            selected = 0;
        }
    }
}

void monitor() {
    int top = 0;
    uint32_t previous = 0, last = 0, ips = 0;
    bool sampled = false;
    VM::Status status{};
    Error error = Error::Offline;
    uint32_t poll = millis() - 400;
    while (true) {
        uint32_t now = millis();
        if (now - poll >= 400) {
            poll = now;
            error = command(VM::VM_STATUS, status);
            if (error == Error::Ok) {
                ips = sampled && status.phase == Phase::Running ?
                    uint64_t(status.instructions - previous) * 1000 / (now - last) : 0;
                previous = status.instructions;
                last = now;
            }
            sampled = error == Error::Ok;
        }
        title("VM Monitor");
        if (!sampled) {
            text(3, 30, error == Error::Firmware ? "Pico: C3EC unavailable" : "VM unavailable");
            text(3, 45, message(error));
            text(3, 60, "ACTION  Back");
        } else {
            char pc[26], instructions[26], rate[26], state[26];
            snprintf(pc, sizeof(pc), "PC   0x%08lx", (unsigned long)status.pc);
            snprintf(instructions, sizeof(instructions), "Inst %lu", (unsigned long)status.instructions);
            snprintf(rate, sizeof(rate), "IPS  %lu", (unsigned long)ips);
            snprintf(state, sizeof(state), "Pico OK  %s", VM::name(status.phase));
            const char* file = status.phase == Phase::Empty ? "-" : C3EC::vmFile();
            const char* lines[] = {state, *file ? file : "File unknown", pc, instructions, rate,
                                   "RAM  16 KiB", status.fault == Error::Ok ? "Fault: none" : message(status.fault)};
            for (int i = 0; i < 4; ++i) text(2, 23 + 12 * i, lines[top + i], 24, true);
            display.drawBox(125, 16 + top * 11, 3, 12);
        }
        frame();
        Key key = button();
        if (key >= Ok) return;
        if (key == Up && top) --top;
        if (key == Down && top < 3) ++top;
    }
}

struct Terminal {
    char lines[16][25]{};
    int count = 1, column = 0, scroll = 0;
    void newline() {
        if (count == 16) memmove(lines, lines + 1, sizeof(lines) - sizeof(lines[0]));
        else ++count;
        lines[count - 1][0] = 0;
        column = 0;
        if (scroll && scroll + 4 < count) ++scroll;
    }
    void put(uint8_t c) {
        if (c == '\n') return newline();
        if (c < 32 || c > 126) return;
        if (column == 24) newline();
        lines[count - 1][column++] = c;
        lines[count - 1][column] = 0;
    }
};

void output() {
    Terminal log;
    uint32_t cursor = 0;
    bool lost = false;
    while (true) {
        for (int i = 0; i < 4; ++i) {
            EC::Reply packet{};
            Error e = C3EC::vmOutput(cursor, packet);
            if (e != Error::Ok) return note(message(e));
            uint32_t start;
            memcpy(&start, packet.data, 4);
            if (start != cursor) lost = true;
            cursor = start + packet.length - 4;
            for (int j = 4; j < packet.length; ++j) log.put(packet.data[j]);
            if (packet.length < EC::Payload) break;
        }
        title(lost ? "Guest Output / gap" : "Guest Output");
        int first = log.count - 4 - log.scroll;
        if (first < 0) first = 0;
        if (!cursor) text(3, 33, "No output yet");
        for (int i = 0; i < 4 && i + first < log.count; ++i)
            text(2, 23 + 12 * i, log.lines[i + first]);
        frame();
        Key key = button();
        if (key >= Ok) return;
        if (key == Up && log.scroll + 4 < log.count) ++log.scroll;
        if (key == Down && log.scroll) --log.scroll;
    }
}
}

void runC3VM() {
    Serial.println("[C3VM] Launcher opened");
    const char* menu[] = {"Load Program", "Start / Resume VM", "Stop VM", "VM Monitor",
                          "Guest Output", "Exit"};
    int selected = 0;
    while (true) {
        title("C3VM Lite   v1.0");
        int top = selected > 3 ? selected - 3 : 0;
        for (int i = 0; i < 4; ++i) row(i, menu[top + i], top + i == selected);
        display.drawBox(125, 16 + selected * 8, 3, 6);
        frame();
        Key key = button();
        if (key == Back || (key == Ok && selected == 5)) break;
        if (key == Up) selected = (selected + 5) % 6;
        if (key == Down) selected = (selected + 1) % 6;
        if (key != Ok) continue;
        Serial.printf("[C3VM] Menu: %s\n", menu[selected]);
        if (selected == 0) browser();
        else if (selected == 3) monitor();
        else if (selected == 4) output();
        else {
            VM::Status status{};
            Error e = command(selected == 1 ? VM::VM_START : VM::VM_STOP, status);
            if (status.phase == Phase::Fault) note(message(status.fault));
            else if (e != Error::Ok) note(message(e));
            else if (status.phase == Phase::Empty) note("No program loaded");
            else note(VM::name(status.phase));
        }
    }
    Serial.println("[C3VM] Launcher closed");
    display.setFontMode(0);
}
