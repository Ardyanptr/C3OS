#include "component/PhoneService.h"
#include "lua_l.h"
#include "system16/security/Troops.h"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <OneButton.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>

#include "button_state.h"
#include "esp_task_wdt.h"
#include "system16/DeskTasks.h"
#include "component/process_manager.h"
#include "icons/icon.h"
#include "system16/MemFusion/MemFusion.h"
#include "system16/MemFusion/ECReader.h"
#include "system16/shutdown.h"

#define LUA_C89_NUMBERS
#define LUA_32BITS

static bool luaRunning = false;
portMUX_TYPE btnMux = portMUX_INITIALIZER_UNLOCKED;

bool halt = true;

void lua_not_respond() {
    display.clearBuffer();
    display.setFontMode(1);
    display.setBitmapMode(1);
    display.drawRFrame(23, 12, 82, 39, 5);

    display.drawXBM(26, 15, 9, 8, image_Alert_bits);

    display.setFont(u8g2_font_4x6_tr);
    display.drawStr(38, 21, "Not Responding");

    display.drawStr(26, 30, "App doesn't respond");
    display.drawStr(26, 36, "Try to reopen");

    display.setDrawColor(1);
    display.drawRFrame(26, 39, 24, 9, 3);

    display.drawStr(61, 46, "Exit");
    display.sendBuffer();

    btnOK.attachClick([]() {
        display.clearBuffer();
        display.sendBuffer();

        halt = false;
        delay(100);
    });

    while (halt) {
        delay(10);
        btnOK.tick();
    }

    drawMenu();
}

const char* lua_stream_reader(lua_State* L, void* data, size_t* size) {
    UARTLuaReader* reader = (UARTLuaReader*)data;
    static char buffer[128];

    if (reader->done) return NULL;

    unsigned long start = millis();
    while (Serial1.available() == 0) {
        if (millis() - start > 2000) {
            reader->done = true;
            return NULL;
        }
    }

    size_t i = 0;
    while (Serial1.available() > 0 && i < sizeof(buffer)) {
        char c = Serial1.read();

        if (c == 4) {
            reader->done = true;
        }
        buffer[i++] = c;
    }

    *size = i;
    return buffer;
}

int l_c3_display_print(lua_State* L) {
    const char* txt = luaL_checkstring(L, 1);
    int x = luaL_checkinteger(L, 2);
    int y = luaL_checkinteger(L, 3);

    display.drawStr(x, y, txt);
    return 0;
}

int l_c3_display_cls(lua_State* L) {
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    return 0;
}

int l_c3_display_update(lua_State* L) {
    display.sendBuffer();
    return 0;
}

int l_c3_drawFrame(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);

    display.drawFrame(x, y, w, h);
    return 0;
}

int l_c3_drawBox(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);

    display.drawBox(x, y, w, h);
    return 0;
}

int l_c3_drawRBox(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);
    int r = luaL_checkinteger(L, 5);

    display.drawRBox(x, y, w, h, r);
    return 0;
}

int l_c3_drawRFrame(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);
    int r = luaL_checkinteger(L, 5);

    display.drawRFrame(x, y, w, h, r);
    return 0;
}

int l_c3_drawLine(lua_State* L) {
    int x0 = luaL_checkinteger(L, 1);
    int y0 = luaL_checkinteger(L, 2);
    int x1 = luaL_checkinteger(L, 3);
    int y1 = luaL_checkinteger(L, 4);

    display.drawLine(x0, y0, x1, y1);
    return 0;
}

int l_c3_drawHLine(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);

    display.drawHLine(x, y, w);
    return 0;
}

int l_c3_setFont(lua_State* L) {
    int fontId = luaL_checkinteger(L, 1);

    switch (fontId) {
        case 1:
            display.setFont(u8g2_font_5x7_tr);
            break;
        case 2:
            display.setFont(u8g2_font_6x10_tf);
            break;
        case 3:
            display.setFont(u8g2_font_ncenB14_tr);
            break;
        case 4:
            display.setFont(u8g2_font_4x6_tr);
            break;
        default:
            display.setFont(u8g2_font_5x7_tr);
            break;
    }

    return 0;
}

int l_c3_drawBitmap(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);
    const char* name = luaL_checkstring(L, 5);

    const uint8_t* bitmapPointer = nullptr;

    if (strcmp(name, "image_Rpc_active_bits") == 0) {
        bitmapPointer = image_Rpc_active_bits;
    } else if (strcmp(name, "image_RFIDBigChip_bits") == 0) {
        bitmapPointer = image_RFIDBigChip_bits;
    } else if (strcmp(name, "image_C3_bits") == 0) {
        bitmapPointer = image_C3_bits;
    }

    if (bitmapPointer != nullptr) {
        display.drawXBM(x, y, w, h, bitmapPointer);
    } else {
        Serial.printf("[LUA/UI/ERROR]: Can't find bitmap %s!\n", name);
    }

    return 0;
}

int l_c3_print(lua_State* L) {
    const char* msg = luaL_checkstring(L, 1);
    Serial.println(msg);
    return 0;
}

int l_c3_map(lua_State* L) {
    int value = luaL_checkinteger(L, 1);
    int fromLow = luaL_checkinteger(L, 2);
    int fromHigh = luaL_checkinteger(L, 3);
    int toLow = luaL_checkinteger(L, 4);
    int toHigh = luaL_checkinteger(L, 5);

    int mappedValue = map(value, fromLow, fromHigh, toLow, toHigh);

    lua_pushinteger(L, mappedValue);
    return 1;
}

int l_c3_get_into_powersave(lua_State* L) {
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.mode(WIFI_OFF);
    PhoneLink::shutdown();

    return 0;
}

int l_c3_get_into_performance(lua_State* L) {
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    WiFi.mode(WIFI_AP_STA);
    const auto& settings = Settings::instance->get();
    PhoneLink::enable(settings.bluetooth && !settings.superSaver);

    return 0;
}

int l_c3_set_cpu_clock(lua_State* L) {
    int mhz = luaL_checkinteger(L, 1);
    if (mhz >= 10 && mhz <= 160) {
        setCpuFrequencyMhz(mhz);
        return 0;
    }

    return 0;
}

int l_c3_file_exists(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    lua_pushboolean(L, LittleFS.exists(path));
    return 1;
}

int l_c3_file_read(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    File f = LittleFS.open(path, "r");
    if (!f) {
        lua_pushnil(L);
        return 1;
    }
    String content = f.readString();
    f.close();
    lua_pushstring(L, content.c_str());
    return 1;
}

int l_c3_file_write(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const char* data = luaL_checkstring(L, 2);
    File f = LittleFS.open(path, "w");
    if (!f) {
        lua_pushboolean(L, false);
    }

    f.print(data);
    f.close();
    lua_pushboolean(L, true);
    return 1;
}

int l_c3_get_heap_kb(lua_State* L) {
    lua_pushinteger(L, ESP.getFreeHeap() / 1024);
    return 1;
}

int l_c3_get_heap(lua_State* L) {
    lua_pushinteger(L, ESP.getFreeHeap());
    return 1;
}

int l_c3_sleep(lua_State* L) {
    int ms = luaL_checkinteger(L, 1);
    unsigned long t0 = millis();

    while (millis() - t0 < ms) {
        btnUp.tick();
        btnDown.tick();
        btnOK.tick();
        btnAction.tick();

        esp_task_wdt_reset();
        vTaskDelay(1);
    }

    return 0;
}

int l_c3_http_get(lua_State* L) {
    const char* url = luaL_checkstring(L, 1);

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;

    if (http.begin(client, url)) {
        int httpCode = http.GET();
        if (httpCode == HTTP_CODE_OK) {
            String payload = http.getString();
            lua_pushstring(L, payload.c_str());
        } else {
            lua_pushnil(L);
        }

        http.end();
    } else {
        lua_pushnil(L);
    }

    return 1;
}

void evUp() { btnUp_Event = BTN_CLICK; }
void evDown() { btnDown_Event = BTN_CLICK; }
void evOK() { btnOK_Event = BTN_CLICK; }
void evAction() { btnAction_Event = BTN_CLICK; }

void initButtons() {
    btnOK.setPressTicks(800);
    btnOK.setClickTicks(500);

    btnUp.attachClick(evUp);
    btnDown.attachClick(evDown);
    btnOK.attachClick(evOK);
    btnAction.attachClick(evAction);

    btnOK.attachDoubleClick([]() { btnOK_Event = BTN_DOUBLE; });
    btnOK.attachLongPressStart([]() { btnOK_Event = BTN_LONG; });

    btnAction.attachLongPressStart([]() { btnAction_Event = BTN_LONG; });
}

int l_c3_btn(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    volatile BtnEvent* ev = nullptr;

    if (!strcmp(name, "up"))
        ev = &btnUp_Event;
    else if (!strcmp(name, "down"))
        ev = &btnDown_Event;
    else if (!strcmp(name, "ok"))
        ev = &btnOK_Event;
    else if (!strcmp(name, "action"))
        ev = &btnAction_Event;

    if (!ev) {
        lua_pushinteger(L, 0);
        return 1;
    }

    BtnEvent out;
    portENTER_CRITICAL(&btnMux);
    out = *ev;
    *ev = BTN_NONE;
    portEXIT_CRITICAL(&btnMux);

    if (out != 0) Serial.printf("C++ sending event %d to Lua\n", out);

    lua_pushinteger(L, (int)out);
    return 1;
}

int l_c3_get_weather(lua_State* L) {
    WiFiManager wm;

    display.clearBuffer();
    display.sendBuffer();

    unsigned long t0 = millis();

    while (!wm.autoConnect("ESP32C3", "123456789")) {
        btnUp.tick();
        btnDown.tick();
        btnOK.tick();
        btnAction.tick();
        delay(1);

        if (millis() - t0 > 10000) break;
    }

    const char* city = luaL_checkstring(L, 1);
    const char* apiKey = "4fbfd2ca772680021b44841cc923d442";
    String url = "http://api.openweathermap.org/data/2.5/weather?q=" + String(city) +
                 ",ID&units=metric&appid=" + String(apiKey);

    HTTPClient http;
    http.begin(url);
    int httpCode = http.GET();

    if (httpCode == HTTP_CODE_OK) {
        DynamicJsonDocument doc(2048);
        if (deserializeJson(doc, http.getStream())) {
            http.end();
            lua_pushnil(L);
            return 1;
        }

        lua_newtable(L);

        lua_pushstring(L, "temp");
        lua_pushnumber(L, doc["main"]["temp"]);
        lua_settable(L, -3);

        lua_pushstring(L, "desc");
        lua_pushstring(L, doc["weather"][0]["description"]);
        lua_settable(L, -3);

        lua_pushstring(L, "hum");
        lua_pushinteger(L, doc["main"]["humidity"]);
        lua_settable(L, -3);

        http.end();
        return 1;
    }

    http.end();
    return 0;
}

int l_c3_get_uptime(lua_State* L) {
    lua_pushinteger(L, millis());
    return 1;
}

int l_c3_get_cpu(lua_State* L) {
    lua_pushinteger(L, getCpuFrequencyMhz());
    return 1;
}

int l_c3_shutdown(lua_State* L) {
    safe_shutdown();
    return 0;
}

static lua_State* luaCreateState() {
    lua_State* L = luaL_newstate();
    if (!L) return nullptr;
    luaL_openlibs(L);
    lua_newtable(L);
    lua_checkstack(L, 1000);
    lua_pushboolean(L, true);
    lua_setfield(L, -2, "fs");
    lua_pushinteger(L, ESP.getFreeHeap());
    lua_setfield(L, -2, "heap");
    lua_setglobal(L, "C3");

    lua_register(L, "c3_print", l_c3_display_print);
    lua_register(L, "c3_cls", l_c3_display_cls);
    lua_register(L, "c3_update", l_c3_display_update);
    lua_register(L, "c3_draw_frame", l_c3_drawFrame);
    lua_register(L, "c3_drawRFrame", l_c3_drawRFrame);
    lua_register(L, "c3_draw_box", l_c3_drawBox);
    lua_register(L, "c3_drawRBox", l_c3_drawRBox);
    lua_register(L, "c3_draw_line", l_c3_drawLine);
    lua_register(L, "c3_draw_hline", l_c3_drawHLine);
    lua_register(L, "c3_set_font", l_c3_setFont);
    lua_register(L, "c3_drawBitmap", l_c3_drawBitmap);
    lua_register(L, "print", l_c3_print);
    lua_register(L, "map", l_c3_map);
    lua_register(L, "c3_get_into_powersave", l_c3_get_into_powersave);
    lua_register(L, "c3_get_into_performance", l_c3_get_into_performance);
    lua_register(L, "c3_set_cpu_clock", l_c3_set_cpu_clock);
    lua_register(L, "c3_get_heap_kb", l_c3_get_heap_kb);
    lua_register(L, "c3_get_heap", l_c3_get_heap);
    lua_register(L, "c3_sleep", l_c3_sleep);
    lua_register(L, "c3_btn", l_c3_btn);
    lua_register(L, "c3_file_exists", l_c3_file_exists);
    lua_register(L, "c3_file_read", l_c3_file_read);
    lua_register(L, "c3_file_write", l_c3_file_write);
    lua_register(L, "c3_http_get", l_c3_http_get);
    lua_register(L, "c3_get_weather", l_c3_get_weather);
    lua_register(L, "c3_get_uptime", l_c3_get_uptime);
    lua_register(L, "c3_get_cpu", l_c3_get_cpu);
    lua_register(L, "c3_shutdown", l_c3_shutdown);
    return L;
}

static bool luaTaskStopping() {
    auto process = ProcessManager::instance().currentProcess();
    return process && process->state == PROC_STOPPING;
}

void runLuaScript(const char* path) {
    if (luaRunning) return;
    DeskProgram program(path);
    luaRunning = true;

    lua_State* L = luaCreateState();

    if (!L) {
        luaRunning = false;
        return;
    }

    initButtons();

    portENTER_CRITICAL(&btnMux);
    btnUp_Event = BTN_NONE;
    btnDown_Event = BTN_NONE;
    btnOK_Event = BTN_NONE;
    btnAction_Event = BTN_NONE;
    portEXIT_CRITICAL(&btnMux);

    lua_sethook(L, [](lua_State* vm, lua_Debug*) {
        if (luaTaskStopping()) luaL_error(vm, "Stop requested");
    }, LUA_MASKCOUNT, 4096);
    const auto mode = Settings::instance->get().memFusion;
    if (mode == 0 || mode == 3) {
        if (!MemFusion::loadScript(L, path, mode == 3) || lua_pcall(L, 0, 0, 0) != LUA_OK) {
            Serial.printf("[Lua] Cannot run %s\n", path);
            if (!luaTaskStopping()) lua_not_respond();
        }
    } else {
        Serial1.println("avr32:fusion-on:64");
        delay(100);

        File file = LittleFS.open(path, "r");
        if (file) {
            Serial1.println("mem:push:99:start");
            delay(50);

            while (file.available()) {
                String line = file.readStringUntil('\n');
                line.trim();
                if (line.length() > 0) {
                    Serial1.print("mem:push:99:add:");
                    Serial1.println(line);
                    delay(5);
                }
            }
            file.close();
            Serial1.println("mem:push:99:end");

            unsigned long startWait = millis();
            while (millis() - startWait < 1000) {
                if (Serial1.available()) {
                    String res = Serial1.readStringUntil('\n');
                    if (res.indexOf("STATUS:PUSH_OK") != -1) break;
                }
            }
        }

        while (Serial1.available()) Serial1.read();
        Serial1.println("mem:pull:99");

        UARTLuaReader readerState = {false};

        if (lua_load(L, lua_stream_reader, &readerState, path, NULL) != LUA_OK) {
            Serial.printf("Streaming Load Error: %s\n", lua_tostring(L, -1));
        } else {
            if (lua_pcall(L, 0, LUA_MULTRET, 0) != LUA_OK) {
                Serial.printf("Exec Error: %s\n", lua_tostring(L, -1));
            }
        }
    }

    lua_close(L);
    portENTER_CRITICAL(&btnMux);
    btnUp_Event = BTN_NONE;
    btnDown_Event = BTN_NONE;
    btnOK_Event = BTN_NONE;
    btnAction_Event = BTN_NONE;
    portEXIT_CRITICAL(&btnMux);
    luaRunning = false;

    delay(100);
}

bool runLuaScriptArgs(const char* path, const String& cmdline, LuaBootProgress bootProgress) {
    if (luaRunning) return false;
    luaRunning = true;

    lua_State* L = luaCreateState();
    if (!L) {
        luaRunning = false;
        return false;
    }

    lua_newtable(L);
    lua_pushstring(L, path);
    lua_rawseti(L, -2, 0);

    if (!strcmp(path, "/init.lua")) {
        lua_register(L, "c3_troops_watch", [](lua_State* state) -> int {
            auto seconds = luaL_checkinteger(state, 1);
            if (seconds >= 30 && seconds <= 600) Troops::configure(seconds);
            return 0;
        });
    }
    if (bootProgress) {
        auto* callback = static_cast<LuaBootProgress*>(lua_newuserdatauv(L, sizeof(bootProgress), 0));
        *callback = bootProgress;
        lua_pushcclosure(L, [](lua_State* state) -> int {
            auto* progress = static_cast<LuaBootProgress*>(lua_touserdata(state, lua_upvalueindex(1)));
            const auto percent = luaL_checkinteger(state, 1);
            luaL_argcheck(state, percent >= 0 && percent <= 100, 1, "expected 0 to 100");
            (*progress)(static_cast<uint8_t>(percent));
            return 0;
        }, 1);
        lua_setglobal(L, "c3_boot_progress");
        // Older init.lua files can draw to the buffer, but boot owns OLED updates.
        lua_register(L, "c3_update", [](lua_State*) -> int { return 0; });
    }

    int argIdx = 1;
    int pos = 0;
    int len = cmdline.length();
    while (pos < len && argIdx <= 16) {
        while (pos < len && cmdline[pos] == ' ') pos++;
        if (pos >= len) break;
        int endPos = pos;
        while (endPos < len && cmdline[endPos] != ' ') endPos++;
        String tok = cmdline.substring(pos, endPos);
        lua_pushstring(L, tok.c_str());
        lua_rawseti(L, -2, argIdx);
        argIdx++;
        pos = endPos + 1;
    }
    lua_setglobal(L, "arg");

    char fixedPath[128]{};
    if (path[0] != '/')
        snprintf(fixedPath, sizeof(fixedPath), "/%s", path);
    else
        strncpy(fixedPath, path, sizeof(fixedPath) - 1);

    File file = LittleFS.open(fixedPath, "r");
    if (!file) {
        Serial.printf("[DOS/LUA] Plugin not found: %s\n", fixedPath);
        lua_close(L);
        luaRunning = false;
        return false;
    }

    size_t fileLen = file.size();
    char* buf = new (std::nothrow) char[fileLen + 1];
    if (!buf || file.readBytes(buf, fileLen) != fileLen) {
        delete[] buf;
        lua_close(L);
        luaRunning = false;
        return false;
    }
    buf[fileLen] = 0;
    file.close();

    int loadStatus = luaL_loadbuffer(L, buf, fileLen, fixedPath);
    delete[] buf;

    bool ok = false;
    if (loadStatus == LUA_OK) {
        if (lua_pcall(L, 0, 1, 0) == LUA_OK) {
            ok = !lua_isboolean(L, -1) || lua_toboolean(L, -1);
        } else {
            String err = lua_tostring(L, -1);
            Serial.printf("[DOS/LUA] Error: %s\n", err.c_str());
        }
    } else {
        String err = lua_tostring(L, -1);
        Serial.printf("[DOS/LUA] Load error: %s\n", err.c_str());
    }

    lua_close(L);
    luaRunning = false;
    return ok;
}
