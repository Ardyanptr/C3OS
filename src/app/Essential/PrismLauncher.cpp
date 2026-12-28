#include "PrismLauncher.h"

#include <esp_task_wdt.h>

#include "component/process_manager.h"
#include "system16/prism/Prism.h"

namespace {
using namespace Prism;
using Items = std::vector<String>;
constexpr int Back = 4;

void frame() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) esp_task_wdt_reset();
    display.sendBuffer();
    appHeartBeat();
    delay(16);
}

// Emit a single event on release, including when entering from File Manager.
int button() {
    static int held = 0;
    static uint32_t since = 0;
    const int pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};
    int down = 0;
    for (int i = 0; i < 4; ++i)
        if (!digitalRead(pins[i])) down = i + 1;
    if (down) {
        if (down != held) since = millis();
        held = down;
        return 0;
    }
    int key = held;
    held = 0;
    return millis() - since >= 24 ? key : 0;
}

void cube(int x, int y, int r) {
    int h = r / 2;
    display.drawLine(x, y - r, x + r, y - h);
    display.drawLine(x, y - r, x - r, y - h);
    for (int d : {-1, 1}) {
        display.drawLine(x, y, x + d * r, y - h);
        display.drawLine(x + d * r, y - h, x + d * r, y + h);
        display.drawLine(x, y + r, x + d * r, y + h);
    }
    display.drawVLine(x, y, r);
}

void title(const String& label) {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFontMode(1);
    display.setFont(u8g2_font_5x7_tr);
    cube(6, 6, 5);
    display.drawStr(16, 10, label.substring(0, 22).c_str());
    display.drawHLine(0, 14, 128);
}

void note(const String& msg) {
    title("Prism Engine");
    display.drawStr(3, 36, msg.substring(0, 25).c_str());
    display.drawStr(3, 59, "OK / ACTION  Close");
    do {
        frame();
    } while (button() < 3);
}

float ease(uint32_t start) {
    if (!Engine::get().animations) return 1;
    float t = (millis() - start) / 155.0f;
    if (t >= 1) return 1;
    float u = 1 - t;
    return 1 - u * u * u;
}

int menu(const String& heading, const Items& rows, int selected = 0) {
    if (rows.empty()) {
        note("Nothing here yet");
        return -1;
    }
    int n = rows.size();
    if (selected >= n || selected < 0) selected = 0;
    uint32_t entered = millis(), moved = entered;
    int previous = selected % 4;
    while (true) {
        title(heading);
        int top = selected / 4 * 4;
        int pos = selected - top;
        int x = 1 + (int)((1 - ease(entered)) * 35);
        int y = 16 + previous * 12 + (int)((pos - previous) * 12 * ease(moved));
        display.drawRBox(x, y, 121, 11, 3);
        display.setDrawColor(2);
        for (int i = 0; i < 4 && i + top < n; ++i)
            display.drawStr(x + 4, 24 + 12 * i, rows[i + top].substring(0, 23).c_str());
        display.setDrawColor(1);
        if (n > 4) {
            display.drawVLine(126, 16, 47);
            display.drawBox(125, 16 + selected * 41 / (n - 1), 3, 6);
        }
        frame();
        int k = button();
        if (k == Back) return -1;
        if (k == 3) return selected;
        if (k) {
            previous = pos;
            selected = (selected + (k == 1 ? n - 1 : 1)) % n;
            moved = millis();
        }
    }
}

bool confirm(const String& msg) { return menu(msg, {"Cancel", "Confirm"}) == 1; }

void install(const String& path) {
    Manifest m;
    String error;
    title("Checking package...");
    frame();
    if (!stagePackage(path, m, error)) return note(error);
    Items rows = {"Cancel", m.name, m.id, m.runtime + " v" + m.version, m.mode};
    if (m.runtime == "lua") rows.push_back(String(m.memory / 1024) + " KB Lua heap");
    for (int i = 0; i < 7; ++i)
        if (m.grants & (1 << i)) rows.push_back(String("+ ") + Permissions[i]);
    rows.push_back("Allow & install");
    int selection = 0;
    do {
        selection = menu("Install permissions", rows, selection);
    } while (selection > 0 && selection < (int)rows.size() - 1);
    if (selection <= 0) {
        eraseDir(Stage);
        return;
    }
    if (!commitPackage(m)) {
        eraseDir(Stage);
        return note("Install failed");
    }
    note("Installed in Images");
}

void packages() {
    Items files = list(Imports, true);
    if (files.empty()) return note("Empty /prism/import");
    int n = menu("Local packages", files);
    if (n >= 0) install(pathFor(Imports, files[n]));
}

const char* state(State s) {
    const char* labels[] = {"Empty", "Stopped", "Starting", "Running", "Paused", "Failed"};
    return labels[(int)s];
}

void logs(int slot) {
    auto& engine = Engine::get();
    View v;
    int offset = 0, loaded = -1;
    uint32_t lastSeq = 0;
    char older[5][26] = {};
    while (true) {
        if (slot < 0)
            engine.logs(v);
        else if (!engine.snapshot(slot, v))
            return;
        title(slot < 0 ? "Engine logs" : "Container logs");
        if (offset > 3 && (loaded != offset || lastSeq != v.archiveSeq)) {
            for (int i = 0; i < 5; ++i)
                if (i + offset >= 8 &&
                    !engine.older(slot, v.archiveSeq - (i + offset - 8), older[i]))
                    strcpy(older[i], "[EC unavailable]");
            loaded = offset;
            lastSeq = v.archiveSeq;
        }
        for (int i = 0; i < 5; ++i)
            display.drawStr(1, 24 + i * 9, i + offset < 8 ? v.logs[i + offset] : older[i]);
        frame();
        int k = button();
        if (k >= 3) return;
        if (k == 1 && offset > 0) offset--;
        if (k == 2 && offset < 3 + v.archived) offset++;
    }
}

void openView(int slot) {
    auto& engine = Engine::get();
    View v;
    engine.focus(slot);
    while (engine.snapshot(slot, v) && v.state == State::Running) {
        display.clearBuffer();
        display.setFont(u8g2_font_5x7_tr);
        if (!v.count) display.drawStr(4, 32, "Waiting for display...");
        for (int i = 0; i < v.count; ++i)
            display.drawStr(v.lines[i].x, v.lines[i].y, v.lines[i].text);
        frame();
        int k = button();
        if (k == Back) break;
        if (k) engine.focus(slot, k);
    }
    engine.focus(-1);
}

void inspect(int slot) {
    auto& engine = Engine::get();
    View v;
    int choice = 0;
    while (engine.snapshot(slot, v)) {
        bool active = v.retryPending || v.state == State::Running || v.state == State::Paused;
        Items actions = {active ? "Stop" : "Start",
                         "Open",
                         "Inspect",
                         "Live logs",
                         v.state == State::Paused ? "Resume" : "Pause",
                         "Restart",
                         "Remove",
                         v.shortcut ? "Unpin shortcut" : "Pin shortcut"};
        choice = menu(String(v.id) + " " + (v.retryPending ? "Retrying" : state(v.state)), actions,
                      choice);
        if (choice < 0) return;
        if (choice == 7) {
            if (!engine.pin(slot)) note("Cannot save shortcut");
        } else if (choice == 1) {
            if (!v.hasDisplay)
                note("No display permission");
            else if (v.state == State::Running)
                openView(slot);
            else
                note("Start or resume first");
        } else if (choice == 2) {
            while (engine.snapshot(slot, v)) {
                title(v.image);
                display.drawStr(3, 25, v.id);
                display.drawStr(65, 25, state(v.state));
                display.drawStr(3, 37, ("RAM " + String(v.used) + "/" + String(v.limit)).c_str());
                display.drawFrame(3, 41, 122, 6);
                if (v.limit) display.drawBox(4, 42, 120 * v.used / v.limit, 4);
                display.drawStr(3, 59,
                                (String(v.elapsed / 1000) + "s   Retries " + v.retries).c_str());
                frame();
                if (button() >= 3) break;
            }
        } else if (choice == 3)
            logs(slot);
        else {
            Action a = choice == 0   ? (active ? Action::Stop : Action::Start)
                       : choice == 4 ? (v.state == State::Paused ? Action::Resume : Action::Pause)
                       : choice == 5 ? Action::Restart
                                     : Action::Remove;
            if (a == Action::Remove && !confirm("Remove? Keep volume")) continue;
            if (!engine.request(slot, a))
                note("Check state / stop first");
            else
                delay(45);
        }
    }
}

void containers() {
    auto& engine = Engine::get();
    while (true) {
        Items rows;
        int ids[MaxSlots];
        View v;
        for (int i = 0; i < MaxSlots; ++i) {
            if (!engine.snapshot(i, v)) continue;
            ids[rows.size()] = i;
            rows.push_back(String(v.id).substring(0, 4) + " " + state(v.state) + " " + v.image);
        }
        if (rows.empty()) return note("Create from Images");
        int i = menu("Containers", rows);
        if (i < 0) return;
        inspect(ids[i]);
    }
}

void library(bool volumes) {
    auto& engine = Engine::get();
    const char* base = volumes ? Volumes : Images;
    while (true) {
        Items items = list(base);
        if (!volumes) items.insert(items.begin(), "+ Scan packages");
        int n = menu(volumes ? "Volumes" : "Images", items);
        if (n < 0) return;
        if (!volumes && !n) {
            packages();
            continue;
        }
        String id = items[n], dir = pathFor(base, id);
        int op = volumes ? menu(id, {"Browse", "Delete volume"})
                         : menu(id, {"Create container", "Delete image", "Inspect image"});
        if (op < 0) continue;
        if (op == 1) {
            if (engine.inUse(id, volumes))
                note("In use by container");
            else if (confirm("Delete permanently?") && !eraseDir(dir))
                note("Cannot delete");
        } else if (volumes) {
            Items files;
            File f = LittleFS.open(dir);
            size_t total = 0;
            while (File item = f.openNextFile()) {
                total += item.size();
                if (files.size() < 16)
                    files.push_back(String(item.name()) + " " + item.size() + "B");
            }
            menu(String(total) + " bytes", files);
        } else if (op == 2) {
            Manifest m;
            String error;
            if (!readImage(dir, m, error))
                note(error);
            else
                menu(m.name, {m.version, m.runtime, m.mode, m.entry});
        } else {
            int slot = engine.create(id);
            if (slot < 0)
                note("Full or invalid image");
            else
                inspect(slot);
        }
    }
}

void diagnostics() {
    Profile p;
    uint32_t refreshed = 0;
    while (true) {
        if (!refreshed || millis() - refreshed > 500) {
            p = Engine::get().profile();
            refreshed = millis();
        }
        title("Runtime diagnostics");
        char line[32];
        snprintf(line, sizeof(line), "Free %u  Max %u K", ESP.getFreeHeap() / 1024,
                 ESP.getMaxAllocHeap() / 1024);
        display.drawStr(2, 24, line);
        snprintf(line, sizeof(line), "Stack spare %lu B", (unsigned long)p.spareStack);
        display.drawStr(2, 33, line);
        snprintf(line, sizeof(line), "Slowest step %lu us", (unsigned long)p.worstMicros);
        display.drawStr(2, 42, line);
        snprintf(line, sizeof(line), "VM residual %lu B", (unsigned long)p.residualBytes);
        display.drawStr(2, 51, line);
        snprintf(line, sizeof(line), "Last tick %lu ms", (unsigned long)(refreshed - p.lastTick));
        display.drawStr(2, 60, line);
        frame();
        if (button() >= 3) return;
    }
}

void settings() {
    auto& e = Engine::get();
    while (true) {
        int n =
            menu("Settings",
                 {"Active limit: " + String(e.cap), e.animations ? "Motion: smooth" : "Motion: off",
                  "WASM feasibility", "Clear install cache", "Diagnostics", "About"});
        if (n < 0) return;
        if (!n) e.configure(e.cap % MaxSlots + 1, e.animations);
        if (n == 1) e.configure(e.cap, !e.animations);
        if (n == 2) note(wasmStatus());
        if (n == 3) note(eraseDir(Stage) ? "Cache cleared" : "Busy");
        if (n == 4) diagnostics();
        if (n == 5) note("Prism / Phase 6");
    }
}

void dashboard() {
    auto& engine = Engine::get();
    uint32_t start = millis();
    if (engine.animations) {
        do {
            display.clearBuffer();
            cube(64, 24, 4 + (int)(12 * ease(start)));
            display.setFont(u8g2_font_5x7_tr);
            display.drawStr(34, 56, "PRISM ENGINE");
            frame();
        } while (millis() - start < 500);
    }
    int tab = 0;
    int imports = list(Imports, true).size();
    uint32_t refreshed = 0;
    uint32_t diskTotal = LittleFS.totalBytes(), diskUsed = LittleFS.usedBytes();
    const char* pages[] = {"Containers", "Images", "Volumes", "Live logs", "Settings"};
    while (true) {
        int active = 0, count = 0;
        View v;
        for (int i = 0; i < MaxSlots; ++i) {
            if (!engine.snapshot(i, v)) continue;
            count++;
            if (v.state == State::Running) active++;
        }
        title("PRISM ENGINE");
        display.drawStr(90, 10, (String(active) + "/" + count + " RUN").c_str());
        if (millis() - refreshed > 3000) {
            imports = list(Imports, true).size();
            diskUsed = LittleFS.usedBytes();
            refreshed = millis();
        }
        uint32_t total[] = {ESP.getHeapSize(), diskTotal};
        uint32_t used[] = {total[0] - ESP.getFreeHeap(), diskUsed};
        for (int i = 0; i < 2; ++i) {
            int y = 19 + i * 13;
            int pct = total[i] ? used[i] * 100 / total[i] : 0;
            display.drawStr(3, y + 6, i ? "FS" : "RAM");
            display.drawFrame(25, y, 73, 7);
            display.drawBox(26, y + 1, pct * 71 / 100, 5);
            display.drawStr(103, y + 6, (String(pct) + "%").c_str());
        }
        display.drawRBox(1, 46, 126, 17, 4);
        display.setDrawColor(0);
        display.drawStr(6, 58, pages[tab]);
        if (tab == 1) display.drawStr(42, 58, (String(imports) + " local").c_str());
        display.drawStr(104, 58, (String(tab + 1) + "/5").c_str());
        display.setDrawColor(1);
        frame();
        int k = button();
        if (k == Back) return;
        if (k == 1 || k == 2) tab = (tab + (k == 1 ? 4 : 1)) % 5;
        if (k != 3) continue;
        if (tab == 0) containers();
        if (tab == 1 || tab == 2) library(tab == 2);
        if (tab == 3) logs(-1);
        if (tab == 4) settings();
    }
}
}  // namespace

void runPrismLauncher() {
    if (!Prism::Engine::get().begin()) return note("Check storage / heap");
    dashboard();
}

void openPrismPackage(const char* path) {
    if (!Prism::Engine::get().begin()) return note("Check storage / heap");
    install(path);
}

void openPrismSlot(int slot, bool launch) {
    auto& e = Prism::Engine::get();
    Prism::View v;
    if (!e.ready() || !e.snapshot(slot, v)) return;
    if (launch) {
        if (v.state != Prism::State::Running) {
            auto action =
                v.state == Prism::State::Paused ? Prism::Action::Resume : Prism::Action::Start;
            if (e.request(slot, action)) {
                delay(35);
                if (!e.snapshot(slot, v)) return;
            }
        }
        if (v.hasDisplay && v.state == Prism::State::Running) return openView(slot);
    }
    inspect(slot);
}
