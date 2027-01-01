-- Thin MPC OS 3.11 API adapter for s61-mpc (Lua 5.4).
-- Strictly bridges transport messages to mpc.* API calls with zero UI state machine logic.

local function load_protocol()
    local ok, mod = pcall(require, "protocol")
    if ok then
        return mod
    end
    return require("lua.protocol")
end

local protocol = load_protocol()

local mpc_adapter = {}
mpc_adapter.__index = mpc_adapter

mpc_adapter.API_VERSION = 0x01
mpc_adapter.TRACK_NAME_BYTES_MAX = 32
mpc_adapter.QLINK_INDEX_MAX = 15
mpc_adapter.BPM_X100_MAX = 65535
mpc_adapter.PLAYHEAD_TICKS_MAX = 0xFFFFFFFF

-- Transport state flag bits (MSG_STATE_TRANSPORT byte 0).
mpc_adapter.FLAG_PLAYING = 0x01
mpc_adapter.FLAG_RECORDING = 0x02
mpc_adapter.FLAG_OVERDUB = 0x04
mpc_adapter.FLAG_LOOP = 0x08
mpc_adapter.FLAG_METRONOME = 0x10

-- Track state flag bits (MSG_STATE_TRACK byte 1).
mpc_adapter.TRACK_FLAG_MUTE = 0x01
mpc_adapter.TRACK_FLAG_SOLO = 0x02
mpc_adapter.TRACK_FLAG_ARMED = 0x04

-- Button IDs (MSG_CMD_PRESS_BUTTON byte 0).
mpc_adapter.BTN_PLAY = 0x01
mpc_adapter.BTN_STOP = 0x02
mpc_adapter.BTN_RECORD = 0x03
mpc_adapter.BTN_OVERDUB = 0x04
mpc_adapter.BTN_UNDO = 0x05
mpc_adapter.BTN_REDO = 0x06
mpc_adapter.BTN_LOOP = 0x07
mpc_adapter.BTN_METRONOME = 0x08

-- Track parameter IDs (MSG_CMD_TRACK_PARAM byte 1).
mpc_adapter.PARAM_VOLUME = 0x01
mpc_adapter.PARAM_PAN = 0x02
mpc_adapter.PARAM_MUTE = 0x03
mpc_adapter.PARAM_SOLO = 0x04

assert(mpc_adapter.TRACK_NAME_BYTES_MAX <= 64, "TRACK_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.QLINK_INDEX_MAX == 15, "QLINK_INDEX_MAX must match 16 Q-Links")

local string_byte = string.byte
local string_char = string.char

local function clamp_int(value, min_val, max_val)
    if type(value) ~= "number" then
        return min_val
    end
    local floored = math.floor(value)
    if floored < min_val then
        return min_val
    end
    if floored > max_val then
        return max_val
    end
    return floored
end

local function read_value(node, fallback)
    if type(node) == "table" and node.value ~= nil then
        return node.value
    end
    return fallback
end

local function encode_u16_le(value)
    local clamped = clamp_int(value, 0, 0xFFFF)
    return string_char(clamped & 0xFF, (clamped >> 8) & 0xFF)
end

local function encode_u32_le(value)
    local clamped = clamp_int(value, 0, 0xFFFFFFFF)
    return string_char(
        clamped & 0xFF,
        (clamped >> 8) & 0xFF,
        (clamped >> 16) & 0xFF,
        (clamped >> 24) & 0xFF
    )
end

local function decode_i8(byte_val)
    assert(byte_val >= 0 and byte_val <= 255, "byte_val out of u8 range")
    if byte_val >= 128 then
        return byte_val - 256
    end
    return byte_val
end

local function resolve_track(mpc_api, track_index)
    local tracks = mpc_api.tracks
    if type(tracks) ~= "table" then
        return nil
    end
    local normal = tracks.normalTracks
    if type(normal) ~= "table" then
        return nil
    end
    local normal_count = read_value(normal.Count, 0)
    if track_index >= 0 and track_index < normal_count then
        return normal[track_index]
    end
    local masters = tracks.masterTracks
    if type(masters) == "table" then
        local master_count = read_value(masters.Count, 0)
        local master_index = track_index - normal_count
        if master_index >= 0 and master_index < master_count then
            return masters[master_index]
        end
    end
    return nil
end

local function dispatch_press_button(mpc_api, payload_bytes)
    if #payload_bytes < 2 then
        return false
    end
    local button_id = string_byte(payload_bytes, 1)
    local pressed = string_byte(payload_bytes, 2)
    if pressed == 0 then
        return true
    end
    local seq = mpc_api.sequencer
    local cmd = mpc_api.commandManager

    if button_id == mpc_adapter.BTN_PLAY and type(seq) == "table" and seq.Play then
        seq.Play()
        return true
    elseif button_id == mpc_adapter.BTN_STOP and type(seq) == "table" and seq.Stop then
        seq.Stop()
        return true
    elseif button_id == mpc_adapter.BTN_RECORD and type(seq) == "table" and seq.Record then
        seq.Record()
        return true
    elseif button_id == mpc_adapter.BTN_OVERDUB and type(seq) == "table" and seq.Overdub then
        seq.Overdub()
        return true
    elseif button_id == mpc_adapter.BTN_UNDO and type(cmd) == "table" and cmd.Undo then
        cmd.Undo()
        return true
    elseif button_id == mpc_adapter.BTN_REDO and type(cmd) == "table" and cmd.Redo then
        cmd.Redo()
        return true
    elseif button_id == mpc_adapter.BTN_LOOP
        and type(seq) == "table"
        and type(seq.Loop) == "table"
    then
        seq.Loop.value = not read_value(seq.Loop, false)
        return true
    elseif button_id == mpc_adapter.BTN_METRONOME
        and type(seq) == "table"
        and type(seq.MetronomeEnabled) == "table"
    then
        seq.MetronomeEnabled.value = not read_value(seq.MetronomeEnabled, false)
        return true
    end
    return false
end

local function dispatch_launch_clip(mpc_api, clip_aperture, payload_bytes)
    if #payload_bytes < 2 then
        return false
    end
    local track_index = string_byte(payload_bytes, 1)
    local clip_row = string_byte(payload_bytes, 2)
    local matrix = mpc_api.clipMatrix

    if clip_row == 0
        and type(matrix) == "table"
        and type(matrix.TriggerArrangeTrack) == "function"
    then
        matrix.TriggerArrangeTrack(track_index)
        return true
    end
    if type(clip_aperture) == "table" and type(clip_aperture.TriggerClip) == "function" then
        clip_aperture.TriggerClip(track_index, clip_row)
        return true
    end
    if type(matrix) == "table" and type(matrix.TriggerClip) == "function" then
        matrix.TriggerClip(track_index, clip_row)
        return true
    end
    return false
end

local function dispatch_track_param(mpc_api, payload_bytes)
    if #payload_bytes < 3 then
        return false
    end
    local track_index = string_byte(payload_bytes, 1)
    local param_id = string_byte(payload_bytes, 2)
    local value_u8 = string_byte(payload_bytes, 3)

    local track = resolve_track(mpc_api, track_index)
    if type(track) ~= "table" then
        return false
    end

    if param_id == mpc_adapter.PARAM_VOLUME and type(track.Volume) == "table" then
        track.Volume.value = clamp_int(value_u8, 0, 127) / 127.0
        return true
    elseif param_id == mpc_adapter.PARAM_PAN and type(track.Pan) == "table" then
        track.Pan.value = clamp_int(value_u8, 0, 127) / 127.0
        return true
    elseif param_id == mpc_adapter.PARAM_MUTE and type(track.Mute) == "table" then
        track.Mute.value = (value_u8 ~= 0)
        return true
    elseif param_id == mpc_adapter.PARAM_SOLO and type(track.Solo) == "table" then
        track.Solo.value = (value_u8 ~= 0)
        return true
    end
    return false
end

local function dispatch_rotate_qlink(mpc_api, payload_bytes)
    if #payload_bytes < 3 then
        return false
    end
    local qlink_index = string_byte(payload_bytes, 1)
    if qlink_index > mpc_adapter.QLINK_INDEX_MAX then
        return false
    end
    local delta_clicks = decode_i8(string_byte(payload_bytes, 2))
    local fine_mode = string_byte(payload_bytes, 3) ~= 0

    local surface = mpc_api.controlSurface
    if type(surface) ~= "table" or type(surface.qlinks) ~= "table" then
        return false
    end
    local qlink = surface.qlinks[qlink_index]
    if type(qlink) ~= "table" or type(qlink.Twist) ~= "function" then
        return false
    end
    qlink.Twist(delta_clicks, fine_mode)
    return true
end

function mpc_adapter.new(transport_inst, mpc_api, clip_aperture)
    assert(type(transport_inst) == "table", "transport_inst must be a table")
    assert(type(transport_inst.send) == "function", "transport_inst.send required")
    assert(type(transport_inst.on_message) == "function", "transport_inst.on_message required")
    assert(type(mpc_api) == "table", "mpc_api must be a table")

    local instance = setmetatable({
        transport = transport_inst,
        mpc = mpc_api,
        clip_aperture = clip_aperture,
    }, mpc_adapter)

    local ok, err_code = transport_inst:on_message(function(msg_type, payload_bytes)
        instance:handle_message(msg_type, payload_bytes)
    end)
    assert(ok, "failed to register adapter message handler: " .. tostring(err_code))
    return instance
end

function mpc_adapter:send_hello(api_version, flags)
    local ver = clamp_int(api_version or mpc_adapter.API_VERSION, 0, 255)
    local flg = clamp_int(flags or 0, 0, 255)
    local payload = string_char(protocol.PROTOCOL_VERSION, ver, flg)
    return self.transport:send(protocol.MSG_HELLO, payload)
end

function mpc_adapter:send_transport_state()
    local seq = self.mpc.sequencer
    if type(seq) ~= "table" then
        return false, "missing_sequencer"
    end

    local flags = 0
    if read_value(seq.Playing, false) then
        flags = flags | mpc_adapter.FLAG_PLAYING
    end
    if read_value(seq.RecordState, 0) ~= 0 then
        flags = flags | mpc_adapter.FLAG_RECORDING
    end
    if read_value(seq.OverdubState, 0) ~= 0 then
        flags = flags | mpc_adapter.FLAG_OVERDUB
    end
    if read_value(seq.Loop, false) then
        flags = flags | mpc_adapter.FLAG_LOOP
    end
    if read_value(seq.MetronomeEnabled, false) then
        flags = flags | mpc_adapter.FLAG_METRONOME
    end

    local bpm = type(seq.GetBPM) == "function" and seq.GetBPM() or 120.0
    local bpm_x100 = clamp_int(math.floor(bpm * 100 + 0.5), 0, mpc_adapter.BPM_X100_MAX)
    local ticks = type(seq.PlayheadPosition) == "function" and seq.PlayheadPosition() or 0
    local payload = string_char(flags) .. encode_u16_le(bpm_x100) .. encode_u32_le(ticks)
    return self.transport:send(protocol.MSG_STATE_TRANSPORT, payload)
end

function mpc_adapter:send_track_state()
    local tracks = self.mpc.tracks
    if type(tracks) ~= "table" or type(tracks.currentTrack) ~= "table" then
        return false, "missing_current_track"
    end
    local current = tracks.currentTrack
    local track_index = clamp_int(read_value(current.Index, 0), 0, 255)
    local flags = 0
    if read_value(current.Mute, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_MUTE
    end
    if read_value(current.Solo, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_SOLO
    end
    if read_value(current.Armed, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_ARMED
    end

    local vol_f = read_value(current.Volume, 0.0)
    local pan_f = read_value(current.Pan, 0.5)
    local vol_u8 = clamp_int(math.floor(vol_f * 127 + 0.5), 0, 127)
    local pan_u8 = clamp_int(math.floor(pan_f * 127 + 0.5), 0, 127)

    local name = read_value(current.Name, "")
    if type(name) ~= "string" then
        name = ""
    end
    if #name > mpc_adapter.TRACK_NAME_BYTES_MAX then
        name = string.sub(name, 1, mpc_adapter.TRACK_NAME_BYTES_MAX)
    end

    local payload = string_char(track_index, flags, vol_u8, pan_u8, #name) .. name
    return self.transport:send(protocol.MSG_STATE_TRACK, payload)
end

function mpc_adapter:handle_message(msg_type, payload_bytes)
    if type(payload_bytes) ~= "string" then
        return false
    end
    if msg_type == protocol.MSG_PING then
        local ok = self.transport:send(protocol.MSG_PONG, payload_bytes)
        return ok
    elseif msg_type == protocol.MSG_CMD_PRESS_BUTTON then
        return dispatch_press_button(self.mpc, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_LAUNCH_CLIP then
        return dispatch_launch_clip(self.mpc, self.clip_aperture, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_TRACK_PARAM then
        return dispatch_track_param(self.mpc, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_ROTATE_QLINK then
        return dispatch_rotate_qlink(self.mpc, payload_bytes)
    end
    return false
end

return mpc_adapter
