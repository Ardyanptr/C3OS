#pragma once
#include <Arduino.h>

#include "system16/DeskTasks.h"
#include <functional>
#include <queue>

#define MAX_WORKERS 5
#define WORKER_STACK 1024

using Job = std::function<void()>;

std::queue<Job> jobQueue;
SemaphoreHandle_t queueMutex;

inline void workerTask(void* arg) {
    for (DeskWorker self; !self.stop;) {
        Job job = nullptr;

        xSemaphoreTake(queueMutex, portMAX_DELAY);
        if (!jobQueue.empty()) {
            job = jobQueue.front();
            jobQueue.pop();
        }
        xSemaphoreGive(queueMutex);

        if (job) job();
        vTaskDelay(1);
    }
    vTaskDelete(nullptr);
}

inline void addBackgroundJob(Job job) {
    xSemaphoreTake(queueMutex, portMAX_DELAY);
    jobQueue.push(job);
    xSemaphoreGive(queueMutex);
}

inline void initBackgroundManager() {
    queueMutex = xSemaphoreCreateMutex();
    for (int i = 0; i < MAX_WORKERS; i++) {
        xTaskCreate(workerTask, "Worker", WORKER_STACK, nullptr, 1, nullptr);
    }

    extern void deskSerial(void*);
    xTaskCreate(deskSerial, "SerialRecovery", 10240, nullptr, 1, nullptr);
}
