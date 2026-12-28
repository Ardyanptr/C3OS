#include "process_manager.h"
#include <esp_task_wdt.h>
#include <new>
#include <esp_heap_caps.h>

static void appTaskWrapper(void* param) {
    Process* proc = (Process*)param;
    AppDesc& app = appTable[proc->appIndex];

    Serial.printf("[PROC] Starting %s (ID: %d)\n", app.name, proc->id);

    // Start with a clean canvas while the launch window stays on the OLED.
    display.clearBuffer();

    app.entry();

    Serial.printf("[PROC] Finished %s (ID: %d)\n", app.name, proc->id);
    // Exactly one side owns task deletion, even if Force and normal exit race.
    if (proc->state.exchange(PROC_FINISHED) == PROC_KILLED) {
        vTaskSuspend(NULL);
        return;
    }
    vTaskDelete(NULL);
}

static constexpr size_t APP_STACK_BYTES = 8192;

static bool hasLaunchMemory(const AppDesc& app) {
    // A stack needs one continuous block. Ten little gaps won't do the job.
    constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return heap_caps_get_free_size(caps) >= app.minHeap &&
           heap_caps_get_largest_free_block(caps) >= APP_STACK_BYTES;
}

bool ProcessManager::stopParked(Process* proc) {
    ProcessState expected = PROC_PARKED;
    if (proc->id == foregroundId || !proc->state.compare_exchange_strong(expected, PROC_STOPPING))
        return false;

    xTaskNotifyGive(proc->handle);
    // Give the app time to release its own resources. Never force a timed-out cleanup.
    for (int i = 0; i < 20; ++i) {
        delay(5);
        if (proc->state == PROC_FINISHED) {
            delay(1);  // Let the idle task reclaim the stack.
            return true;
        }
    }
    return false;
}

bool ProcessManager::prepareLaunch(int appIndex) {
    if (appIndex < 0 || appIndex >= APP_COUNT) return false;
    update();
    for (auto* proc : processes) {
        // Resuming an existing app needs no new stack.
        if (proc->appIndex == appIndex)
            return proc->state != PROC_STOPPING && proc->state != PROC_FINISHED;
    }

    while (!hasLaunchMemory(appTable[appIndex])) {
        Process* victim = nullptr;
        for (auto* proc : processes) {
            if (proc->state == PROC_PARKED && proc->id != foregroundId) {
                victim = proc;
                break;
            }
        }
        if (!victim) return false;
        Serial.printf("[LMK] Closing %s (ID: %d)\n", victim->name, victim->id);
        if (!stopParked(victim)) return false;
        update();
    }
    return true;
}

int ProcessManager::launchApp(int appIndex) {
    if (!prepareLaunch(appIndex)) return -1;
    for (auto* proc : processes) {
        if (proc->appIndex == appIndex) {
            setForeground(proc->id);
            return foregroundId == proc->id ? proc->id : -1;
        }
    }

    Process* proc = new (std::nothrow) Process();
    if (!proc) return -1;
    proc->id = nextId++;
    proc->appIndex = appIndex;
    proc->name = appTable[appIndex].name;
    proc->state = PROC_RUNNING;
    proc->startTime = millis();
    proc->lastHeartbeat = millis();
    proc->handle = NULL;

    // On the single-core C3, keep readers out while the vector moves its storage.
    vTaskSuspendAll();
    processes.push_back(proc);
    xTaskResumeAll();
    // The new task can run before xTaskCreate returns.
    const int previousId = foregroundId;
    foregroundId = proc->id;

    BaseType_t res = xTaskCreate(appTaskWrapper, proc->name,
                                 APP_STACK_BYTES,
                                 (void*)proc, 1, &proc->handle);

    if (res != pdPASS) {
        foregroundId = previousId;
        vTaskSuspendAll();
        processes.pop_back();
        xTaskResumeAll();
        delete proc;
        return -1;
    }

    return proc->id;
}

void ProcessManager::killProcess(int id) {
    for (auto it = processes.begin(); it != processes.end(); ++it) {
        if ((*it)->id == id) {
            if ((*it)->state == PROC_PARKED) {
                stopParked(*it);
                update();
                return;
            }
            if ((*it)->state == PROC_STOPPING) return;
            if ((*it)->state.exchange(PROC_KILLED) != PROC_FINISHED && (*it)->handle) {
                vTaskDelete((*it)->handle);
            }
            if (foregroundId == id) foregroundId = -1;
            Process* removed = *it;
            vTaskSuspendAll();
            processes.erase(it);
            xTaskResumeAll();
            delete removed;
            return;
        }
    }
}

void ProcessManager::setForeground(int id) {
    if (id == -1) foregroundId = -1;
    for (auto* proc : processes) {
        if (proc->id == id) {
            ProcessState state = proc->state;
            while (state == PROC_BACKGROUND || state == PROC_PARKED ||
                   state == PROC_WAITING || state == PROC_RUNNING) {
                if (proc->state.compare_exchange_weak(state, PROC_RUNNING)) {
                    foregroundId = id;
                    if (state == PROC_PARKED || state == PROC_WAITING) xTaskNotifyGive(proc->handle);
                    break;
                }
            }
        } else {
            ProcessState expected = PROC_RUNNING;
            proc->state.compare_exchange_strong(expected, PROC_BACKGROUND);
        }
    }
}

void ProcessManager::update() {
    // Cleanup finished processes
    for (auto it = processes.begin(); it != processes.end();) {
        if ((*it)->state == PROC_FINISHED || (*it)->state == PROC_KILLED) {
            if (foregroundId == (*it)->id) foregroundId = -1;
            Process* removed = *it;
            vTaskSuspendAll();
            it = processes.erase(it);
            xTaskResumeAll();
            delete removed;
        } else {
            ++it;
        }
    }
}

Process* ProcessManager::currentProcess() {
    const TaskHandle_t current = xTaskGetCurrentTaskHandle();
    Process* result = nullptr;
    vTaskSuspendAll();
    for (auto* proc : processes) {
        if (proc->handle == current) {
            result = proc;
            break;
        }
    }
    xTaskResumeAll();
    return result;
}

static bool isCurrentTaskForeground() {
    auto& manager = ProcessManager::instance();
    const int foreground = manager.getForegroundId();
    if (foreground == -1) return true;
    Process* current = manager.currentProcess();
    return !current || current->id == foreground;
}

void C3OSDisplay::sendBuffer() {
    if (isCurrentTaskForeground()) {
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            lastFrameValid = false;
            U8G2::sendBuffer();
            xSemaphoreGive(i2cMutex);
        }
    }
}

void C3OSDisplay::sendChangedBuffer(bool forceFull) {
    if (!isCurrentTaskForeground() || xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) != pdTRUE)
        return;

    const uint8_t* frame = getBufferPtr();
    if (forceFull || !lastFrameValid) {
        U8G2::sendBuffer();
    } else {
        // At R0, each SSD1315 tile is eight contiguous bytes in the framebuffer.
        for (uint8_t row = 0; row < tileRows; ++row) {
            int first = tileColumns;
            int last = -1;
            for (uint8_t col = 0; col < tileColumns; ++col) {
                const unsigned offset = (row * tileColumns + col) * 8;
                if (memcmp(frame + offset, lastFrame + offset, 8) != 0) {
                    if (first == tileColumns) first = col;
                    last = col;
                }
            }
            if (last >= first) updateDisplayArea(first, row, last - first + 1, 1);
        }
    }
    memcpy(lastFrame, frame, sizeof(lastFrame));
    lastFrameValid = true;
    xSemaphoreGive(i2cMutex);
}

void C3OSDisplay::clearBuffer() {
    if (isCurrentTaskForeground()) {
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            U8G2_SSD1315_128X64_NONAME_F_HW_I2C::clearBuffer();
            xSemaphoreGive(i2cMutex);
        }
    }
}
