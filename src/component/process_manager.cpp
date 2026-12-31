// Optional UI mirror for Pico diagnostics. The OLED uses the local frame.
#ifndef C3OS_PICO_UI_MIRROR
#define C3OS_PICO_UI_MIRROR 0
#endif
#if C3OS_PICO_UI_MIRROR
#include "system16/emulator/Chip8.h"
#include "../../../shared/GPUProtocol.h"
#endif
#include "process_manager.h"
#include "TextInput.h"
#include "system16/DeskTasks.h"
#include <Wire.h>
#include <algorithm>
#include "config/config.h"

// Only the launcher mutates the process vector. Pass an ID, never a borrowed
// Process pointer, from the USB task to the owner.
static std::atomic<int> terminatePid{0};

bool queueAppTermination(int pid) {
    int none = 0;
    return terminatePid.compare_exchange_strong(none, pid);
}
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
                TextInput::cancelOwner((*it)->handle);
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
    const int requested = terminatePid.load();
    if (requested) {
        bool deferred = false;
        for (auto* p : processes) {
            if (p->id != requested || p->state >= PROC_STOPPING) continue;
            // A task deleted while drawing would strand the OLED bus mutex.
            deferred = i2cMutex && xSemaphoreGetMutexHolder(i2cMutex) == p->handle;
            break;
        }
        if (!deferred) {
            terminatePid = 0;
            killProcess(requested);
        }
    }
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

#if C3OS_PICO_UI_MIRROR
// GPU2Pico pipeline:
// ESP32 sends dirty spans to Pico and verifies the committed pages by CRC.
namespace {
constexpr uint8_t GPU_ADDR = GPUProto::GPU_ADDR;
constexpr uint32_t GPU_FAST_HZ = 400000;
constexpr uint32_t GPU_SLOW_HZ = 100000;
constexpr uint32_t GPU_RETRY_MS = 2000;

uint32_t gpuHz = GPU_FAST_HZ;
bool gpuOnline = false;
uint32_t gpuRetryAt = 0;

// Guarded by i2cMutex to avoid large stack allocations on FreeRTOS task stacks.
uint8_t gpuTxBuf[5 + GPUProto::MAX_SPAN_BYTES];
uint16_t gpuSequence = 0;

bool gpuWrite(const uint8_t* data, size_t len) {
    Wire.beginTransmission(GPU_ADDR);
    const size_t written = Wire.write(data, len);
    return Wire.endTransmission() == 0 && written == len;
}

bool gpuRead(uint8_t* dst, uint8_t len) {
    // Allow RP2040 STOP_DET IRQ to finish preparing the reply before reading.
    delayMicroseconds(150);
    const int got = Wire.requestFrom(GPU_ADDR, len);
    if (got != len) {
        while (Wire.available()) Wire.read();
        return false;
    }
    for (uint8_t i = 0; i < len; ++i) {
        int b = Wire.read();
        if (b < 0) return false;
        dst[i] = static_cast<uint8_t>(b);
    }
    return true;
}

bool gpuStatus(GPUProto::StatusReply& st) {
    const uint8_t cmd[2] = {GPUProto::Tag, GPUProto::OpReadStatus};
    if (!gpuWrite(cmd, sizeof(cmd))) return false;
    if (!gpuRead(reinterpret_cast<uint8_t*>(&st), sizeof(st))) return false;
    return st.tag == GPUProto::Tag && st.version == GPUProto::Version;
}

bool gpuUploadSpans(const uint8_t* frame, const uint8_t* firstCol, const uint8_t* lastCol,
                       uint8_t dirtyMask, bool fullSync) {
    if (fullSync) {
        const uint8_t beginCmd[3] = {GPUProto::Tag, GPUProto::OpBeginFrame, GPUProto::FlagFullFrame};
        if (!gpuWrite(beginCmd, sizeof(beginCmd))) return false;
    }

    // 1. ESP32 -> Pico: send dirty spans to back buffer.
    for (uint8_t page = 0; page < GPUProto::PAGES; ++page) {
        if (!fullSync && !(dirtyMask & (1u << page))) continue;
        const uint16_t startX = fullSync ? 0 : static_cast<uint16_t>(firstCol[page] * 8);
        const uint16_t endX = fullSync ? GPUProto::BYTES_PER_PAGE : static_cast<uint16_t>((lastCol[page] + 1) * 8);
        for (uint16_t x = startX; x < endX; x += GPUProto::MAX_SPAN_BYTES) {
            const uint8_t chunk = static_cast<uint8_t>(
                std::min<uint16_t>(GPUProto::MAX_SPAN_BYTES, endX - x));
            gpuTxBuf[0] = GPUProto::Tag;
            gpuTxBuf[1] = GPUProto::OpWriteSpan;
            gpuTxBuf[2] = page;
            gpuTxBuf[3] = static_cast<uint8_t>(x);
            gpuTxBuf[4] = chunk;
            memcpy(gpuTxBuf + 5, frame + page * GPUProto::BYTES_PER_PAGE + x, chunk);
            if (!gpuWrite(gpuTxBuf, 5 + chunk)) return false;
        }
    }

    // 2. Process & commit dirty pages on Pico (back -> front).
    const uint8_t commitCmd[3] = {GPUProto::Tag, GPUProto::OpCommit, GPUProto::FlagNone};
    if (!gpuWrite(commitCmd, sizeof(commitCmd))) return false;

    // FlagNone commits unchanged pixels. Never overwrite the local OLED
    // source with unverified bytes from the slave.
    const uint8_t expectedMask = fullSync ? 0xFF : dirtyMask;
    uint16_t crc = 0xFFFF;
    for (int page = 0; page < GPUProto::PAGES; ++page) {
        if (expectedMask & (1u << page)) {
            crc = GPUProto::crc16(frame + page * GPUProto::BYTES_PER_PAGE,
                                  GPUProto::BYTES_PER_PAGE, crc);
        }
    }
    GPUProto::StatusReply st{};
    if (!gpuStatus(st) || !st.ready || st.dirtyMask != expectedMask ||
        st.frameSeq != static_cast<uint16_t>(gpuSequence + 1) || st.crc16 != crc)
        return false;
    gpuSequence = st.frameSeq;
    return true;
}

void processFrameViaGPU(const uint8_t* frame, const uint8_t* firstCol,
                        const uint8_t* lastCol, uint8_t dirtyMask) {
    const uint32_t now = millis();
    if (!gpuOnline && static_cast<int32_t>(now - gpuRetryAt) < 0) return;

    const uint32_t prevHz = Wire.getClock();
    if (prevHz != gpuHz) Wire.setClock(gpuHz);

    bool ok = gpuOnline;
    if (!ok) {
        GPUProto::StatusReply st{};
        ok = gpuStatus(st) && st.ready;
        gpuSequence = st.frameSeq;
    }
    if (ok) ok = gpuUploadSpans(frame, firstCol, lastCol, dirtyMask, !gpuOnline);

    if (prevHz && Wire.getClock() != prevHz) Wire.setClock(prevHz);

    gpuOnline = ok;
    if (!ok) {
        // Avoid blocking the current OLED flush on a second full upload.
        gpuHz = gpuHz == GPU_FAST_HZ ? GPU_SLOW_HZ : GPU_FAST_HZ;
        gpuRetryAt = millis() + GPU_RETRY_MS;
    }
}
}  // namespace
#endif

void C3OSDisplay::sendBuffer() {
    sendChangedBuffer();
}

void C3OSDisplay::sendChangedBuffer(bool forceFull) {
    if (!isCurrentTaskForeground() || !i2cMutex ||
        xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) != pdTRUE)
        return;

    uint8_t* frame = getBufferPtr();
    uint16_t changedTiles[tileRows] = {};
    uint8_t firstCol[tileRows];
    uint8_t lastCol[tileRows];
    uint8_t dirtyMask = 0;
    bool fullFlush = forceFull || !lastFrameValid;

    if (fullFlush) {
        dirtyMask = 0xFF;
        for (uint8_t row = 0; row < tileRows; ++row) {
            firstCol[row] = 0;
            lastCol[row] = tileColumns - 1;
        }
    } else {
        // At R0, each SSD1315 tile is eight contiguous bytes in the framebuffer.
        for (uint8_t row = 0; row < tileRows; ++row) {
            uint8_t first = tileColumns;
            int last = -1;
            for (uint8_t col = 0; col < tileColumns; ++col) {
                const unsigned offset = (row * tileColumns + col) * 8;
                if (memcmp(frame + offset, lastFrame + offset, 8) != 0) {
                    changedTiles[row] |= 1u << col;
                    if (first == tileColumns) first = col;
                    last = col;
                }
            }
            if (last >= first) {
                firstCol[row] = first;
                lastCol[row] = static_cast<uint8_t>(last);
                dirtyMask |= static_cast<uint8_t>(1u << row);
            }
        }
        if (dirtyMask == 0) {
            xSemaphoreGive(i2cMutex);
            return;
        }
    }

#if C3OS_PICO_UI_MIRROR
    // CHIP-8 frames already came from Pico. Resync the UI mirror on exit.
    if (chip8OwnsAction()) gpuOnline = false;
    else processFrameViaGPU(frame, firstCol, lastCol, dirtyMask);
#endif

    if (fullFlush) {
        U8G2::sendBuffer();
    } else {
        for (uint8_t row = 0; row < tileRows; ++row) {
            if (dirtyMask & (1u << row)) {
                // Split distant sprites. Bridge small gaps to avoid extra OLED commands.
                uint8_t start = firstCol[row], end = start;
                for (uint8_t col = start + 1; col <= lastCol[row]; ++col) {
                    if (!(changedTiles[row] & (1u << col))) continue;
                    if (col - end > 3) {
                        updateDisplayArea(start, row, end - start + 1, 1);
                        start = col;
                    }
                    end = col;
                }
                updateDisplayArea(start, row, end - start + 1, 1);
            }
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
