#pragma once
#include <stdint.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <vector>
inline uint32_t clockMs;
inline void noInterrupts() {}
inline void interrupts() {}
inline uint32_t millis(){return clockMs;}
inline void delay(uint32_t n){clockMs+=n;}
inline void delayMicroseconds(unsigned) {}
struct ConsoleStub{
    operator bool() const {return true;}
    int availableForWrite(){return 64;}
    int available(){return 0;}
    int read(){return -1;}
    void println(const char*){}
    template<class... A> void printf(const char*,A...){}
};
inline ConsoleStub Serial;
inline struct {unsigned getFreeHeap(){return 120000;}} ESP;
inline unsigned esp_random(){return 72;}
inline unsigned esp_reset_reason(){return 2;}
inline unsigned uxTaskGetNumberOfTasks(){return 17;}
inline unsigned getCpuFrequencyMhz(){return 160;}
inline void deskCount(unsigned) {}
inline bool i2cMutex=true,busy=false;
#define pdPASS 1
#define pdTRUE 1
#define xTaskCreate(...) 1
#define xSemaphoreTake(m,t) (!busy)
#define xSemaphoreGive(m) ((void)0)
