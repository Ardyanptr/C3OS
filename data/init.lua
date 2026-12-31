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
    {"/security/troops.lua", guard},
    {"/cfg/user_prefs.lua", preferences},
    {"/lib/ui.lua", helpers},
    {"/systemd/rclocal.lua", function(path)
        assert(execute(path, {print = log}) ~= false, "startup hook failed")
    end}
}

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
    local path, action = table.unpack(step)
    local t = c3_get_uptime()
    if not run(action, path) then
        print("[INIT/WARN] Blocked " .. path)
        return false
    end
    local elapsed = c3_get_uptime() - t
    print(string.format("[INIT/OK] %s (%d ms)", path, elapsed))
    if c3_boot_progress then c3_boot_progress(i * 100 // #steps) end
end

sys.gc()

local summary = string.format("%d ms / Lua %.1f KB",
    c3_get_uptime() - started, sys.mem())

print("[INIT] " .. summary .. " / 0 warnings")
return true
