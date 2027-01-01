#pragma once
#include <Arduino.h>
namespace Controller {
void begin();
bool receive(const uint8_t* bytes, int len);
bool reply();
void supervise();
void console();
void runVM();
}  // namespace Controller
