#include <atomic>
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstdint>
using TaskHandle_t = void*;
using BaseType_t = int;
using UBaseType_t = unsigned;
constexpr int pdPASS = 1, MALLOC_CAP_INTERNAL = 1, MALLOC_CAP_8BIT = 2;
int available = 50000, largest = 10000, stops = 0, resumes = 0, deletes = 0;
bool fail = false, timeout = false;
int heap_caps_get_free_size(int) { return available; }
int heap_caps_get_largest_free_block(int) { return largest; }
int millis() { return 0; }
void delay(int) {}
void vTaskSuspend(void*) {}
void vTaskSuspendAll() {}
void xTaskResumeAll() {}
void* currentHandle = nullptr;
void* xTaskGetCurrentTaskHandle() { return currentHandle; }
int appLastBeat = 0, binds = 0;
unsigned uxTaskGetStackHighWaterMark(void*) { return 1024; }
constexpr int pdTRUE = 1, portMAX_DELAY = 123;
void esp_task_wdt_reset() {}
void bind() { ++binds; }
void vTaskDelete(void*) { ++deletes; }
struct {
    void clearBuffer() {}
} display;
struct {
    void printf(const char*, ...) {}
} Serial;
int xTaskCreate(void (*)(void*), const char*, int, void* p, int, void** handle) {
    *handle = p;
    return !fail;
}
void xTaskNotifyGive(void*);
#include "app_types.h"
AppDesc appTable[6] = {};
const int APP_COUNT = 6;
void xTaskNotifyGive(void* ptr) {
    auto* p = (Process*)ptr;
    if (p->state == PROC_RUNNING) {
        ++resumes;
        return;
    }
    assert(p->state == PROC_STOPPING);
    ++stops;
    if (!timeout) {
        p->state = PROC_FINISHED;
        available += 8192;
        largest = 8192;
    }
}
#include "manager.h"
bool closeRequested = false;
int ulTaskNotifyTake(int, int) {
    auto* p = (Process*)currentHandle;
    assert(p->state == PROC_PARKED);
    p->state = closeRequested ? PROC_STOPPING : PROC_RUNNING;
    return 1;
}
#include "heartbeat.h"
int main() {
    for (auto& app : appTable) app.minHeap = 20480;
    auto& pm = ProcessManager::instance();
    auto& list = pm.getProcesses();
    assert(pm.launchApp(-1) == -1 && pm.launchApp(6) == -1);
    int id = pm.launchApp(0);
    assert(id > 0);
    available = 1000;
    assert(pm.launchApp(1) == -1 && pm.getForegroundId() == id && !stops);
    pm.setForeground(-1);
    list[0]->state = PROC_WAITING;
    assert(pm.launchApp(1) == -1 && !stops);
    assert(pm.launchApp(0) == id && resumes == 1);
    pm.setForeground(-1);
    list[0]->state = PROC_PARKED;
    available = 50000;
    largest = 3000;
    assert(pm.launchApp(1) > 0 && stops == 1 && list.size() == 1);
    pm.setForeground(-1);
    list[0]->state = PROC_PARKED;
    assert(pm.launchApp(2) > 0 && stops == 1);
    pm.setForeground(-1);
    list[1]->state = PROC_PARKED;
    available = 5000;
    assert(pm.launchApp(3) > 0 && stops == 3 && list.size() == 1);
    pm.setForeground(-1);
    list[0]->state = PROC_PARKED;
    available = 16000;
    timeout = true;
    assert(pm.launchApp(4) == -1 && stops == 4 && list[0]->state == PROC_STOPPING);
    assert(pm.launchApp(3) == -1 && stops == 4 && !deletes);
    list[0]->state = PROC_FINISHED;
    pm.killProcess(list[0]->id);
    assert(list.empty() && !deletes);
    available = 50000;
    fail = true;
    assert(pm.launchApp(5) == -1 && list.empty() && pm.getForegroundId() == -1);
    fail = false;
    assert(pm.launchApp(2) > 0);
    currentHandle = list[0];
    pm.setForeground(-1);
    assert(!appShouldClose(bind) && binds == 1 && list[0]->stackFree == 1024);
    list[0]->state = PROC_BACKGROUND;
    closeRequested = true;
    assert(appShouldClose(bind) && binds == 1);
    list[0]->state = PROC_FINISHED;
    pm.update();
    assert(list.empty());
    puts(
        "PASS: button restore, cooperative exit, bounds, foreground, protected app, resume, "
        "fragmentation, no pressure, multiple victims, timeout, stale handle, create failure");
}
