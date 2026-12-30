#include "Terminal.h"

#include <LittleFS.h>
#include <esp_sleep.h>
#include <esp_task_wdt.h>

#include <memory>

#include "C3NET.h"
#include "Policy.h"
#include "Session.h"
#include "component/C3EC.h"
#include "component/service.h"
#include "config/config.h"

namespace rcpm {
static void quoted(const char* s) {
    Serial.write('"');
    for (; *s; ++s) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') Serial.write('\\');
        if (c < 32 || c >= 127)
            Serial.printf("\\u%04x", unsigned(c));
        else
            Serial.write(c);
    }
    Serial.write('"');
}

void Session::emit(const char* tag, const char* fmt, ...) {
    if (args.has("quiet") && strcmp(tag, "ERROR") && strcmp(tag, "STATUS") && strcmp(tag, "PROMPT"))
        return;
    char msg[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    unsigned long elapsed = millis() - start;
    if (json()) {
        Serial.printf("{\"ms\":%lu,\"tag\":", elapsed);
        quoted(tag);
        Serial.print(",\"message\":");
        quoted(msg);
        Serial.println("}");
    } else {
        for (char* p = msg; *p; ++p)
            if ((unsigned char)*p < 32 || *p == 127) *p = '?';
        Serial.printf("[%lu.%03lus] %-7s %s\n", elapsed / 1000, elapsed % 1000, tag, msg);
    }
    if (!live) esp_task_wdt_reset();
}
int Session::fail(const char* msg, int status) {
    emit("ERROR", "%s", msg);
    return status;
}
bool Session::poll(bool action) {
    if (!live) esp_task_wdt_reset();
    delay(1);
    const unsigned long budget = readingPrompt && (args.is("wifi connect") || args.is("wifi reconnect"))
                                     ? 120000UL : args.timeout;
    if (millis() - timeoutStart >= budget) interrupted = Timeout;
    if (!readingPrompt && Serial.peek() == '\n') Serial.read();
    if ((action && !digitalRead(BUTTON_ACTION)) || Serial.peek() == 3) {
        if (Serial.peek() == 3) Serial.read();
        interrupted = Cancelled;
    }
    return interrupted == 0;
}
bool Session::prompt(char* dst, size_t cap, const char* text) {
    struct InputScope {
        Session& session;
        bool separate;
        ~InputScope() {
            session.readingPrompt = false;
            if (separate) session.timeoutStart = millis();
        }
    } scope{*this, args.is("wifi connect") || args.is("wifi reconnect")};
    // Keep log timestamps relative to dispatch, independent of the Wi-Fi deadline.
    if (scope.separate) timeoutStart = millis();
    readingPrompt = true;
    emit("PROMPT", "%s", text);
    size_t n = 0;
    bool overflow = false;
    while (poll()) {
        int c = Serial.read();
        if (c < 0) continue;
        if (c == '\r' || c == '\n') {
            if (!n && !overflow) continue;
            dst[n] = 0;
            return !overflow;
        }
        if (c == 8 || c == 127) {
            if (n) dst[--n] = 0;
        } else if (c >= 32 && n + 1 < cap)
            dst[n++] = char(c);
        else
            overflow = true;
    }
    return false;
}
bool Session::allow() {
    if (dry()) return false;
    if ((!args.cmd->confirm && !args.has("save")) || confirmed) return true;
    char answer[8] = {};
    confirmed =
        prompt(answer, sizeof(answer), "Type YES on a separate line to confirm, Ctrl-C cancels") &&
        !strcmp(answer, "YES");
    if (!confirmed && !interrupted) interrupted = Cancelled;
    return confirmed;
}

// A running OS owns the filesystem, services, network and hardware.
static bool availableLive(const char* name) {
    static const char* const allowed[] = {
        "help", "history", "cls", "hwinfo", "cpu info", "mem", "mem info",
        "i2c status", "sensor list", "power status", "ver", "kernel info",
        "config list", "config get", "config validate", "ec status", "ec history",
        "fs info", "fs check", "dir", "cd", "pwd", "stat", "type"
    };
    for (auto item : allowed) if (!strcmp(item, name)) return true;
    return false;
}

static int help(Session& s, const char* prefix) {
    unsigned hits = 0;
    size_t n = strlen(prefix);
    for (const auto& c : commands) {
        if (s.live && !availableLive(c.name)) continue;
        if (n && (strncasecmp(c.name, prefix, n) || (c.name[n] && c.name[n] != ' '))) continue;
        s.emit("HELP", "%s %s  %s%s", c.name, c.options, c.help, c.confirm ? " [YES]" : "");
        ++hits;
        if (!s.poll()) return s.interrupted;
    }
    if (!hits) return s.fail("unknown help topic", Usage);
    s.emit("HELP", "!required ?optional +flag; use --name value. First value may be positional.");
    s.emit("HELP", "--help -h --verbose -v --quiet -q --json -j --timeout -t ms --dry-run -n");
    return OK;
}
static int shell(Session& s) {
    const Args& a = s.args;
    if (a.is("help")) return help(s, a.get("command", ""));
    if (a.is("history")) {
        for (unsigned i = 0; i < s.historySize; ++i) s.emit("HISTORY", "%s", s.history[i]);
        return OK;
    }
    if (a.is("cls")) {
        if (!s.dry() && !s.json()) Serial.print("\033[2J\033[H");
        return OK;
    }
    Leave target = Leave::Menu;
    if (a.is("boot")) {
        if (!strcmp(a.get("mode"), "safe"))
            target = Leave::Safe;
        else if (!strcmp(a.get("mode"), "normal"))
            target = Leave::Normal;
        else
            return s.fail("expected normal or safe", Usage);
    }
    if (a.is("reboot")) target = Leave::Restart;
    if (a.is("shutdown")) target = Leave::Sleep;
    if (s.allow()) s.leave = target;
    return OK;
}

struct Resources {
    const Session& session;
    bool mounted() const { return session.mounted; }
    bool online() const { return C3EC::online(); }
    bool services() const { return getServiceCount() > 0; }
    bool connected() const { return C3NET::connected(); }
};

int Session::execute(char* line) {
    Resources resources{*this};
    start = timeoutStart = millis();
    interrupted = 0;
    confirmed = false;
    const char* error = args.parse(line);
    static const Handler handlers[] = {shell,   hardware, systemCommands,
                                       storage, network,  subsystem};
    int code;
    if (error)
        code = fail(error, Usage);
    else if (live && !availableLive(args.cmd->name))
        code = fail("Boot RCPM only. Use help for live commands.", Unavailable);
    else if (args.has("help"))
        code = help(*this, args.cmd->name);
    else if (const char* missing = unavailable(args, resources))
        code = fail(missing, Unavailable);
    else
        code = handlers[unsigned(args.cmd->group)](*this);
    if (interrupted) code = fail(interrupted == Timeout ? "timeout" : "cancelled", interrupted);
    // Store only string literals from the registry, never input or arguments.
    if (!error && remember(args)) {
        if (historySize == 6) {
            memmove(history, history + 1, 5 * sizeof(history[0]));
            --historySize;
        }
        history[historySize++] = args.cmd->name;
    }
    log[events++ % 24] = {millis(), args.cmd ? args.cmd->name : "parse", code};
    if (json())
        Serial.printf("{\"ms\":%lu,\"tag\":\"STATUS\",\"status\":%d,\"dry_run\":%s}\n",
                      millis() - start, code, dry() ? "true" : "false");
    else
        emit("STATUS", "%d %s", code, code ? "failed" : dry() ? "dry-run" : "success");
    return code;
}

static void screen(const char* cmd, int code) {
    if (!i2cMutex) return;
    display.clearBuffer();
    display.setFont(u8g2_font_5x7_tr);
    display.setDrawColor(1);
    display.drawStr(1, 9, "RCPM / C3-DOS");
    display.drawStr(1, 21, "Serial 115200  help");
    display.drawStr(1, 33, cmd);
    display.drawStr(1, 45, code ? "Error: see serial" : "Ready");
    display.drawStr(1, 61, "ACTION: cancel / exit");
    display.sendBuffer();
}
static void console(Session& s) {
    char line[MaxLine] = {};
    size_t n = 0;
    bool overflow = false, masked = false;
    unsigned escape = 0, cursor = s.historySize;
    screen("Recovery console", 0);
    Serial.println("RCPM 115200 | help | Tab | arrows | Ctrl-C | use --ask-pass");
    while (s.leave == Leave::Stay) {
        esp_task_wdt_reset();
        if (!digitalRead(BUTTON_ACTION)) {
            while (!digitalRead(BUTTON_ACTION)) {
                esp_task_wdt_reset();
                delay(10);
            }
            break;
        }
        int c = Serial.read();
        if (c < 0) {
            delay(2);
            continue;
        }
        if (c == '\r' && Serial.peek() == '\n') Serial.read();
        if (c == 3 || c == '\r' || c == '\n') {
            if (!n && !overflow && c != 3) continue;
            if (overflow)
                Serial.println("ERROR 2: line too long or invalid input");
            else if (c != 3) {
                int status = s.execute(line);
                screen(s.args.cmd ? s.args.cmd->name : "Invalid input", status);
                if (s.interrupted == Cancelled)
                    while (!digitalRead(BUTTON_ACTION)) {
                        esp_task_wdt_reset();
                        delay(5);
                    }
            }
            wipe(line, sizeof(line));
            cursor = s.historySize;
            n = escape = 0;
            masked = overflow = false;
            continue;
        }
        if (overflow) continue;
        if (c == 27) {
            escape = 1;
            continue;
        }
        if (escape) {
            if (escape == 1 && c == '[') {
                escape = 2;
                continue;
            }
            if (!masked && escape == 2 && (c == 'A' || c == 'B')) {
                if (c == 'A' && cursor) --cursor;
                if (c == 'B' && cursor < s.historySize) ++cursor;
                wipe(line, sizeof(line));
                strcpy(line, cursor < s.historySize ? s.history[cursor] : "");
                n = strlen(line);
                Serial.printf("\r\033[K%s", line);
            }
            escape = 0;
        } else if (c == '\t' && !masked) {
            const char* match = nullptr;
            for (const auto& cmd : commands)
                if (!strncmp(cmd.name, line, n)) {
                    if (match) {
                        match = nullptr;
                        break;
                    }
                    match = cmd.name;
                }
            if (match) {
                Serial.printf("\r\033[K%s", match);
                strcpy(line, match);
                n = strlen(line);
            }
        } else if (c == 8 || c == 127) {
            if (n) line[--n] = 0;
        } else if (c >= 32 && n + 1 < sizeof(line)) {
            line[n++] = char(c);
            line[n] = 0;
            if (strstr(line, "--pass")) masked = true;
            // The host owns line echo. Do not echo secrets, including malformed input.
        } else
            overflow = true;
    }
    wipe(line, sizeof(line));
}
}  // namespace rcpm

ConsoleExit runC3DOS() {
    using namespace rcpm;
    std::unique_ptr<Session> s(new (std::nothrow) Session);
    if (!s) {
        Serial.println("RCPM: insufficient RAM");
        return ConsoleExit::Menu;
    }
    s->mounted = mount(LittleFS);
    const unsigned previous = getCpuFrequencyMhz();
    const bool ownsService = prepareServices();
    do {
        console(*s);
        if (!ownsService || finishServices()) break;
        s->leave = Leave::Stay;
        Serial.println("WiFiMonitor is still stopping; retry exit.");
    } while (true);
    closeNetwork();
    if (getCpuFrequencyMhz() != previous) setCpuFrequencyMhz(previous);
    if (s->contrast >= 0 && i2cMutex) display.setContrast(200);
    if (!s->mounted) mount(LittleFS);
    Serial.flush();
    switch (s->leave) {
        case Leave::Normal:
            return ConsoleExit::Normal;
        case Leave::Safe:
            return ConsoleExit::Safe;
        case Leave::Restart:
            ESP.restart();
            break;
        case Leave::Sleep:
            esp_deep_sleep_start();
            break;
        default:
            break;
    }
    return ConsoleExit::Menu;
}
