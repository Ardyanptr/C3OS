#pragma once
#include <Arduino.h>
#include <LittleFS.h>

#include <vector>

namespace Prism {
constexpr int MaxSlots = 6;
constexpr uint32_t Reserve = 65536;
constexpr const char* Root = "/prism";
constexpr const char* Imports = "/prism/import";
constexpr const char* Images = "/prism/images";
constexpr const char* Volumes = "/prism/volumes";
constexpr const char* Stage = "/prism/.stage";
enum Permission {
    Screen = 1,
    Input = 2,
    System = 4,
    Storage = 8,
    Sensor = 16,
    Network = 32,
    Notify = 64
};
constexpr const char* Permissions[] = {"display", "input",   "system.info", "storage",
                                       "sensor",  "network", "notification"};
struct Manifest {
    String id, name, version, runtime, entry, mode;
    uint8_t digest[32] = {};
    uint32_t memory = 24576, interval = 100, budget = 10000;
    uint8_t grants = 0;
    bool shortcut = false, always = false;
    uint8_t retries = 0;
    uint32_t retryDelay = 2000;
};
bool prepareStorage();
bool readImage(const String& dir, Manifest& m, String& error);
bool stagePackage(const String& path, Manifest& m, String& error);
bool commitPackage(const Manifest& m);
bool unchanged(const String& dir, const Manifest& m);
bool eraseDir(const String& dir);
std::vector<String> list(const char* dir, bool imports = false);
String pathFor(const char* base, const String& id);
String wasmStatus();

enum class State { Empty, Stopped, Starting, Running, Paused, Failed };
enum class Action { Start, Stop, Pause, Resume, Restart, Remove };
struct Line {
    uint8_t x, y;
    char text[26];
};
struct View {
    char id[9] = {}, image[33] = {};
    bool hasDisplay = false;
    bool shortcut = false, retryPending = false;
    char name[33] = {};
    uint8_t retries = 0;
    State state = State::Empty;
    uint32_t used = 0, limit = 0, elapsed = 0;
    uint32_t launched = 0, workUs = 0;
    Line lines[7] = {};
    uint8_t count = 0;
    char logs[8][26] = {};
    uint32_t archiveSeq = 0;
    uint8_t archived = 0;
};
struct Instance {
    View view;
    Manifest spec;
    void* vm = nullptr;
    TaskHandle_t worker = nullptr;
    volatile uint32_t ticks = 0;
    uint32_t started = 0, next = 0;
    int command = -1;
    bool visible = false;
    uint8_t key = 0;
    uint32_t retryAt = 0;
    bool pausedBySleep = false, completed = false;
    int listener = -1, client = -1;
    uint32_t clientSince = 0;
    SemaphoreHandle_t finished = nullptr;
    char notice[26] = {};
    uint8_t bank = 6;
    uint32_t lastArchive = 0;
    void log(const char* msg);
};
bool luaStart(Instance& c);
bool luaCall(Instance& c, const char* callback, const char* arg = nullptr);
void luaStop(Instance& c);
bool nativeStart(Instance& c);
void nativeStop(Instance& c);

void publishDistance(uint16_t mm);
int distance();
void safeBoot();
void lightSleep(bool sleeping);
void shutdown();
bool nativeTick(Instance& c);
bool nativePause(Instance& c, bool paused);
struct Link {
    int slot;
    char label[24];
};
struct Profile {
    uint32_t lastTick = 0, worstMicros = 0, spareStack = 0, residualBytes = 0;
};
class Engine {
   public:
    static Engine& get();
    bool begin();
    Profile profile();
    bool ready() const { return scheduler != nullptr; }
    int links(Link* out, bool pinned);
    bool pin(int slot);
    bool notification(char* out, size_t size);
    void power(int mode);
    int create(const String& image);
    bool request(int slot, Action action, const char* expected = nullptr, uint32_t launched = 0);
    bool snapshot(int slot, View& out);
    void focus(int slot, uint8_t key = 0);
    bool inUse(const String& id, bool volume);
    void logs(View& out);
    bool older(int slot, uint32_t sequence, char* text);
    void configure(int maxActive, bool animate);
    int cap = MaxSlots;
    bool animations = true;

   private:
    Instance slots[MaxSlots], history;
    Profile metrics;
    SemaphoreHandle_t mutex = nullptr;
    TaskHandle_t scheduler = nullptr;
    int requestedPower = 0, powerState = 0;
    char pending[26] = {};
    void applyPower();
    void failure(Instance& c);
    void retry(Instance& c);
    void step(Instance& c);
    bool admit(Instance& c);
    void release(Instance& c, bool failed);
};
}  // namespace Prism
