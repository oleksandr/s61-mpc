-----------------------------------------------------------------------------------------------
-- kompleteKontrolS61.lua
--
-- Thin MPC OS 3.11 launcher for Native Instruments Komplete Kontrol S49 / S61 MK2.
-- Starts s61helper via libs61launch.so (Gen 1) or libs61launch64.so (Gen 2) on load.
-- Keys, pitch/mod wheels, and pedals are left completely untouched.
-----------------------------------------------------------------------------------------------

kompleteKontrolS61 = kompleteKontrolS61 or {}

local HELPER_LAUNCHERS = {
    "libs61launch.so",   -- Gen 1 MPCs (32-bit ARM)
    "libs61launch64.so", -- Gen 2 MPCs (64-bit ARM)
}
local HELPER_LAUNCHERS_COUNT_MAX = 2

assert(#HELPER_LAUNCHERS > 0, "HELPER_LAUNCHERS must be non-empty")
assert(#HELPER_LAUNCHERS <= HELPER_LAUNCHERS_COUNT_MAX, "HELPER_LAUNCHERS exceeds bound")

local function find_script_folder()
    local ok, info = pcall(function()
        return debug.getinfo(1, "S")
    end)
    if not ok or type(info) ~= "table" or type(info.source) ~= "string" then
        return nil
    end
    local clean_path = string.gsub(info.source, "^@", "")
    return string.match(clean_path, "^(.*)/[^/]*$")
end

local SCRIPT_FOLDER = find_script_folder()

local function show_notification(primary, secondary)
    if type(mpc) ~= "table" or type(mpc.ui) ~= "table" then
        return
    end
    if type(mpc.ui.ShowTUIFeedback) == "function" then
        mpc.ui.ShowTUIFeedback(primary or "", secondary or "")
    end
end

local function start_helper()
    if type(SCRIPT_FOLDER) ~= "string" or #SCRIPT_FOLDER == 0 then
        return "helper failed: script folder unknown"
    end

    local reasons = {}
    local reason_count = 0
    for index = 1, #HELPER_LAUNCHERS do
        local name = HELPER_LAUNCHERS[index]
        local library_path = SCRIPT_FOLDER .. "/" .. name
        local ok, loaded_lib, load_err = pcall(package.loadlib, library_path, "*")
        if ok and loaded_lib then
            return "helper started"
        end
        reason_count = reason_count + 1
        reasons[reason_count] = name .. ": " .. tostring(ok and load_err or loaded_lib)
    end

    local message = "helper failed: " .. table.concat(reasons, "; ", 1, reason_count)
    print("kompleteKontrolS61: " .. message)
    return message
end

function kompleteKontrolS61.HandleMIDINoteOn(_channel, _note, _velocity)
end

function kompleteKontrolS61.HandleMIDINoteOff(_channel, _note, _velocity)
end

function kompleteKontrolS61.HandleMIDICC(_channel, _cc, _value)
end

function kompleteKontrolS61.HandleMIDISysex(_sysex_chars)
end

function kompleteKontrolS61.HandleTimer()
end

function kompleteKontrolS61.OnLoad()
    show_notification("Komplete Kontrol connected", start_helper())
end

function kompleteKontrolS61.OnUnload()
    if type(kompleteKontrolS61.timer) == "table"
        and type(kompleteKontrolS61.timer.Stop) == "function"
    then
        kompleteKontrolS61.timer.Stop()
    end
end
