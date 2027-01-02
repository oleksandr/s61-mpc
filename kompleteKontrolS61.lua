-----------------------------------------------------------------------------------------------
-- kompleteKontrolS61.lua
--
-- Thin MPC OS 3.11 launcher for Native Instruments Komplete Kontrol S49 / S61 MK2.
-- Starts s61helper via libs61launch.so (Gen 1) or libs61launch64.so (Gen 2) on load.
-- Keys, pitch/mod wheels, and pedals pass through unless SwallowKeys is active.
-----------------------------------------------------------------------------------------------

kompleteKontrolS61 = kompleteKontrolS61 or {}

local HELPER_LAUNCHERS = {
    "libs61launch.so",   -- Gen 1 MPCs (32-bit ARM)
    "libs61launch64.so", -- Gen 2 MPCs (64-bit ARM)
}
local HELPER_LAUNCHERS_COUNT_MAX = 2
local MIDI_NOTE_MIN = 0
local MIDI_NOTE_MAX = 127
local UNHEARD_NOTES_MAX = 16

assert(#HELPER_LAUNCHERS > 0, "HELPER_LAUNCHERS must be non-empty")
assert(#HELPER_LAUNCHERS <= HELPER_LAUNCHERS_COUNT_MAX, "HELPER_LAUNCHERS exceeds bound")

local function is_obj(val)
    local kind = type(val)
    return kind == "table" or kind == "userdata"
end

local function safe_field(obj, key)
    if not is_obj(obj) then
        return nil
    end
    local ok, val = pcall(function()
        return obj[key]
    end)
    if ok then
        return val
    end
    return nil
end

local function is_callable(val)
    local kind = type(val)
    if kind == "function" then
        return true
    end
    if not is_obj(val) then
        return false
    end
    local mt = getmetatable(val)
    return type(mt) == "table" and type(mt.__call) == "function"
end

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

-- Take the notes of all keys away from the tracks, or let them through again.
function kompleteKontrolS61.SwallowKeys(on)
    local want_swallow = on and true or false
    local is_swallowing = kompleteKontrolS61.unheard ~= nil
    if want_swallow == is_swallowing then
        return
    end

    local mappings = safe_field(kompleteKontrolS61, "mappings")
    local script = safe_field(mappings, "script")
    local fn_name = want_swallow and "AddNoteToScript" or "RemoveNoteToScript"
    local fn = safe_field(script, fn_name)
    if not is_callable(fn) then
        if not want_swallow then
            kompleteKontrolS61.unheard = nil
        end
        return
    end

    kompleteKontrolS61.unheard = want_swallow and 0 or nil
    for note = MIDI_NOTE_MIN, MIDI_NOTE_MAX do
        pcall(fn, 0, note)
    end
end

function kompleteKontrolS61.KeyHeard()
    if kompleteKontrolS61.unheard ~= nil then
        kompleteKontrolS61.unheard = 0
    end
end

-- Count of real keys held down right now, tracked regardless of SwallowKeys
-- state, so the helper can wait for "no keys held" before it starts swallowing.
kompleteKontrolS61.held_count = 0

function kompleteKontrolS61.HeldKeyCount()
    return kompleteKontrolS61.held_count
end

-- Only while SwallowKeys is on. Should the helper be gone, release keys after 16 unheard notes.
function kompleteKontrolS61.HandleMIDINoteOn(_channel, _note, velocity)
    if velocity == 0 then
        return
    end
    kompleteKontrolS61.held_count = kompleteKontrolS61.held_count + 1
    kompleteKontrolS61.KeyHeard()
    if kompleteKontrolS61.unheard == nil then
        return
    end
    kompleteKontrolS61.unheard = kompleteKontrolS61.unheard + 1
    if kompleteKontrolS61.unheard > UNHEARD_NOTES_MAX then
        kompleteKontrolS61.SwallowKeys(false)
    end
end

function kompleteKontrolS61.HandleMIDINoteOff(_channel, _note, _velocity)
    if kompleteKontrolS61.held_count > 0 then
        kompleteKontrolS61.held_count = kompleteKontrolS61.held_count - 1
    end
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
    kompleteKontrolS61.SwallowKeys(false)
    kompleteKontrolS61.held_count = 0
    local timer = safe_field(kompleteKontrolS61, "timer")
    local stop = safe_field(timer, "Stop")
    if is_callable(stop) then
        pcall(stop)
    end
end
