#pragma once
#include <Arduino.h>
#include <atomic>
void deskUartLine(const char* line);
void deskTasks(const String& command);
int deskTemperature();
bool queueAppTermination(int pid);
struct DeskWorker {
    TaskHandle_t handle = nullptr;
    std::atomic<bool> stop{false};
    std::atomic<bool>* signal;
    int id = 0;
    uint32_t started = 0;
    explicit DeskWorker(std::atomic<bool>* external = nullptr, bool enabled = true);
    ~DeskWorker();
    DeskWorker(const DeskWorker&) = delete;
    DeskWorker& operator=(const DeskWorker&) = delete;
};

struct DeskProgram {
    explicit DeskProgram(const char* path);
    ~DeskProgram();
    DeskProgram(const DeskProgram&) = delete;
    DeskProgram& operator=(const DeskProgram&) = delete;
};
