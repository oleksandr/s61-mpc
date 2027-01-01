-- Thin MPC OS 3.11 API adapter for s61-mpc (Lua 5.4).
-- Strictly bridges transport messages to mpc.* API calls with zero UI state machine logic.

local function load_module(short_name, fallback_name)
    local ok, mod = pcall(require, short_name)
    if ok then
        return mod
    end
    return require(fallback_name)
end

local protocol = load_module("protocol", "lua.protocol")
local layouts = load_module("layouts", "lua.layouts")
local transport_midi = load_module("transport_midi", "lua.transport_midi")

local mpc_adapter = {}
mpc_adapter.__index = mpc_adapter

mpc_adapter.API_VERSION = 0x01
mpc_adapter.HELPER_PORT_INDEX = 0
mpc_adapter.TIMER_INTERVAL_MS = 40
mpc_adapter.IDLE_POLL_DIVISOR = 10
mpc_adapter.TRACK_NAME_BYTES_MAX = layouts.STATE_TRACK.text_bytes_max
mpc_adapter.MIXER_TRACKS_MAX = layouts.STATE_MIXER.record_count_max
mpc_adapter.QLINK_INDEX_MAX = 15
mpc_adapter.QLINK_NAME_BYTES_MAX = layouts.STATE_QLINK.text_bytes_max
mpc_adapter.SEQUENCE_NAME_BYTES_MAX = layouts.STATE_SEQUENCE.text_bytes_max
mpc_adapter.SETUP_OPTIONS_MAX = layouts.SETUP_OPTIONS_SYNC.opaque_bytes_max
mpc_adapter.SETUP_SYNC_VERSION = 1
mpc_adapter.BPM_X100_MAX = 65535
mpc_adapter.PLAYHEAD_TICKS_MAX = 0xFFFFFFFF

-- Transport state flag bits (MSG_STATE_TRANSPORT byte 0).
mpc_adapter.FLAG_PLAYING = layouts.transport_flag.PLAYING
mpc_adapter.FLAG_RECORDING = layouts.transport_flag.RECORDING
mpc_adapter.FLAG_OVERDUB = layouts.transport_flag.OVERDUB
mpc_adapter.FLAG_LOOP = layouts.transport_flag.LOOP
mpc_adapter.FLAG_METRONOME = layouts.transport_flag.METRONOME

-- Track state flag bits (MSG_STATE_TRACK byte 1 / MSG_STATE_MIXER record byte 0).
mpc_adapter.TRACK_FLAG_MUTE = layouts.track_flag.MUTE
mpc_adapter.TRACK_FLAG_SOLO = layouts.track_flag.SOLO
mpc_adapter.TRACK_FLAG_ARMED = layouts.track_flag.ARMED

-- Timeline and sequence flag bits.
mpc_adapter.TIMELINE_FLAG_LOOP = layouts.timeline_flag.LOOP
mpc_adapter.TIMELINE_FLAG_PUNCH = layouts.timeline_flag.PUNCH
mpc_adapter.SEQUENCE_FLAG_USED = layouts.sequence_flag.USED
mpc_adapter.SEQUENCE_FLAG_ACTIVE = layouts.sequence_flag.ACTIVE

-- Button IDs (MSG_CMD_PRESS_BUTTON byte 0).
mpc_adapter.BTN_PLAY = layouts.mpc_button.PLAY
mpc_adapter.BTN_STOP = layouts.mpc_button.STOP
mpc_adapter.BTN_RECORD = layouts.mpc_button.RECORD
mpc_adapter.BTN_OVERDUB = layouts.mpc_button.OVERDUB
mpc_adapter.BTN_UNDO = layouts.mpc_button.UNDO
mpc_adapter.BTN_REDO = layouts.mpc_button.REDO
mpc_adapter.BTN_LOOP = layouts.mpc_button.LOOP
mpc_adapter.BTN_METRONOME = layouts.mpc_button.METRONOME

-- Track parameter IDs (MSG_CMD_TRACK_PARAM byte 1).
mpc_adapter.PARAM_VOLUME = layouts.track_param.VOLUME
mpc_adapter.PARAM_PAN = layouts.track_param.PAN
mpc_adapter.PARAM_MUTE = layouts.track_param.MUTE
mpc_adapter.PARAM_SOLO = layouts.track_param.SOLO
mpc_adapter.PARAM_MONITOR = layouts.track_param.MONITOR
mpc_adapter.PARAM_SEND_1 = layouts.track_param.SEND_1
mpc_adapter.PARAM_SEND_2 = layouts.track_param.SEND_2
mpc_adapter.PARAM_SEND_3 = layouts.track_param.SEND_3
mpc_adapter.PARAM_SEND_4 = layouts.track_param.SEND_4

assert(mpc_adapter.TRACK_NAME_BYTES_MAX <= 64, "TRACK_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.MIXER_TRACKS_MAX == 8, "MIXER_TRACKS_MAX must be 8")
assert(mpc_adapter.QLINK_INDEX_MAX == 15, "QLINK_INDEX_MAX must match 16 Q-Links")
assert(mpc_adapter.QLINK_NAME_BYTES_MAX <= 64, "QLINK_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.SEQUENCE_NAME_BYTES_MAX <= 64, "SEQUENCE_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.SETUP_OPTIONS_MAX == 20, "SETUP_OPTIONS_MAX must be 20")
assert(mpc_adapter.TIMER_INTERVAL_MS >= 10, "TIMER_INTERVAL_MS below lower bound")
assert(mpc_adapter.TIMER_INTERVAL_MS <= 1000, "TIMER_INTERVAL_MS exceeds upper bound")
assert(mpc_adapter.IDLE_POLL_DIVISOR >= 1, "IDLE_POLL_DIVISOR must be >= 1")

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

local function norm_float_to_u7(value, default_val)
    if type(value) ~= "number" then
        value = default_val
    end
    return clamp_int(math.floor(value * 127 + 0.5), 0, 127)
end

local function read_number_field(tbl, keys, fallback)
    for index = 1, #keys do
        local field = tbl[keys[index]]
        if type(field) == "table" and type(field.value) == "number" then
            return field.value, true
        elseif type(field) == "number" then
            return field, true
        elseif type(field) == "function" then
            local ok, val = pcall(field)
            if ok and type(val) == "number" then
                return val, true
            end
        end
    end
    return fallback, false
end

local function read_bool_field(tbl, keys, fallback)
    for index = 1, #keys do
        local field = tbl[keys[index]]
        if type(field) == "table" and type(field.value) == "boolean" then
            return field.value, true
        elseif type(field) == "boolean" then
            return field, true
        end
    end
    return fallback, false
end

local function read_string_field(tbl, keys, max_bytes)
    for index = 1, #keys do
        local field = tbl[keys[index]]
        local text = nil
        if type(field) == "table" and type(field.value) == "string" then
            text = field.value
        elseif type(field) == "string" then
            text = field
        end
        if text ~= nil then
            if #text > max_bytes then
                return string.sub(text, 1, max_bytes), true
            end
            return text, true
        end
    end
    return "", false
end

local function read_track_flags(track)
    local flags = 0
    if read_value(track.Mute, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_MUTE
    end
    if read_value(track.Solo, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_SOLO
    end
    if read_value(track.RecArm, false) or read_value(track.Armed, false) then
        flags = flags | mpc_adapter.TRACK_FLAG_ARMED
    end
    return flags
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

local SURFACE_BUTTON_MAP = {
    [mpc_adapter.BTN_PLAY] = "play",
    [mpc_adapter.BTN_STOP] = "stop",
    [mpc_adapter.BTN_RECORD] = "record",
    [mpc_adapter.BTN_OVERDUB] = "overdub",
    [mpc_adapter.BTN_UNDO] = "undo",
}

local function press_surface_button(surface, name, is_pressed)
    if type(surface) ~= "table" then
        return false
    end
    local btn = surface[name]
    if type(btn) ~= "table" then
        return false
    end
    if is_pressed and type(btn.Hold) == "function" then
        btn.Hold()
        return true
    elseif not is_pressed and type(btn.Release) == "function" then
        btn.Release()
        return true
    end
    return false
end

local function dispatch_press_button(mpc_api, payload_bytes)
    if #payload_bytes < 2 then
        return false
    end
    local button_id = string_byte(payload_bytes, 1)
    local is_pressed = string_byte(payload_bytes, 2) ~= 0
    local surface = mpc_api.controlSurface

    local surface_name = SURFACE_BUTTON_MAP[button_id]
    if surface_name ~= nil and press_surface_button(surface, surface_name, is_pressed) then
        return true
    end
    if button_id == mpc_adapter.BTN_REDO
        and type(surface) == "table"
        and type(surface.shift) == "table"
        and type(surface.undo) == "table"
        and type(surface.shift.Hold) == "function"
        and type(surface.shift.Release) == "function"
        and type(surface.undo.Hold) == "function"
        and type(surface.undo.Release) == "function"
    then
        if is_pressed then
            surface.shift.Hold()
            surface.undo.Hold()
            surface.undo.Release()
            surface.shift.Release()
        end
        return true
    end
    if not is_pressed then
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

local function dispatch_track_send(track, send_index, value_u8)
    local normalized = clamp_int(value_u8, 0, 127) / 127.0
    if type(track.Sends) == "table" and type(track.Sends[send_index]) == "table" then
        track.Sends[send_index].value = normalized
        return true
    end
    local send_field = track["Send" .. send_index]
    if type(send_field) == "table" then
        send_field.value = normalized
        return true
    end
    return false
end

local function dispatch_track_param(mpc_api, payload_bytes)
    if #payload_bytes < layouts.CMD_TRACK_PARAM.header_bytes then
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
    elseif param_id == mpc_adapter.PARAM_MONITOR then
        local mode = clamp_int(value_u8, 0, 3)
        if type(track.MonitorMode) == "table" then
            track.MonitorMode.value = mode
            return true
        elseif type(track.Monitor) == "table" then
            track.Monitor.value = mode
            return true
        end
    elseif param_id >= mpc_adapter.PARAM_SEND_1 and param_id <= mpc_adapter.PARAM_SEND_4 then
        local send_index = param_id - mpc_adapter.PARAM_SEND_1 + 1
        return dispatch_track_send(track, send_index, value_u8)
    end
    return false
end

local function dispatch_setup_option_set(options_tbl, payload_bytes)
    if #payload_bytes < layouts.SETUP_OPTION_SET.header_bytes then
        return false
    end
    local option_index = string_byte(payload_bytes, 1)
    local value_u8 = string_byte(payload_bytes, 2)
    if option_index >= mpc_adapter.SETUP_OPTIONS_MAX then
        return false
    end
    options_tbl[option_index] = value_u8
    return true
end

local function dispatch_setup_options_sync(options_tbl, payload_bytes)
    local hdr_len = layouts.SETUP_OPTIONS_SYNC.header_bytes
    if #payload_bytes < hdr_len then
        return false
    end
    local sync_version = string_byte(payload_bytes, 1)
    local option_count = string_byte(payload_bytes, 2)
    if sync_version ~= mpc_adapter.SETUP_SYNC_VERSION then
        return false
    end
    if option_count == 0 or option_count > mpc_adapter.SETUP_OPTIONS_MAX then
        return false
    end
    if #payload_bytes ~= hdr_len + option_count then
        return false
    end
    for index = 0, option_count - 1 do
        options_tbl[index] = string_byte(payload_bytes, hdr_len + 1 + index)
    end
    return true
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
        mixer_first_track = 0,
        options = {},
        last_transport_payload = nil,
        last_track_payload = nil,
        last_mixer_payload = nil,
        last_qlink_payloads = {},
        last_timeline_payload = nil,
        last_sequence_payload = nil,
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

function mpc_adapter:build_transport_payload()
    local seq = self.mpc.sequencer
    if type(seq) ~= "table" then
        return nil, "missing_sequencer"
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
    return payload, nil
end

function mpc_adapter:send_transport_state()
    local payload, err_code = self:build_transport_payload()
    if err_code ~= nil then
        return false, err_code
    end
    local ok, send_err = self.transport:send(protocol.MSG_STATE_TRANSPORT, payload)
    if ok then
        self.last_transport_payload = payload
    end
    return ok, send_err
end

function mpc_adapter:build_track_payload()
    local tracks = self.mpc.tracks
    if type(tracks) ~= "table" or type(tracks.currentTrack) ~= "table" then
        return nil, "missing_current_track"
    end
    local current = tracks.currentTrack
    local track_index = clamp_int(read_value(current.Index, 0), 0, 255)
    local resolved = resolve_track(self.mpc, track_index)
    local source = type(resolved) == "table" and resolved or current
    local flags = read_track_flags(source)
    local vol_u8 = norm_float_to_u7(read_value(source.Volume, 0.0), 0.0)
    local pan_u8 = norm_float_to_u7(read_value(source.Pan, 0.5), 0.5)
    local name, has_name = read_string_field(current, { "Name" }, mpc_adapter.TRACK_NAME_BYTES_MAX)
    if not has_name or #name == 0 then
        name = read_string_field(source, { "Name" }, mpc_adapter.TRACK_NAME_BYTES_MAX)
    end

    local payload = string_char(track_index, flags, vol_u8, pan_u8, #name) .. name
    return payload, nil
end

function mpc_adapter:send_track_state()
    local payload, err_code = self:build_track_payload()
    if err_code ~= nil then
        return false, err_code
    end
    local ok, send_err = self.transport:send(protocol.MSG_STATE_TRACK, payload)
    if ok then
        self.last_track_payload = payload
    end
    return ok, send_err
end

function mpc_adapter:build_mixer_payload(first_track)
    local base_track = clamp_int(
        first_track ~= nil and first_track or self.mixer_first_track, 0, 255
    )
    local records = {}
    local track_count = 0

    for offset = 0, mpc_adapter.MIXER_TRACKS_MAX - 1 do
        local track = resolve_track(self.mpc, base_track + offset)
        if type(track) ~= "table" then
            break
        end
        local flags = read_track_flags(track)
        local vol_u8 = norm_float_to_u7(read_value(track.Volume, 0.0), 0.0)
        local pan_u8 = norm_float_to_u7(read_value(track.Pan, 0.5), 0.5)
        track_count = track_count + 1
        records[track_count] = string_char(flags, vol_u8, pan_u8)
    end

    if track_count == 0 then
        return nil, "missing_tracks"
    end
    local payload = string_char(base_track, track_count) .. table.concat(records)
    return payload, nil
end

function mpc_adapter:send_mixer_state(first_track)
    local payload, err_code = self:build_mixer_payload(first_track)
    if err_code ~= nil then
        return false, err_code
    end
    local ok, send_err = self.transport:send(protocol.MSG_STATE_MIXER, payload)
    if ok then
        self.last_mixer_payload = payload
    end
    return ok, send_err
end

function mpc_adapter:build_qlink_payload(qlink_index)
    if type(qlink_index) ~= "number" or qlink_index < 0
        or qlink_index > mpc_adapter.QLINK_INDEX_MAX
    then
        return nil, "bad_qlink_index"
    end
    local idx = math.floor(qlink_index)
    local surface = self.mpc.controlSurface
    if type(surface) ~= "table" or type(surface.qlinks) ~= "table" then
        return nil, "missing_qlinks"
    end
    local qlink = surface.qlinks[idx]
    if type(qlink) ~= "table" then
        return nil, "missing_qlink"
    end

    local raw_val, has_val = read_number_field(qlink, { "value", "Value" }, 0)
    if not has_val and type(qlink.GetValue) == "function" then
        local ok_val, fetched = pcall(qlink.GetValue)
        if ok_val and type(fetched) == "number" then
            raw_val, has_val = fetched, true
        end
    end
    local name, has_name = read_string_field(
        qlink, { "TargetName", "name", "Name" }, mpc_adapter.QLINK_NAME_BYTES_MAX
    )
    if not has_val and not has_name then
        return nil, "missing_qlink_state"
    end

    local value_u8
    if type(qlink.value) ~= "number"
        and type(qlink.Value) == "table"
        and type(qlink.Value.value) == "number"
        and math.type(qlink.Value.value) == "float"
        and qlink.Value.value >= 0.0
        and qlink.Value.value <= 1.0
    then
        value_u8 = norm_float_to_u7(qlink.Value.value, 0.0)
    else
        value_u8 = clamp_int(math.floor(raw_val + 0.5), 0, 127)
    end

    local payload = string_char(idx, value_u8, #name) .. name
    return payload, nil
end

function mpc_adapter:build_timeline_payload()
    local seq = self.mpc.sequencer
    if type(seq) ~= "table" then
        return nil, "missing_sequencer"
    end

    local song_len_raw, has_len = read_number_field(
        seq, { "SongLengthBars", "SongLength", "LengthBars", "BarCount" }, 1
    )
    local playhead_raw, has_ph = read_number_field(seq, { "PlayheadBar", "CurrentBar" }, 1)
    local loop_start_raw, has_ls = read_number_field(seq, { "LoopStartBar", "LoopStart" }, 1)
    local loop_end_raw, has_le = read_number_field(
        seq, { "LoopEndBar", "LoopEnd" }, song_len_raw
    )
    local punch_in_raw, has_pi = read_number_field(seq, { "PunchInBar", "PunchIn" }, 1)
    local punch_out_raw, has_po = read_number_field(
        seq, { "PunchOutBar", "PunchOut" }, song_len_raw
    )
    local punch_on, has_punch = read_bool_field(
        seq, { "PunchEnabled", "Punch", "AutoPunch" }, false
    )

    if not (has_len or has_ph or has_ls or has_le or has_pi or has_po or has_punch) then
        return nil, "missing_timeline"
    end

    local flags = 0
    if read_bool_field(seq, { "Loop" }, false) then
        flags = flags | mpc_adapter.TIMELINE_FLAG_LOOP
    end
    if punch_on then
        flags = flags | mpc_adapter.TIMELINE_FLAG_PUNCH
    end

    local song_len = clamp_int(song_len_raw, 1, 0xFFFF)
    local playhead = clamp_int(playhead_raw, 1, song_len)
    local loop_start = clamp_int(loop_start_raw, 1, song_len)
    local loop_end = clamp_int(loop_end_raw, loop_start, song_len)
    local punch_in = clamp_int(punch_in_raw, 1, song_len)
    local punch_out = clamp_int(punch_out_raw, punch_in, song_len)

    local payload = string_char(flags)
        .. encode_u16_le(song_len)
        .. encode_u16_le(playhead)
        .. encode_u16_le(loop_start)
        .. encode_u16_le(loop_end)
        .. encode_u16_le(punch_in)
        .. encode_u16_le(punch_out)
    return payload, nil
end

local function resolve_active_sequence(mpc_api)
    local seq = mpc_api.sequencer
    if type(seq) == "table" and type(seq.currentSequence) == "table" then
        return seq.currentSequence
    end
    local seqs = mpc_api.sequences
    if type(seqs) ~= "table" then
        return nil
    end
    if type(seqs.currentSequence) == "table" then
        return seqs.currentSequence
    end
    local active_idx, has_idx = read_number_field(seqs, { "ActiveIndex", "activeIndex" }, 0)
    if has_idx and type(seqs[active_idx]) == "table" then
        return seqs[active_idx]
    end
    if type(seqs[0]) == "table" then
        return seqs[0]
    end
    return nil
end

function mpc_adapter:build_sequence_payload()
    local current_seq = resolve_active_sequence(self.mpc)
    if type(current_seq) ~= "table" then
        return nil, "missing_sequence"
    end

    local seq_index = clamp_int(read_number_field(current_seq, { "Index", "index" }, 0), 0, 255)
    local bar_count = clamp_int(
        read_number_field(current_seq, { "BarCount", "Bars", "Length", "bar_count" }, 0),
        0,
        0xFFFF
    )
    local name = read_string_field(
        current_seq, { "Name", "name" }, mpc_adapter.SEQUENCE_NAME_BYTES_MAX
    )
    local used, has_used = read_bool_field(current_seq, { "Used", "used" }, false)
    if not has_used then
        used = (#name > 0 and bar_count > 0)
    end
    local active, has_active = read_bool_field(current_seq, { "Active", "active" }, used)
    if not has_active then
        active = used
    end
    if active and not used then
        active = false
    end

    local flags = 0
    if used then
        flags = flags | mpc_adapter.SEQUENCE_FLAG_USED
    end
    if active then
        flags = flags | mpc_adapter.SEQUENCE_FLAG_ACTIVE
    end

    local payload = string_char(seq_index, flags)
        .. encode_u16_le(bar_count)
        .. string_char(#name)
        .. name
    return payload, nil
end

function mpc_adapter:send_setup_option(option_index, value)
    if type(option_index) ~= "number" or option_index < 0
        or option_index >= mpc_adapter.SETUP_OPTIONS_MAX
    then
        return false, "bad_option_index"
    end
    local idx = math.floor(option_index)
    local val = clamp_int(value, 0, 255)
    local payload = string_char(idx, val)
    local ok, err_code = self.transport:send(protocol.MSG_SETUP_OPTION_SET, payload)
    if ok then
        self.options[idx] = val
    end
    return ok, err_code
end

local function poll_single_delta(self, msg_type, payload, cache_key)
    if payload == nil or payload == self[cache_key] then
        return 0
    end
    local ok = self.transport:send(msg_type, payload)
    if ok then
        self[cache_key] = payload
        return 1
    end
    return 0
end

function mpc_adapter:poll_state_deltas()
    local sent_count = 0
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_TRANSPORT, self:build_transport_payload(),
        "last_transport_payload"
    )
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_TRACK, self:build_track_payload(),
        "last_track_payload"
    )
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_MIXER, self:build_mixer_payload(self.mixer_first_track),
        "last_mixer_payload"
    )
    for qlink_index = 0, mpc_adapter.QLINK_INDEX_MAX do
        local qlink_payload = self:build_qlink_payload(qlink_index)
        if qlink_payload ~= nil and qlink_payload ~= self.last_qlink_payloads[qlink_index] then
            if self.transport:send(protocol.MSG_STATE_QLINK, qlink_payload) then
                self.last_qlink_payloads[qlink_index] = qlink_payload
                sent_count = sent_count + 1
            end
        end
    end
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_TIMELINE, self:build_timeline_payload(),
        "last_timeline_payload"
    )
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_SEQUENCE, self:build_sequence_payload(),
        "last_sequence_payload"
    )
    return sent_count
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
    elseif msg_type == protocol.MSG_SETUP_OPTION_SET then
        return dispatch_setup_option_set(self.options, payload_bytes)
    elseif msg_type == protocol.MSG_SETUP_OPTIONS_SYNC then
        return dispatch_setup_options_sync(self.options, payload_bytes)
    end
    return false
end

local function normalize_sysex_frame(raw_data)
    if type(raw_data) ~= "string" or #raw_data == 0 then
        return raw_data
    end
    local has_start = string_byte(raw_data, 1) == protocol.SYSEX_START
    local has_end = string_byte(raw_data, #raw_data) == protocol.SYSEX_END
    if has_start and has_end then
        return raw_data
    end
    if not has_start and not has_end then
        return string_char(protocol.SYSEX_START)
            .. raw_data
            .. string_char(protocol.SYSEX_END)
    end
    return raw_data
end

local function resolve_mpc_context(globals)
    local ctrl = globals.kompleteKontrolS61Controls
    local midi_out = (type(ctrl) == "table" and ctrl.midiOut) or globals.midiOut
    local timer = (type(ctrl) == "table" and ctrl.timer) or globals.timer
    local aperture = (type(ctrl) == "table" and ctrl.clipMatrixAperture)
        or globals.clipMatrixAperture
    return globals.mpc, midi_out, timer, aperture
end

local function stop_timer_if_present(timer)
    if type(timer) == "table" and type(timer.Stop) == "function" then
        timer.Stop()
    end
end

local function start_timer_if_present(timer, interval_ms)
    if type(timer) == "table" and type(timer.Start) == "function" then
        timer.Start(interval_ms)
    end
end

local function noop_midi_handler()
end

local function create_on_load_handler(globals, state)
    return function()
        local mpc_api, midi_out, timer, aperture = resolve_mpc_context(globals)
        if type(mpc_api) ~= "table"
            or type(midi_out) ~= "table"
            or type(midi_out.SendMIDISysex) ~= "function"
        then
            return false, "missing_mpc_runtime"
        end
        local sender = transport_midi.mpc_sysex_sender(midi_out, mpc_adapter.HELPER_PORT_INDEX)
        local tr = transport_midi.new(sender)
        local adapter = mpc_adapter.new(tr, mpc_api, aperture)
        local ok_seen, err_seen = tr:on_message(function()
            state.helper_seen = true
        end)
        assert(ok_seen, "failed to register helper_seen handler: " .. tostring(err_seen))
        state.transport = tr
        state.adapter = adapter
        state.loaded = true
        state.in_timer = false
        state.tick_count = 0
        state.helper_seen = false
        local ok, err_code = adapter:send_hello(mpc_adapter.API_VERSION, 0)
        start_timer_if_present(timer, mpc_adapter.TIMER_INTERVAL_MS)
        return ok, err_code
    end
end

local function create_handle_midi_sysex(state)
    return function(arg1, arg2)
        if state.transport == nil then
            return false, "not_loaded"
        end
        local raw_data = (arg2 ~= nil) and arg2 or arg1
        if type(raw_data) == "table" then
            local chars = {}
            local count = math.min(#raw_data, protocol.SYSEX_BYTES_MAX)
            for idx = 1, count do
                local byte_val = raw_data[idx]
                if type(byte_val) ~= "number" then
                    return false, protocol.ERR_BAD_TYPE
                end
                chars[idx] = string_char(clamp_int(byte_val, 0, 255))
            end
            raw_data = table.concat(chars)
        end
        if type(raw_data) ~= "string" then
            return false, protocol.ERR_BAD_TYPE
        end
        return state.transport:handle_sysex(normalize_sysex_frame(raw_data))
    end
end

local function create_handle_midi_cc(state)
    return function(arg1, arg2, arg3, arg4)
        if state.transport == nil then
            return false, "not_loaded"
        end
        local channel, cc, value
        if type(arg1) == "table" then
            channel, cc, value = arg2, arg3, arg4
        else
            channel, cc, value = arg1, arg2, arg3
        end
        return state.transport:handle_cc(channel, cc, value)
    end
end

local function create_handle_timer(state)
    return function()
        if not state.loaded or state.adapter == nil or state.in_timer then
            return 0
        end
        local tick = state.tick_count
        state.tick_count = tick + 1
        if not state.helper_seen and (tick % mpc_adapter.IDLE_POLL_DIVISOR) ~= 0 then
            return 0
        end
        state.in_timer = true
        local ok, sent = pcall(state.adapter.poll_state_deltas, state.adapter)
        state.in_timer = false
        return ok and sent or 0
    end
end

local function bind_lifecycle_hooks(globals, ctrl, hooks)
    ctrl.OnLoad = hooks.on_load
    ctrl.OnUnload = hooks.on_unload
    ctrl.HandleMIDISysex = hooks.handle_midi_sysex
    ctrl.HandleMIDICC = hooks.handle_midi_cc
    ctrl.HandleTimer = hooks.handle_timer
    ctrl.HandleMIDINoteOn = noop_midi_handler
    ctrl.HandleMIDINoteOff = noop_midi_handler

    globals.OnLoad = hooks.on_load
    globals.OnUnload = hooks.on_unload
    globals.HandleMIDISysex = hooks.handle_midi_sysex
    globals.HandleMIDICC = hooks.handle_midi_cc
    globals.HandleTimer = hooks.handle_timer
end

function mpc_adapter.attach_mpc_hooks(globals, version_str)
    assert(type(globals) == "table", "globals must be a table")
    assert(type(version_str) == "string" and #version_str > 0, "version_str must be non-empty")

    if type(globals.setup) ~= "table" then
        globals.setup = {}
    end
    globals.setup.version = version_str

    if type(globals.kompleteKontrolS61Controls) ~= "table" then
        globals.kompleteKontrolS61Controls = {}
    end
    local ctrl = globals.kompleteKontrolS61Controls
    local state = {
        adapter = nil,
        transport = nil,
        loaded = false,
        in_timer = false,
        tick_count = 0,
        helper_seen = false,
    }

    local hooks = {
        on_load = create_on_load_handler(globals, state),
        on_unload = function()
            local _, _, timer = resolve_mpc_context(globals)
            stop_timer_if_present(timer)
            state.adapter = nil
            state.transport = nil
            state.loaded = false
            state.in_timer = false
            state.tick_count = 0
            state.helper_seen = false
        end,
        handle_midi_sysex = create_handle_midi_sysex(state),
        handle_midi_cc = create_handle_midi_cc(state),
        handle_timer = create_handle_timer(state),
    }

    bind_lifecycle_hooks(globals, ctrl, hooks)
    return state
end

return mpc_adapter
