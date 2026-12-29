---@diagnostic disable: undefined-global
-- Policy for the native Troops service. The boot VM can close after setup.
troops = { scan_seconds = 60 }

local essential = {
    "/cfg/update.json", "/cfg/user_prefs.lua", "/init.lua",
    "/lib/ui.lua", "/security/troops.lua", "/systemd/rclocal.lua"
}

function troops.check_system()
    local healthy = true
    for _, path in ipairs(essential) do
        if not c3_file_exists(path) then
            print("[TROOPS] Missing: " .. path)
            healthy = false
        end
    end
    if c3_get_heap_kb() < 10 then
        print("[TROOPS] Low memory")
        healthy = false
    end
    return healthy
end

-- Older firmware and the Publisher simulator only support boot checks.
if type(c3_troops_watch) == "function" then
    c3_troops_watch(troops.scan_seconds)
else
    print("[TROOPS] Boot checks only")
end
