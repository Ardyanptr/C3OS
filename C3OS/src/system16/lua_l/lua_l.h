#pragma once
#include <Arduino.h>
#include <WiFi.h>

#include "LittleFS.h"
#include "component/panic.h"
#include "config/config.h"

void runLuaScript(const char* path);
using LuaBootProgress = void (*)(uint8_t percent);
bool runLuaScriptArgs(const char* path, const String& cmdline,
                      LuaBootProgress bootProgress = nullptr);
