#pragma once
#include "Registry.h"
namespace rcpm {
enum Result { OK = 0, Failed = 1, Usage = 2, Unavailable = 3, Cancelled = 4, Timeout = 5 };
enum class Leave { Stay, Menu, Normal, Safe, Restart, Sleep };
struct Session {
    Args args;
    Leave leave = Leave::Stay;
    unsigned long start = 0, timeoutStart = 0;
    bool live = false;
    bool mounted = false, writable = false;
    char cwd[96] = "/";
    int contrast = -1;
    const char* history[6] = {};
    unsigned historySize = 0;
    struct Event {
        unsigned long time;
        const char* command;
        int status;
    };
    Event log[24] = {};
    unsigned events = 0;
    int interrupted = 0;
    bool confirmed = false, readingPrompt = false;
    bool dry() const { return args.has("dry-run"); }
    bool verbose() const { return args.has("verbose"); }
    bool json() const { return args.has("json"); }
    void emit(const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    int fail(const char* message, int status = Failed);
    bool poll(bool action = true);
    bool allow();
    bool prompt(char* dst, size_t capacity, const char* text);
    int execute(char* line);
};
using Handler = int (*)(Session&);
int hardware(Session&);
int systemCommands(Session&);
int storage(Session&);
int network(Session&);
int subsystem(Session&);
void closeNetwork();
bool prepareServices();
bool finishServices();
inline void wipe(void* data, size_t n) {
    volatile unsigned char* p = static_cast<volatile unsigned char*>(data);
    while (n--) *p++ = 0;
}
}  // namespace rcpm
