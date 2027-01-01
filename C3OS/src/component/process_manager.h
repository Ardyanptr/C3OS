#pragma once
#include <Arduino.h>
#include <vector>
#include <atomic>
#include "system16/app.h"

enum ProcessState { PROC_RUNNING, PROC_BACKGROUND, PROC_WAITING, PROC_PARKED,
                    PROC_STOPPING, PROC_FINISHED, PROC_KILLED };

struct Process {
    int id;
    int appIndex;
    const char* name;
    TaskHandle_t handle;
    std::atomic<ProcessState> state;
    std::atomic<unsigned> stackFree{0};
    uint32_t startTime;
    uint32_t lastHeartbeat;
};

class ProcessManager {
   public:
    static ProcessManager& instance() {
        static ProcessManager inst;
        return inst;
    }

    Process* currentProcess();
    bool prepareLaunch(int appIndex);
    int launchApp(int appIndex);
    void killProcess(int id);
    void setForeground(int id);
    int getForegroundId() { return foregroundId; }

    std::vector<Process*>& getProcesses() { return processes; }

    void update();

   private:
    ProcessManager() : nextId(1), foregroundId(-1) {}

    std::vector<Process*> processes;
    int nextId;
    std::atomic<int> foregroundId;
    bool stopParked(Process* proc);
};

extern void appHeartBeat();
extern bool appShouldClose(void (*bindButtons)());

#include "config/config.h"
