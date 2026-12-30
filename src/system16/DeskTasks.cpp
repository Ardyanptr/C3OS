#include "DeskTasks.h"
#include "component/C3EC.h"
#include "component/process_manager.h"
#include "component/rp2040link.h"
#include "prism/Prism.h"
#include "esp826.h"
#include "esp_freertos_hooks.h"
#include "freertos/task_snapshot.h"
#include "../../../shared/ChipLink.h"

namespace {
constexpr unsigned Capacity = 48;
struct Row {
    TaskHandle_t handle;
    char name[configMAX_TASK_NAME_LEN];
    int pid, cpu, stack, systemId;
    uint32_t since;
    const char* state;
    unsigned canStop;
};
struct Sample {
    TaskHandle_t handle;
    volatile uint32_t ticks;
    int systemId;
    uint32_t since;
};
Sample samples[Capacity];
struct Program {
    TaskHandle_t owner;
    char path[192];
};
// File Manager and the CHIP-8 launcher can each own one active file.
static Program programs[2], active[2];
static int nextSystemId;

volatile unsigned sampleCount, remaining;
volatile uint32_t ticks, idleTicks;
TaskHandle_t idle;
static volatile uint32_t uartAt, heapAt, uptimeAt, remoteHeap, remoteSeconds;

// Single-core C3. Only sample while Desk is polling. No allocation or logging in ISR.
void IRAM_ATTR sampleTick() {
    if (!remaining) return;
    --remaining;
    ++ticks;
    TaskHandle_t task = xTaskGetCurrentTaskHandle();
    if (task == idle) ++idleTicks;
    for (unsigned i=0; i<sampleCount; ++i) {
        if (samples[i].handle == task) { ++samples[i].ticks; break; }
    }
}

// 1 = cooperative stop, 2 = launcher force-close for legacy apps.
unsigned stopMode(const Process& p) {
    if (p.state >= PROC_STOPPING) return 0;
    if (p.state == PROC_PARKED) return 1;
    const char* names[] = {"runStopwatch","runTimerApp","runHeapMonitor","runPongGame",
                            "runFlappyBird","runChip8","runOnlinePlayer","runFileManager","runBenchMyESP"};
    for (auto name : names) if (!strcmp(p.name,name)) return 1;
    return 2;
}

bool stopApp(int id, uint32_t since, bool force) {
    auto& pm = ProcessManager::instance();
    bool accepted = false;
    vTaskSuspendAll();
    for (auto p : pm.getProcesses()) {
        if (p->id != id || p->startTime != since) continue;
        auto mode = stopMode(*p);
        if (force != (mode == 2)) break;
        if (mode == 1) {
            auto state = p->state.exchange(PROC_STOPPING);
            if (state == PROC_PARKED || state == PROC_WAITING) xTaskNotifyGive(p->handle);
            accepted = true;
        } else if (mode == 2) accepted = queueAppTermination(id);
        break;
    }
    xTaskResumeAll();
    return accepted;
}

// Every registration has a new ID even if FreeRTOS reuses a TCB address.
// The wrapper unregisters before self-deletion. Only inspect this registry
// while the single-core scheduler is suspended.
static DeskWorker* workers[24];
bool stopBackground(int id, uint32_t since) {
    bool accepted = false;
    vTaskSuspendAll();
    for (auto w : workers) {
        if (w && w->id == id && w->started == since) {
            accepted = !w->signal->exchange(true);
            break;
        }
    }
    xTaskResumeAll();
    return accepted;
}

static Row rows[Capacity];
static TaskSnapshot_t snapshot[Capacity];
unsigned collect(uint32_t now, int& load) {
    static bool installed;
    if (!installed) {
        idle = xTaskGetIdleTaskHandle();
        installed = esp_register_freertos_tick_hook(sampleTick) == ESP_OK;
    }
    auto& pm = ProcessManager::instance();
    static const char* states[] = {"Running","Ready","Blocked","Suspended","Deleted","Unknown"};
    static const char* appStates[] = {"Foreground","Background","Waiting","Parked","Stopping","Finished","Killed"};
    UBaseType_t tcbSize;
    vTaskSuspendAll();
    remaining = 0;
    bool valid = installed && ticks >= configTICK_RATE_HZ/4;
    load = valid ? 1000-int(idleTicks*1000/ticks) : -1;
    memcpy(active, programs, sizeof active);
    unsigned count = uxTaskGetSnapshotAll(snapshot, Capacity, &tcbSize);
    unsigned n=0;
    for (unsigned i=0; i<count; ++i) {
        auto task = static_cast<TaskHandle_t>(snapshot[i].pxTCB);
        unsigned state = eTaskGetState(task);
        if (state >= eDeleted) continue;
        Row& r = rows[n++];
        r = {};
        r.handle = task;
        r.state = states[state];
        r.since = now;
        for (auto w : workers) if (w && w->handle == task) {
            r.systemId = w->id;
            r.since = w->started;
            r.canStop = !w->signal->load();
            if (!r.canStop) r.state = "Stopping";
            break;
        }
        r.cpu = -1;
        strlcpy(r.name, pcTaskGetName(task), sizeof r.name);
        for (char* c=r.name; *c; ++c) if (*c < 32) *c = '_';
        for (unsigned j=0; j<sampleCount; ++j) {
            if (samples[j].handle != task || (r.systemId && samples[j].systemId != r.systemId)) continue;
            r.systemId = samples[j].systemId;
            r.since = samples[j].since;
            if (valid) r.cpu = samples[j].ticks*1000/ticks;
            break;
        }
        if (!r.systemId) r.systemId = ++nextSystemId;
        // ESP-IDF stack watermarks are in bytes. Report peak use, never charge
        // global heap changes to whichever task happens to be in the foreground.
        uintptr_t base = uintptr_t(pxTaskGetStackStart(task));
        uintptr_t end = uintptr_t(snapshot[i].pxEndOfStack);
        int used = int(end-base+sizeof(StackType_t))-int(uxTaskGetStackHighWaterMark(task));
        r.stack = end >= base && used >= 0 ? used : -1;
        for (auto p : pm.getProcesses()) {
            if (p->handle != task || p->state >= PROC_FINISHED) continue;
            r.pid = p->id;
            r.since = p->startTime;
            r.state = appStates[p->state.load()];
            r.canStop = stopMode(*p);
            strlcpy(r.name, p->name, sizeof r.name);
            break;
        }
    }
    for (unsigned i=0; i<n; ++i) samples[i] = {rows[i].handle,0,rows[i].systemId,rows[i].since};
    sampleCount = n;
    ticks = idleTicks = 0;
    remaining = 3*configTICK_RATE_HZ;
    xTaskResumeAll();
    return n;
}

bool picoStats(uint32_t* result) {
    if (!C3EC::online()) return false;
    RP2040Link::BusLock bus;
    if (!bus.held) return false;
    uint32_t hz = Wire.getClock();
    Wire.setClock(400000);
    bool ok = true;
    for (uint8_t i=1; i<=3; ++i) {
        const uint8_t packet[] = {ChipLink::Tag, ChipLink::Metrics, i};
        Wire.beginTransmission(RP2040_I2C_ADDR);
        Wire.write(packet, sizeof packet);
        if (Wire.endTransmission()) { ok=false; break; }
        delayMicroseconds(180);
        if (Wire.requestFrom(uint8_t(RP2040_I2C_ADDR), uint8_t(5)) != 5) { ok=false; break; }
        uint8_t tag = Wire.read();
        uint32_t v=0;
        for (int j=0; j<4; ++j) v |= uint32_t(Wire.read()) << (8*j);
        if (tag != 0xd0+i) { ok=false; break; }
        result[i-1] = v;
    }
    Wire.setClock(hz);
    return ok;
}

void report() {
    uint32_t now = millis();
    int cpu;
    unsigned n = collect(now,cpu);
    uint32_t pico[3]{};
    bool measured = picoStats(pico);
    static uint32_t query;
    static bool heapNext = true;
    bool uart = uartAt && now-uartAt < 20000;
    if (uart && now-query > 1800 && ProcessManager::instance().getForegroundId() < 0) {
        sendCommand(heapNext ? "avr32:get-heap" : "avr32:get-uptime");
        heapNext = !heapNext;
        query = now;
    }
    int heap = heapAt && now-heapAt < 15000 ? int(remoteHeap) : -1;
    int seconds = uptimeAt && now-uptimeAt < 15000 ? int(remoteSeconds+(now-uptimeAt)/1000) : -1;
    Serial.printf("@D TM BEGIN %u %u %d %u %u %d %d %u %u %u %d %d %d %u\n",
        unsigned(now), unsigned(getCpuFrequencyMhz()), cpu, unsigned(ESP.getHeapSize()),
        unsigned(ESP.getFreeHeap()), deskTemperature(), measured ? 2 : int(C3EC::online()),
        unsigned(pico[0]), unsigned(pico[1]), unsigned(pico[2]), int(uart),heap,seconds,
        unsigned(uxTaskGetNumberOfTasks()));
    for (unsigned i=0;i<n;++i) {
        auto& r = rows[i];
        const char* path = "";
        if (r.pid) for (auto& prog : active) if (prog.owner == r.handle) path = prog.path;
        Serial.printf("@D TM ROW %c%d %u %u %d %d %d %s %s%s%s\n", r.pid?'A':'T',
            r.pid ? r.pid : r.systemId, unsigned(r.since), unsigned(now-r.since),
            r.cpu,r.stack,int(r.canStop),r.state,r.name,*path ? "\t" : "",path);
    }
    auto& engine = Prism::Engine::get();
    if (engine.ready()) for (int i=0;i<Prism::MaxSlots;++i) {
        Prism::View v;
        if (!engine.snapshot(i,v) || (v.state!=Prism::State::Running && v.state!=Prism::State::Paused)) continue;
        for (auto& ch : v.name) if (ch && ch<32) ch='_';
        for (auto& ch : v.image) if (ch && ch<32) ch='_';
        Serial.printf("@D TM ROW P%d-%s %u %u -1 %u 1 %s %s\t%s/%s\t%u\n", i,v.id,
            unsigned(v.launched),unsigned(millis()-v.launched),unsigned(v.used),
            v.state==Prism::State::Paused?"Paused":"Running",v.name,Prism::Images,v.image,unsigned(v.workUs));
        ++n;
    }
    Serial.printf("@D TM END %u\n",n);
}
}

DeskWorker::DeskWorker(std::atomic<bool>* external, bool enabled)
    : signal(external ? external : &stop) {
    if (!enabled) return;
    started = millis();
    handle = xTaskGetCurrentTaskHandle();
    vTaskSuspendAll();
    for (auto& slot : workers) if (!slot) { id = ++nextSystemId; slot = this; break; }
    xTaskResumeAll();
}

DeskWorker::~DeskWorker() {
    vTaskSuspendAll();
    for (auto& slot : workers) if (slot == this) slot = nullptr;
    xTaskResumeAll();
}

DeskProgram::DeskProgram(const char* path) {
    vTaskSuspendAll();
    for (auto& p : programs) if (!p.owner) {
        p.owner = xTaskGetCurrentTaskHandle();
        strlcpy(p.path,path,sizeof p.path);
        for (char* c=p.path; *c; ++c) if (uint8_t(*c)<32) *c='_';
        break;
    }
    xTaskResumeAll();
}
DeskProgram::~DeskProgram() {
    vTaskSuspendAll();
    for (auto& p : programs) if (p.owner==xTaskGetCurrentTaskHandle()) p.owner=nullptr;
    xTaskResumeAll();
}

void deskUartLine(const char* line) {
    uint32_t now=millis();
    uartAt=now;
    unsigned value;
    if (sscanf(line,"Heap: %u",&value)==1) { remoteHeap=value; heapAt=now; }
    if (sscanf(line,"Uptime: %u",&value)==1) { remoteSeconds=value; uptimeAt=now; }
}

void deskTasks(const String& command) {
    if (command == "@D TASKS") return report();
    int id;
    unsigned started;
    char token[9]{};
    bool ok=false;
    if (sscanf(command.c_str(),"@D STOP A%d %u",&id,&started)==2)
        ok=stopApp(id,started,false);
    else if (sscanf(command.c_str(),"@D STOP FORCE A%d %u",&id,&started)==2)
        ok=stopApp(id,started,true);
    else if (sscanf(command.c_str(),"@D STOP T%d %u",&id,&started)==2)
        ok=stopBackground(id,started);
    else if (sscanf(command.c_str(),"@D STOP P%d-%8s %u",&id,token,&started)==3) {
        auto& engine=Prism::Engine::get();
        ok=engine.ready() && engine.request(id,Prism::Action::Stop,token,started);
    }
    Serial.println(ok ? "@D TM STOP OK" : "@D TM STOP DENIED");
}
