#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>
#include <iterator>
#include <cstdlib>
class String : public std::string {
   public:
    using std::string::string;
    String(const std::string& v) : std::string(v) {}
    String(int n) : std::string(std::to_string(n)) {}
    int indexOf(const char* s) const { return (int)find(s); }
    int indexOf(char s) const { return (int)find(s); }
};
using TaskHandle_t = void*;
using SemaphoreHandle_t = void*;
inline unsigned nowMs = 100;
inline unsigned freeHeap = 200000;
struct {
    unsigned getFreeHeap() { return freeHeap; }
    unsigned getMaxAllocHeap() { return freeHeap; }
} ESP;
struct {
    void println(const char*) {}
} Serial;
inline unsigned millis() { return nowMs; }
inline void delay(int n) { nowMs += n; }
inline unsigned esp_random() { return 17; }
#define pdPASS 1
#define pdTRUE 1
#define portMAX_DELAY 0
#define xTaskCreate(...) 1
#define xSemaphoreTake(...) ((void)0)
#define xSemaphoreGive(...) ((void)0)
#define xSemaphoreCreateMutex() ((void*)1)
#define xTaskGetCurrentTaskHandle() nullptr

inline unsigned uxTaskGetStackHighWaterMark(void*) { return 4096; }
