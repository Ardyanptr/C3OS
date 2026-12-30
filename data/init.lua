---@diagnostic disable: undefined-global
local started = c3_get_uptime()
local release = c3_file_read("/cfg/update.json") or ""
_OS_VERSION = release:match('"ver"%s*:%s*"(%d+%.%d+%.%d+%a*)"') or "unknown"
release = nil

sys = {
    mem = function() return collectgarbage("count") end,
    gc = function() collectgarbage("generational") end,
    explore = function()
        if runFileManager then return runFileManager() end
        print("[INIT] File manager unavailable")
    end
}

local function read(path, limit)
    local s = c3_file_read(path)
    assert(s and #s > 0 and #s <= limit, "missing, empty or oversized file")
    assert(not s:find("[%z\1-\8\11\12\14-\31\127]"), "binary data rejected")
    return s
end

-- Parse the existing flat USER_CONF format without executing user code.
local schema = {
    theme_color = "number", show_fps = "boolean", scroll_speed = "number",
    timezone = "number", date_format = "string", auto_gc = "boolean", debug_mode = "boolean"
}
local function preferences(path)
    local text = read(path, 2048):gsub("%-%-[^\n]*", "")
    local body = assert(text:match("^%s*USER_CONF%s*=%s*{(.-)}%s*;?%s*$"), "invalid preferences")
    local result = {}
    while not body:match("^%s*$") do
        local key, token, rest = body:match("^%s*([%a_][%w_]*)%s*=%s*([^,;]-)%s*[,;](.*)$")
        if not key then
            key, token = body:match("^%s*([%a_][%w_]*)%s*=%s*([^,;]-)%s*$")
        end
        assert(schema[key] and result[key] == nil, "unknown or duplicate preference")
        local value
        if token == "true" or token == "false" then
            value = token == "true"
        elseif token:match("^%-?%d+%.?%d*$") and #token <= 9 then
            value = tonumber(token)
        elseif #token <= 34 then
            value = token:match('^"([%w /:._%%%-]+)"$') or token:match("^'([%w /:._%%%-]+)'$")
        end
        assert(type(value) == schema[key], "invalid preference value")
        result[key] = value
        body = rest or ""
    end
    USER_CONF = result
end

-- Every module gets its own capabilities. No fallback to the boot globals.
local function execute(path, env)
    local source = read(path, 8192)
    local chunk = load(source, "@" .. path, "t", env)
    assert(chunk, "invalid startup script")
    return chunk()
end

local function log(text)
    assert(type(text) == "string" and #text <= 120 and not text:find("%c"), "invalid log line")
    print(text)
end

local function guard(path)
    local env = {print = log, type = type, ipairs = ipairs,
                 c3_file_exists = c3_file_exists, c3_get_heap_kb = c3_get_heap_kb,
                 c3_troops_watch = c3_troops_watch}
    execute(path, env)
    assert(type(env.troops) == "table" and env.troops.check_system() == true, "system check failed")
    troops = env.troops
end

local function helpers(path)
    local ui = execute(path, {
        c3_cls = c3_cls, c3_print = c3_print, c3_update = c3_update,
        c3_drawRFrame = c3_drawRFrame, c3_drawRBox = c3_drawRBox,
        c3_set_font = c3_set_font, map = map
    })
    assert(type(ui) == "table" and type(ui.progress) == "function"
           and type(ui.message) == "function", "invalid UI module")
    sys.ui = ui
end

local steps = {
    {"System check", "/security/troops.lua", guard},
    {"User preferences", "/cfg/user_prefs.lua", preferences},
    {"Display helpers", "/lib/ui.lua", helpers},
    {"Startup hook", "/systemd/rclocal.lua", function(path)
        assert(execute(path, {print = log}) ~= false, "startup hook failed")
    end}
}

local function render(done, title, detail)
    c3_cls()
    c3_set_font(1)
    c3_print(string.format("%d/%d  %3d%%", done, #steps, done * 100 // #steps), 80, 8)
    c3_draw_line(2, 12, 125, 12)
    c3_set_font(2)
    c3_print(title, 2, 25)
    c3_set_font(1)
    c3_print(detail, 2, 36)
    c3_draw_frame(2, 41, 124, 7)
    if done > 0 then c3_draw_box(4, 43, done * 120 // #steps, 3) end
    c3_update()
end

-- Firmware exposes debug to init only. Publisher has its own outer instruction limit.
local function run(step, path)
    if not debug or not debug.sethook then return pcall(step, path) end
    local previous, mask, count = debug.gethook()
    debug.sethook(function() error("instruction limit", 0) end, "", 30000)
    local ok = pcall(step, path)
    if previous then debug.sethook(previous, mask, count) else debug.sethook() end
    return ok
end

USER_CONF = {}
for i, step in ipairs(steps) do
    local title, path, action = table.unpack(step)
    render(i - 1, title, path)
    local t = c3_get_uptime()
    if not run(action, path) then
        print("[INIT/WARN] Blocked " .. path)
        render(i - 1, "Startup blocked", path)
        c3_sleep(1200)
        return false
    end
    local elapsed = c3_get_uptime() - t
    print(string.format("[INIT/OK] %s (%d ms)", path, elapsed))
    if elapsed < 300 then c3_sleep(300 - elapsed) end
end

sys.gc()

local summary = string.format("%d ms / Lua %.1f KB",
    c3_get_uptime() - started, sys.mem())

render(#steps, "Lua ready", summary)
print("[INIT] " .. summary .. " / 0 warnings")
c3_sleep(300)

local function anniversary()
    for frame = 0, 59 do
        c3_cls()
        c3_set_font(1)

        for i = 1, 16 do
            local x = (i * 37 + frame * (i % 3 - 1)) % 128
            local y = (i * 13 + frame * (i % 2 + 1)) % 64

            if y < 13 or y > 53 then
                c3_draw_box(x, y, 2, 2)
            end
        end

        c3_print("1st Anniversary of", 19, 19)

        c3_set_font(2)
        c3_print("C3OS!", 43, 34)

        c3_set_font(1)
        c3_print("2025 - 2026", 36, 45)
        c3_print("One year. Still evolving.", 2, 54)

        c3_draw_line(0, 63, frame * 127 // 59, 63)

        c3_update()
        c3_sleep(50)
    end
end

local ok, err = pcall(anniversary)
if not ok then
    print("[INIT/WARN] Anniversary animation failed")
end

c3_cls()
c3_update()
return true