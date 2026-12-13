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
