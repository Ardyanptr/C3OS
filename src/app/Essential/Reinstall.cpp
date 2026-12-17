#include "Reinstall.h"

#include <vector>
#include <esp_task_wdt.h>
#include <LittleFS.h>

static const char* backupConfig = R"json(
{
  "version": "1.0.0",
  "description": "Critical settings backup configuration for C3OS Security Kernel",
  "auto_backup_enabled": true,
  "backup_interval_ms": 60000,
  "max_backup_count": 5,
  "critical_files": [
    "/settings.bin",
    "/cfg/system_config.json",
    "/cfg/ui_layout.json",
    "/cfg/user_prefs.lua",
    "/cfg/crash_config.json"
  ],
  "recovery_options": {
    "auto_recover_on_corruption": true,
    "format_on_fs_error": true,
    "preserve_user_data": true
  },
  "security_settings": {
    "integrity_check_on_boot": true,
    "watchdog_enabled": true,
    "watchdog_timeout_ms": 10000
  }
}
)json";

static const char* prismrConfig = R"json(
{
    "current_os_version": "/cfg/update.json",
    "check_esp8266": true,
    "auto_sync": true
}
)json";

static const char* systemConfig = R"json(
{
    "boot": {
        "init_tof": true,
        "init_eeprom": true,
        "init_service": true,
        "ignore_hardware": false,
        "no_init": false
    },
    "user_pin": {
        "pin1": 0,
        "pin2": 0,
        "pin3": 0,
        "pin4": 0
    }
}
)json";

static const char* uiLayout = R"json(
{
    "ui": {
        "scroll_duration": 300,
        "visible_items": 3,
        "text_offset_y": 12,
        "draw_count": 4
    },
    "system": {
        "anr_active": false,
        "system_ui_active": true,
        "use_login": true
    }
}
)json";

static const char* updateConfig = R"json(
{
    "ver": "1.1.0010b",
    "wn": "Security Update",
    "file_updated": "/init.lua",
    "updates_file": [
        {
            "local_path": "/security/troops.lua",
            "url": "https://raw.githubusercontent.com/Ardyanptr/C3OS/refs/heads/main/data/security/troops.lua"
        },
        {
            "local_path": "/init.lua",
            "url": "https://raw.githubusercontent.com/Ardyanptr/C3OS/refs/heads/main/data/init.lua"

        },
        {
            "local_path": "/systemd/rclocal.lua",
            "url": "https://raw.githubusercontent.com/Ardyanptr/C3OS/refs/heads/main/data/systemd/rclocal.lua"
        }
    ],
    "updates_config": {
        "local_path": "/cfg/update.json",
        "url": "https://raw.githubusercontent.com/Ardyanptr/C3OS/refs/heads/main/data/cfg/update.json"
    }
}
)json";

const char* userPrefsLua = R"lua(
USER_CONF = {
    theme_color = 1,
    show_fps = true,
    scroll_speed = 1,

    timezone = 7,
    date_format = "DD/MM/YY",

    auto_gc = true,
    debug_mode = false,
}
)lua";

const char* initLua = R"lua(
---@diagnostic disable: undefined-global

_OS_VERSION = "1.1.0b"
local started = c3_get_uptime()
sys = {
    mem = function() return collectgarbage("count") end,
    gc = function() collectgarbage("generational") end,
    explore = function()
        if runFileManager then return runFileManager() end
        print("[INIT] File manager unavailable")
    end
}

-- Modules share this Lua state until the startup hook returns.
local function execute(path, env)
    local source = assert(c3_file_read(path), "read failed")
    local chunk = assert(load(source, "@" .. path, "t", env or _G))
    return chunk()
end

local steps = {
    {"User preferences", "/cfg/user_prefs.lua", function(path)
        local env = {}
        execute(path, env)
        assert(type(env.USER_CONF) == "table", "invalid USER_CONF")
        USER_CONF = env.USER_CONF
    end},
    {"Display helpers", "/lib/ui.lua", function(path)
        local ui = execute(path)
        assert(type(ui) == "table" and type(ui.progress) == "function"
            and type(ui.message) == "function", "invalid UI module")
        sys.ui = ui
    end},
    {"System check", "/security/troops.lua", function(path)
        execute(path)
        assert(troops.check_system(), "system check failed")
    end},
    {"Startup hook", "/systemd/rclocal.lua", function(path)
        assert(execute(path) ~= false, "startup hook failed")
    end}
}

local warnings, lastWarning = 0, ""
local function render(done, title, detail)
    c3_cls()
    c3_set_font(1)
    c3_print("C3OS " .. _OS_VERSION, 2, 8)
    c3_print(string.format("%d/%d  %3d%%", done, #steps, done * 100 // #steps), 80, 8)
    c3_draw_line(2, 12, 125, 12)
    c3_set_font(2)
    c3_print(title, 2, 25)
    c3_set_font(1)
    c3_print(detail, 2, 36)
    c3_draw_frame(2, 41, 124, 7)
    if done > 0 then c3_draw_box(4, 43, done * 120 // #steps, 3) end
    c3_print(string.format("Free %d KB", c3_get_heap_kb()), 2, 60)
    c3_print("Warn " .. warnings, 95, 60)
    c3_update()
end

USER_CONF = {}
for i, step in ipairs(steps) do
    local title, path, run = table.unpack(step)
    render(i - 1, title, path)
    local t = c3_get_uptime()
    local ok, err = pcall(run, path)
    print(string.format("[INIT/%s] %s (%d ms)", ok and "OK" or "WARN", path, c3_get_uptime() - t))
    if ok then
        -- Keep fast reads visible without slowing down longer operations.
        local remaining = 300 - (c3_get_uptime() - t)
        if remaining > 0 then c3_sleep(remaining) end
    else
        warnings = warnings + 1
        lastWarning = path
        print("[INIT] " .. tostring(err))
        render(i, "Warning", path)
        c3_sleep(600)
    end
end

sys.gc()
local elapsed = c3_get_uptime() - started
local summary = string.format("%d ms / Lua %.1f KB", elapsed, sys.mem())
render(#steps, warnings == 0 and "Lua ready" or "Init with warnings",
    warnings == 0 and summary or lastWarning)
print(string.format("[INIT] %s / %d warnings", summary, warnings))
c3_sleep(warnings == 0 and 300 or 700)

)lua";

// Sub Function
void remFileDir(const char* path) {
    File dir = LittleFS.open(path);
    if (!dir || !dir.isDirectory()) return;

    File file = dir.openNextFile();

    while (file) {
        String filePath = file.path();
        file.close();
        
        if(!LittleFS.remove(filePath)) {
            Serial.printf("Failed to remove file: %s\n", filePath.c_str());
        } else {
            Serial.printf("Removed file: %s\n", filePath.c_str());
        }

        file.openNextFile();
    }

    dir.close();
}

bool writeFile(const char* path, const char* content) {
    File file = LittleFS.open(path, "w");
    if (!file) return false;

    size_t written = file.print(content);
    file.close();

    return written == strlen(content);
}

bool makeDir(const char* path) {
    if (LittleFS.mkdir(path)) return true;
    else return false;
}

// Main Application
void full_factory_reset() {
    display.clearBuffer();
    display.sendBuffer();

    display.drawXBM(48, 12, 32, 40, image_Updating_bits);
    display.setFont(u8g2_font_profont10_tr);
    display.drawStr(44, 58, "Hang On!");
    display.sendBuffer();

    remFileDir("/bin");
    remFileDir("/cfg");
    
    // Remove the init.lua
    File initLua = LittleFS.open("/init.lua");
    if (initLua) {
        initLua.close();
        if(!LittleFS.remove("/init.lua")) {
            Serial.println("Failed to remove /init.lua");
        } else {
            Serial.println("Removed /init.lua");
        }
    } else {
        Serial.println("/init.lua does not exist");
    }

    vTaskDelay(2000 / portTICK_PERIOD_MS);

    display.clearBuffer();
    display.sendBuffer();

    display.drawXBM(48, 7, 32, 40, image_Updating_bits);
    display.sendBuffer();

    for (int i=8; i<=103; i++) {
        display.drawLine(22, 56, i, 56);
        display.sendBuffer();
        vTaskDelay(2 / portTICK_PERIOD_MS);
    }

    display.clearBuffer();
    display.sendBuffer();

    display.setFont(u8g2_font_profont12_tr);
    display.drawStr(31, 29, "Welcome to,");
    display.setFont(u8g2_font_profont15_tr);
    display.drawStr(50, 41, "C3OS");
    display.sendBuffer();

    vTaskDelay(2000 / portTICK_PERIOD_MS);

    display.clearBuffer();
    display.drawFilledEllipse(4, 58, 12, 12);
    display.drawFilledEllipse(121, 5, 16, 16);
    display.setFont(u8g2_font_4x6_tr);
    display.drawStr(36, 35, "Please Wait...");
    display.drawEllipse(126, 61, 4, 4);
    display.drawEllipse(4, 6, 12, 13);
    display.sendBuffer();

    // Make dirs
    makeDir("/bin");
    makeDir("/cfg");

    // Make files
    writeFile("/init.lua", initLua);
}

// Main
void runReinstall() {
    while (true) {
        esp_task_wdt_reset();
        appHeartBeat();
        btnOK.tick();

        display.setFont(u8g2_font_profont11_tr);
        display.drawStr(2, 9, "Danger Zone!");
        display.setFont(u8g2_font_profont10_tr);
        display.drawStr(8, 20, "1 > Full Factory Reset");
        display.drawStr(8, 28, "2 > User Settings Reset");
        display.drawStr(8, 60, "3 > Exit");
        display.sendBuffer();

        yield();
        vTaskDelay(1);
    }
}