-- Auto-generated self-contained Lua 5.4 bundle for s61-mpc.
-- Do not edit manually; regenerate via tools/bundle_lua.py.

local BUNDLE_VERSION = "0.10.0"

-- BEGIN MODULE: protocol
package.preload["protocol"] = function(...)
-- Encapsulated binary SysEx framing protocol for s61-mpc (Lua 5.4 / MPC OS 3.11).
-- Wire format (must match helper/protocol.h byte-for-byte):
--   0xF0, 0x7D, 0x53, 0x36, 0x31, <proto_ver=0x01>, <msg_type (0x00..0x7F)>,
--   <packed_7bit_bytes...>, 0xF7
-- 7-bit packing groups up to 7 raw bytes into 1 flags byte (bit i = raw[i] & 0x80)
-- followed by g data bytes (raw[i] & 0x7F). Empty payload yields 0 packed bytes.

local protocol = {}

protocol.SYSEX_START = 0xF0
protocol.SYSEX_END = 0xF7
protocol.MANUFACTURER_ID = 0x7D
protocol.MAGIC_B0 = 0x53 -- 'S'
protocol.MAGIC_B1 = 0x36 -- '6'
protocol.MAGIC_B2 = 0x31 -- '1'
protocol.PROTOCOL_VERSION = 0x01

protocol.HEADER_BYTES = 7
protocol.FOOTER_BYTES = 1
protocol.GROUP_RAW_BYTES_MAX = 7
protocol.GROUP_PACKED_BYTES_MAX = 8
protocol.PAYLOAD_BYTES_MAX = 512
protocol.PACKED_BYTES_MAX = 586
protocol.SYSEX_BYTES_MIN = protocol.HEADER_BYTES + protocol.FOOTER_BYTES
protocol.SYSEX_BYTES_MAX =
    protocol.HEADER_BYTES + protocol.PACKED_BYTES_MAX + protocol.FOOTER_BYTES
protocol.MSG_TYPE_MAX = 0x7F

-- MIDI CC-frame transport constants (Helper -> MPC, aligned with helper/protocol.h).
protocol.CC_FRAME_START = 114
protocol.CC_FRAME_DATA = 115
protocol.CC_FRAME_END = 116
protocol.CC_CHANNEL = 0

-- Module-load constant invariants.
assert(protocol.SYSEX_BYTES_MIN == 8, "SYSEX_BYTES_MIN must be 8")
assert(protocol.PACKED_BYTES_MAX == 586, "PACKED_BYTES_MAX must be 586")
assert(protocol.SYSEX_BYTES_MAX == 594, "SYSEX_BYTES_MAX must be 594")
assert(protocol.CC_FRAME_START == 114, "CC_FRAME_START must be 114")
assert(protocol.CC_FRAME_DATA == 115, "CC_FRAME_DATA must be 115")
assert(protocol.CC_FRAME_END == 116, "CC_FRAME_END must be 116")
assert(protocol.CC_CHANNEL == 0, "CC_CHANNEL must be 0")

-- Message type constants (0x10..0x1F), aligned byte-for-byte with helper/protocol.h.
protocol.MSG_HELLO = 0x10
protocol.MSG_PING = 0x11
protocol.MSG_PONG = 0x12
protocol.MSG_STATE_TRACK = 0x13
protocol.MSG_STATE_TRANSPORT = 0x14
protocol.MSG_STATE_MIXER = 0x15
protocol.MSG_STATE_QLINK = 0x16
protocol.MSG_CMD_TRACK_PARAM = 0x17
protocol.MSG_CMD_LAUNCH_CLIP = 0x18
protocol.MSG_CMD_PRESS_BUTTON = 0x19
protocol.MSG_CMD_ROTATE_QLINK = 0x1A
protocol.MSG_SETUP_OPTION_SET = 0x1B
protocol.MSG_SETUP_OPTIONS_SYNC = 0x1C
-- 0x1D..0x1F are retired. Never reuse them for another meaning.
protocol.MSG_STATE_FX_SLOT = 0x20
protocol.MSG_STATE_FX_PRESETS = 0x21
protocol.MSG_STATE_LIST = 0x22
protocol.MSG_STATE_SOUND_KNOB = 0x23
protocol.MSG_STATE_TIMELINE = 0x24
protocol.MSG_STATE_NOTE = 0x25
protocol.MSG_STATE_SEQUENCE = 0x26
protocol.MSG_STATE_SONG = 0x27
protocol.MSG_STATE_CLIP = 0x28
protocol.MSG_STATE_KEY_LIGHTS = 0x29
protocol.MSG_CMD_STRIP_ACTION = 0x2A
protocol.MSG_CMD_EFFECTS_RPC = 0x2B
protocol.MSG_CMD_WINDOW_ACTION = 0x2C
protocol.MSG_CMD_SELECT_TRACK = 0x2D
protocol.MSG_STATE_TRACK_META = 0x2E

-- 0x2F..0x35: encoder/cursor forwarding for MPC mode, popup button
-- mirroring, CurrentMode/CurrentPopup sync, and the SwallowKeys handshake.
protocol.MSG_CMD_NAV_DIAL = 0x2F
protocol.MSG_CMD_NAV_BUTTON = 0x30
protocol.MSG_STATE_POPUP_BUTTONS = 0x31
protocol.MSG_CMD_POPUP_BUTTON = 0x32
protocol.MSG_STATE_ENGINE_MODE = 0x33
protocol.MSG_CMD_SWALLOW_KEYS = 0x34
protocol.MSG_STATE_SWALLOW_KEYS = 0x35

-- 0x36..0x37: Clip Tools RPC and project time-signature state.
protocol.MSG_CMD_CLIP_TOOL = 0x36
protocol.MSG_STATE_TIME_SIGNATURE = 0x37

-- Operational error codes.
protocol.ERR_BAD_TYPE = "bad_type"
protocol.ERR_BAD_MSG_TYPE = "bad_msg_type"
protocol.ERR_PAYLOAD_TOO_LARGE = "payload_too_large"
protocol.ERR_FRAME_TOO_SHORT = "frame_too_short"
protocol.ERR_FRAME_TOO_LARGE = "frame_too_large"
protocol.ERR_BAD_HEADER = "bad_header"
protocol.ERR_BAD_VERSION = "bad_version"
protocol.ERR_BAD_FOOTER = "bad_footer"
protocol.ERR_HIGH_BIT_DATA = "high_bit_data"
protocol.ERR_TRUNCATED_GROUP = "truncated_group"
protocol.ERR_UNUSED_FLAG_BIT = "unused_flag_bit"
protocol.ERR_DECODED_TOO_LARGE = "decoded_too_large"
protocol.ERR_TOO_SHORT = "too_short"
protocol.ERR_BAD_DATA_BYTE = "bad_data_byte"

local string_byte = string.byte
local string_char = string.char
local table_concat = table.concat

local HEADER_PREFIX = string_char(
    protocol.SYSEX_START,
    protocol.MANUFACTURER_ID,
    protocol.MAGIC_B0,
    protocol.MAGIC_B1,
    protocol.MAGIC_B2
)

local function is_valid_msg_type(msg_type)
    if type(msg_type) ~= "number" or math.type(msg_type) ~= "integer" then
        return false
    end
    return msg_type >= 0 and msg_type <= protocol.MSG_TYPE_MAX
end

local function pack_7bit_group(payload_bytes, offset_index, group_len)
    assert(group_len >= 1, "group_len must be >= 1")
    assert(group_len <= protocol.GROUP_RAW_BYTES_MAX, "group_len exceeds 7")

    local flags = 0
    local out = {}
    for index = 0, group_len - 1 do
        local raw_byte = string_byte(payload_bytes, offset_index + index)
        if (raw_byte & 0x80) ~= 0 then
            flags = flags | (1 << index)
        end
        out[index + 2] = raw_byte & 0x7F
    end
    out[1] = flags
    assert((flags & 0x80) == 0, "packed flags byte must be 7-bit")
    return string_char(table.unpack(out, 1, group_len + 1))
end

local function unpack_7bit_group(frame_bytes, offset_index, group_len)
    assert(group_len >= 1, "group_len must be >= 1")
    assert(group_len <= protocol.GROUP_RAW_BYTES_MAX, "group_len exceeds 7")

    local flags = string_byte(frame_bytes, offset_index)
    if (flags & 0x80) ~= 0 then
        return nil, protocol.ERR_HIGH_BIT_DATA
    end
    if group_len < protocol.GROUP_RAW_BYTES_MAX and (flags >> group_len) ~= 0 then
        return nil, protocol.ERR_UNUSED_FLAG_BIT
    end

    local out = {}
    for index = 0, group_len - 1 do
        local data_byte = string_byte(frame_bytes, offset_index + 1 + index)
        if (data_byte & 0x80) ~= 0 then
            return nil, protocol.ERR_HIGH_BIT_DATA
        end
        if (flags & (1 << index)) ~= 0 then
            data_byte = data_byte | 0x80
        end
        out[index + 1] = data_byte
    end
    return string_char(table.unpack(out, 1, group_len)), nil
end

local function validate_frame_envelope(frame_bytes)
    if type(frame_bytes) ~= "string" then
        return nil, protocol.ERR_BAD_TYPE
    end
    local frame_len = #frame_bytes
    if frame_len < protocol.SYSEX_BYTES_MIN then
        return nil, protocol.ERR_FRAME_TOO_SHORT
    end
    if frame_len > protocol.SYSEX_BYTES_MAX then
        return nil, protocol.ERR_FRAME_TOO_LARGE
    end
    if string.sub(frame_bytes, 1, 5) ~= HEADER_PREFIX then
        return nil, protocol.ERR_BAD_HEADER
    end
    if string_byte(frame_bytes, frame_len) ~= protocol.SYSEX_END then
        return nil, protocol.ERR_BAD_FOOTER
    end
    if string_byte(frame_bytes, 6) ~= protocol.PROTOCOL_VERSION then
        return nil, protocol.ERR_BAD_VERSION
    end
    local msg_type = string_byte(frame_bytes, 7)
    if (msg_type & 0x80) ~= 0 then
        return nil, protocol.ERR_HIGH_BIT_DATA
    end
    return msg_type, nil
end

function protocol.sysex_encode(msg_type, payload_bytes)
    if not is_valid_msg_type(msg_type) then
        return nil, protocol.ERR_BAD_MSG_TYPE
    end
    if payload_bytes == nil then
        payload_bytes = ""
    end
    if type(payload_bytes) ~= "string" then
        return nil, protocol.ERR_BAD_TYPE
    end
    local payload_len = #payload_bytes
    if payload_len > protocol.PAYLOAD_BYTES_MAX then
        return nil, protocol.ERR_PAYLOAD_TOO_LARGE
    end

    local parts = {
        HEADER_PREFIX,
        string_char(protocol.PROTOCOL_VERSION, msg_type),
    }
    local part_count = 2
    local offset_index = 1
    local remaining_bytes = payload_len

    while remaining_bytes > 0 do
        local group_len = remaining_bytes
        if group_len > protocol.GROUP_RAW_BYTES_MAX then
            group_len = protocol.GROUP_RAW_BYTES_MAX
        end
        part_count = part_count + 1
        parts[part_count] = pack_7bit_group(payload_bytes, offset_index, group_len)
        offset_index = offset_index + group_len
        remaining_bytes = remaining_bytes - group_len
    end

    part_count = part_count + 1
    parts[part_count] = string_char(protocol.SYSEX_END)
    local frame_bytes = table_concat(parts, "", 1, part_count)
    assert(#frame_bytes >= protocol.SYSEX_BYTES_MIN, "encoded frame below min")
    assert(#frame_bytes <= protocol.SYSEX_BYTES_MAX, "encoded frame exceeds max")
    return frame_bytes, nil
end

function protocol.cc_checksum(msg_type, packed_bytes)
    assert(is_valid_msg_type(msg_type), "msg_type must be a 7-bit integer")
    if packed_bytes == nil then
        packed_bytes = ""
    end
    assert(type(packed_bytes) == "string", "packed_bytes must be a string")

    local checksum = msg_type
    local packed_len = #packed_bytes
    for index = 1, packed_len do
        checksum = checksum ~ string_byte(packed_bytes, index)
    end
    return checksum & 0x7F
end

function protocol.unpack_7bit(packed_bytes)
    if type(packed_bytes) ~= "string" then
        return nil, protocol.ERR_BAD_TYPE
    end
    local packed_len = #packed_bytes
    if packed_len == 0 then
        return "", nil
    end
    if packed_len > protocol.PACKED_BYTES_MAX then
        return nil, protocol.ERR_FRAME_TOO_LARGE
    end

    local parts = {}
    local part_count = 0
    local decoded_bytes = 0
    local cursor = 1

    while cursor <= packed_len do
        local remaining_packed = packed_len - cursor + 1
        if remaining_packed < 2 then
            return nil, protocol.ERR_TRUNCATED_GROUP
        end
        local group_packed_len = remaining_packed
        if group_packed_len > protocol.GROUP_PACKED_BYTES_MAX then
            group_packed_len = protocol.GROUP_PACKED_BYTES_MAX
        end
        local group_raw_len = group_packed_len - 1
        decoded_bytes = decoded_bytes + group_raw_len
        if decoded_bytes > protocol.PAYLOAD_BYTES_MAX then
            return nil, protocol.ERR_DECODED_TOO_LARGE
        end

        local chunk, chunk_err = unpack_7bit_group(packed_bytes, cursor, group_raw_len)
        if chunk_err ~= nil then
            return nil, chunk_err
        end
        part_count = part_count + 1
        parts[part_count] = chunk
        cursor = cursor + group_packed_len
    end

    local payload_bytes = table_concat(parts, "", 1, part_count)
    assert(#payload_bytes == decoded_bytes, "decoded byte count mismatch")
    assert(#payload_bytes <= protocol.PAYLOAD_BYTES_MAX, "decoded payload exceeds max")
    return payload_bytes, nil
end

function protocol.sysex_decode(frame_bytes)
    local msg_type, err_code = validate_frame_envelope(frame_bytes)
    if err_code ~= nil then
        return nil, nil, err_code
    end

    local packed_start = protocol.HEADER_BYTES + 1
    local packed_end = #frame_bytes - protocol.FOOTER_BYTES
    local packed_bytes = string.sub(frame_bytes, packed_start, packed_end)
    local payload_bytes, unpack_err = protocol.unpack_7bit(packed_bytes)
    if unpack_err ~= nil then
        return nil, nil, unpack_err
    end
    return msg_type, payload_bytes, nil
end

return protocol
end
-- END MODULE: protocol

-- BEGIN MODULE: layouts
package.preload["layouts"] = function(...)
-- Generated by tools/gen_protocol.py from protocol/layouts.toml. Do not edit.
local layouts = {}

layouts.transport_flag = {
    PLAYING = 1,
    RECORDING = 2,
    OVERDUB = 4,
    LOOP = 8,
    METRONOME = 16,
}

layouts.track_flag = {
    MUTE = 1,
    SOLO = 2,
    ARMED = 4,
}

layouts.mpc_button = {
    PLAY = 1,
    STOP = 2,
    RECORD = 3,
    OVERDUB = 4,
    UNDO = 5,
    REDO = 6,
    LOOP = 7,
    METRONOME = 8,
    QUANTIZE = 9,
    AUTO = 10,
    TEMPO = 11,
    SCALE = 12,
    ARP = 13,
    FIXED_VEL = 14,
    SHIFT = 15,
    BROWSER = 16,
    PROGRAM_EDIT = 17,
    MAIN = 18,
    ERASE = 19,
    SCENE = 20,
    PATTERN = 21,
    INSTANCE = 22,
    MIDI = 23,
    MIXER = 24,
    SETUP = 25,
}

layouts.track_param = {
    VOLUME = 1,
    PAN = 2,
    MUTE = 3,
    SOLO = 4,
    MONITOR = 5,
    SEND_1 = 6,
    SEND_2 = 7,
    SEND_3 = 8,
    SEND_4 = 9,
    RECORD_ARM = 10,
}

layouts.track_bank_kind = {
    NORMAL = 0,
    RETURN = 1,
    OUTPUT = 2,
    SUBMIX = 3,
}

layouts.clip_tool_op = {
    DUPLICATE_CLIP = 1,
    DUPLICATE_ROW = 2,
    RENAME_CLIP = 3,
    RENAME_ROW = 4,
    LOOP_LENGTH = 5,
    CLIP_SETTINGS = 6,
    DELETE_CLIP = 7,
    DELETE_ROW = 8,
    NEW_ROW_FROM_PLAYING = 9,
    ROW_INTO_ARRANGEMENT = 10,
    ROW_COLOR = 11,
}

layouts.fx_flag = {
    USED = 1,
    ENABLED = 2,
}

layouts.knob_flag = {
    USED = 1,
    BIPOLAR = 2,
}

layouts.timeline_flag = {
    LOOP = 1,
    PUNCH = 2,
}

layouts.sequence_flag = {
    USED = 1,
    ACTIVE = 2,
}

layouts.track_monitor_mode = {
    OFF = 0,
    IN = 1,
    AUTO = 2,
    MERGE = 3,
}

layouts.strip_mode = {
    OFF = 0,
    ROLL = 1,
    FADER = 2,
    SCRUB = 3,
}

layouts.nav_button = {
    DIAL_ENTER = 1,
    CURSOR_LEFT = 2,
    CURSOR_RIGHT = 3,
    CURSOR_UP = 4,
    CURSOR_DOWN = 5,
}

layouts.HELLO = {
    id = 16,
    protocol_version_offset = 0,
    api_version_offset = 1,
    flags_offset = 2,
    header_bytes = 3,
    bytes_max = 3,
}

layouts.PING = {
    id = 17,
    header_bytes = 0,
    opaque_bytes_max = 16,
    bytes_max = 16,
}

layouts.PONG = {
    id = 18,
    header_bytes = 0,
    opaque_bytes_max = 16,
    bytes_max = 16,
}

layouts.STATE_TRACK = {
    id = 19,
    track_index_offset = 0,
    flags_offset = 1,
    volume_offset = 2,
    pan_offset = 3,
    name_len_offset = 4,
    header_bytes = 5,
    text_bytes_max = 32,
    bytes_max = 37,
}

layouts.STATE_TRANSPORT = {
    id = 20,
    flags_offset = 0,
    bpm_x100_offset = 1,
    ticks_offset = 3,
    header_bytes = 7,
    bytes_max = 7,
}

layouts.STATE_MIXER = {
    id = 21,
    first_track_offset = 0,
    track_count_offset = 1,
    header_bytes = 2,
    record_bytes = 8,
    record_count_max = 8,
    record_flags_offset = 0,
    record_volume_offset = 1,
    record_pan_offset = 2,
    record_monitor_offset = 3,
    record_send_1_offset = 4,
    record_send_2_offset = 5,
    record_send_3_offset = 6,
    record_send_4_offset = 7,
    bytes_max = 66,
}

layouts.STATE_QLINK = {
    id = 22,
    qlink_index_offset = 0,
    value_offset = 1,
    name_len_offset = 2,
    header_bytes = 3,
    text_bytes_max = 32,
    bytes_max = 35,
}

layouts.CMD_TRACK_PARAM = {
    id = 23,
    track_index_offset = 0,
    param_id_offset = 1,
    value_offset = 2,
    header_bytes = 3,
    bytes_max = 3,
}

layouts.CMD_LAUNCH_CLIP = {
    id = 24,
    track_index_offset = 0,
    clip_row_offset = 1,
    header_bytes = 2,
    bytes_max = 2,
}

layouts.CMD_PRESS_BUTTON = {
    id = 25,
    button_id_offset = 0,
    pressed_offset = 1,
    header_bytes = 2,
    bytes_max = 2,
}

layouts.CMD_ROTATE_QLINK = {
    id = 26,
    qlink_index_offset = 0,
    delta_offset = 1,
    fine_offset = 2,
    header_bytes = 3,
    bytes_max = 3,
}

layouts.SETUP_OPTION_SET = {
    id = 27,
    option_index_offset = 0,
    value_offset = 1,
    header_bytes = 2,
    bytes_max = 2,
}

layouts.SETUP_OPTIONS_SYNC = {
    id = 28,
    sync_version_offset = 0,
    option_count_offset = 1,
    header_bytes = 2,
    opaque_bytes_max = 20,
    bytes_max = 22,
}

layouts.STATE_FX_SLOT = {
    id = 32,
    slot_index_offset = 0,
    flags_offset = 1,
    preset_index_offset = 2,
    preset_count_offset = 4,
    name_len_offset = 6,
    header_bytes = 7,
    text_bytes_max = 47,
    bytes_max = 54,
}

layouts.STATE_FX_PRESETS = {
    id = 33,
    slot_index_offset = 0,
    header_bytes = 1,
    pstring_count_max = 3,
    pstring_bytes_max = 47,
    bytes_max = 145,
}

layouts.STATE_LIST = {
    id = 34,
    list_kind_offset = 0,
    list_side_offset = 1,
    tab_index_offset = 2,
    total_count_offset = 3,
    scroll_offset_offset = 5,
    row_count_offset = 7,
    header_bytes = 8,
    pstring_count_max = 7,
    pstring_bytes_max = 47,
    bytes_max = 344,
}

layouts.STATE_SOUND_KNOB = {
    id = 35,
    knob_index_offset = 0,
    flags_offset = 1,
    bar_permille_offset = 2,
    header_bytes = 4,
    pstring_count_max = 2,
    pstring_bytes_max = 47,
    bytes_max = 100,
}

layouts.STATE_TIMELINE = {
    id = 36,
    flags_offset = 0,
    song_length_bars_offset = 1,
    playhead_bar_offset = 3,
    loop_start_bar_offset = 5,
    loop_end_bar_offset = 7,
    punch_in_bar_offset = 9,
    punch_out_bar_offset = 11,
    header_bytes = 13,
    bytes_max = 13,
}

layouts.STATE_NOTE = {
    id = 37,
    pitch_offset = 0,
    position_ticks_offset = 1,
    length_ticks_offset = 5,
    velocity_offset = 9,
    note_count_offset = 10,
    header_bytes = 12,
    bytes_max = 12,
}

layouts.STATE_SEQUENCE = {
    id = 38,
    sequence_index_offset = 0,
    flags_offset = 1,
    bar_count_offset = 2,
    name_len_offset = 4,
    header_bytes = 5,
    text_bytes_max = 32,
    bytes_max = 37,
}

layouts.STATE_SONG = {
    id = 39,
    step_count_offset = 0,
    header_bytes = 1,
    record_bytes = 2,
    record_count_max = 16,
    record_sequence_index_offset = 0,
    record_repeat_count_offset = 1,
    bytes_max = 33,
}

layouts.STATE_CLIP = {
    id = 40,
    track_index_offset = 0,
    clip_row_offset = 1,
    state_char_offset = 2,
    color_r_offset = 3,
    color_g_offset = 4,
    color_b_offset = 5,
    name_len_offset = 6,
    header_bytes = 7,
    text_bytes_max = 32,
    bytes_max = 39,
}

layouts.STATE_KEY_LIGHTS = {
    id = 41,
    first_note_offset = 0,
    mode_offset = 1,
    count_offset = 2,
    header_bytes = 3,
    opaque_bytes_max = 61,
    bytes_max = 64,
}

layouts.CMD_STRIP_ACTION = {
    id = 42,
    mode_offset = 0,
    value_offset = 1,
    pressed_offset = 2,
    header_bytes = 3,
    bytes_max = 3,
}

layouts.CMD_EFFECTS_RPC = {
    id = 43,
    op_offset = 0,
    arg_a_offset = 1,
    arg_b_offset = 2,
    header_bytes = 3,
    bytes_max = 3,
}

layouts.CMD_WINDOW_ACTION = {
    id = 44,
    action_offset = 0,
    arg_a_offset = 1,
    arg_b_offset = 3,
    header_bytes = 5,
    bytes_max = 5,
}

layouts.CMD_SELECT_TRACK = {
    id = 45,
    track_index_offset = 0,
    header_bytes = 1,
    bytes_max = 1,
}

layouts.STATE_TRACK_META = {
    id = 46,
    track_index_offset = 0,
    color_r_offset = 1,
    color_g_offset = 2,
    color_b_offset = 3,
    bank_kind_offset = 4,
    bank_index_offset = 5,
    total_track_count_offset = 6,
    header_bytes = 7,
    pstring_count_max = 2,
    pstring_bytes_max = 32,
    bytes_max = 73,
}

layouts.CMD_NAV_DIAL = {
    id = 47,
    delta_offset = 0,
    header_bytes = 1,
    bytes_max = 1,
}

layouts.CMD_NAV_BUTTON = {
    id = 48,
    nav_button_id_offset = 0,
    pressed_offset = 1,
    header_bytes = 2,
    bytes_max = 2,
}

layouts.STATE_POPUP_BUTTONS = {
    id = 49,
    button_count_offset = 0,
    header_bytes = 1,
    pstring_count_max = 8,
    pstring_bytes_max = 47,
    bytes_max = 385,
}

layouts.CMD_POPUP_BUTTON = {
    id = 50,
    button_index_offset = 0,
    header_bytes = 1,
    bytes_max = 1,
}

layouts.STATE_ENGINE_MODE = {
    id = 51,
    header_bytes = 0,
    pstring_count_max = 2,
    pstring_bytes_max = 47,
    bytes_max = 96,
}

layouts.CMD_SWALLOW_KEYS = {
    id = 52,
    on_offset = 0,
    header_bytes = 1,
    bytes_max = 1,
}

layouts.STATE_SWALLOW_KEYS = {
    id = 53,
    active_offset = 0,
    header_bytes = 1,
    bytes_max = 1,
}

layouts.CMD_CLIP_TOOL = {
    id = 54,
    op_offset = 0,
    track_index_offset = 1,
    row_index_offset = 2,
    arg_a_offset = 3,
    arg_b_offset = 4,
    name_len_offset = 5,
    header_bytes = 6,
    text_bytes_max = 32,
    bytes_max = 38,
}

layouts.STATE_TIME_SIGNATURE = {
    id = 55,
    beats_per_bar_offset = 0,
    ticks_per_beat_offset = 1,
    header_bytes = 3,
    bytes_max = 3,
}

return layouts
end
-- END MODULE: layouts

-- BEGIN MODULE: transport_midi
package.preload["transport_midi"] = function(...)
-- Encapsulated MIDI SysEx transport for s61-mpc (Lua 5.4 / MPC OS 3.11).
-- Handles framing, decoding, and bounded handler dispatch with zero MPC domain logic.

local function load_protocol()
    local ok, mod = pcall(require, "protocol")
    if ok then
        return mod
    end
    return require("lua.protocol")
end

local protocol = load_protocol()

local transport = {}
transport.__index = transport

transport.HANDLERS_COUNT_MAX = 16
transport.ERR_HANDLERS_FULL = "handlers_full"
transport.ERR_BAD_CALLBACK = "bad_callback"
transport.ERR_SEND_FAILED = "send_failed"

assert(transport.HANDLERS_COUNT_MAX > 0, "HANDLERS_COUNT_MAX must be positive")

local string_char = string.char
local table_concat = table.concat

local function is_valid_u7(value)
    if type(value) ~= "number" or math.type(value) ~= "integer" then
        return false
    end
    return value >= 0 and value <= 127
end

local function dispatch_message(self, msg_type, payload_bytes)
    self.frames_recv_count = self.frames_recv_count + 1
    local count = self.handler_count
    assert(count <= transport.HANDLERS_COUNT_MAX, "handler count exceeds bound")
    for index = 1, count do
        local callback = self.handlers[index]
        if type(callback) == "function" then
            callback(msg_type, payload_bytes)
        end
    end
end

-- Creates a send_sysex_fn compatible with MPC OS 3.11 midiOut.SendMIDISysex,
-- which automatically wraps the provided body with leading 0xF0 and trailing 0xF7.
function transport.mpc_sysex_sender(midi_out, port_index)
    local out_type = type(midi_out)
    assert(out_type == "table" or out_type == "userdata", "midi_out must be a table or userdata")
    local send_type = type(midi_out.SendMIDISysex)
    assert(
        send_type == "function" or send_type == "userdata",
        "midi_out.SendMIDISysex required"
    )
    assert(type(port_index) == "number", "port_index must be a number")

    return function(frame_bytes)
        assert(type(frame_bytes) == "string", "frame_bytes must be a string")
        local frame_len = #frame_bytes
        assert(frame_len >= protocol.SYSEX_BYTES_MIN, "frame_bytes below min length")
        assert(string.byte(frame_bytes, 1) == protocol.SYSEX_START, "missing 0xF0 start")
        assert(
            string.byte(frame_bytes, frame_len) == protocol.SYSEX_END,
            "missing 0xF7 end"
        )
        local body_bytes = string.sub(frame_bytes, 2, frame_len - 1)
        midi_out.SendMIDISysex(body_bytes, port_index)
    end
end

function transport.new(send_sysex_fn)
    assert(type(send_sysex_fn) == "function", "send_sysex_fn must be a function")

    local instance = {
        send_sysex_fn = send_sysex_fn,
        handlers = {},
        handler_count = 0,
        frames_sent_count = 0,
        frames_recv_count = 0,
        decode_error_count = 0,
        cc_active = false,
        cc_msg_type = 0,
        cc_bytes = {},
        cc_len = 0,
        cc_checksum = 0,
    }
    return setmetatable(instance, transport)
end

function transport:on_message(callback)
    if type(callback) ~= "function" then
        return false, transport.ERR_BAD_CALLBACK
    end
    if self.handler_count >= transport.HANDLERS_COUNT_MAX then
        return false, transport.ERR_HANDLERS_FULL
    end
    self.handler_count = self.handler_count + 1
    self.handlers[self.handler_count] = callback
    assert(self.handler_count <= transport.HANDLERS_COUNT_MAX, "handler count overflow")
    return true, nil
end

function transport:send(msg_type, payload_bytes)
    local frame_bytes, err_code = protocol.sysex_encode(msg_type, payload_bytes)
    if err_code ~= nil then
        return false, err_code
    end
    local ok, send_err = pcall(self.send_sysex_fn, frame_bytes)
    if not ok then
        return false, transport.ERR_SEND_FAILED .. ":" .. tostring(send_err)
    end
    self.frames_sent_count = self.frames_sent_count + 1
    return true, nil
end

function transport:handle_sysex(raw_bytes)
    local msg_type, payload_bytes, err_code = protocol.sysex_decode(raw_bytes)
    if err_code ~= nil then
        self.decode_error_count = self.decode_error_count + 1
        return false, err_code
    end

    dispatch_message(self, msg_type, payload_bytes)
    return true, nil
end

function transport:handle_cc(_channel, cc, value)
    if cc == protocol.CC_FRAME_START then
        if not is_valid_u7(value) then
            self.cc_active = false
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_BAD_MSG_TYPE
        end
        self.cc_active = true
        self.cc_msg_type = value
        self.cc_len = 0
        self.cc_checksum = value
        return true, nil
    end

    if cc == protocol.CC_FRAME_DATA then
        if not self.cc_active then
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_TOO_SHORT
        end
        if not is_valid_u7(value) then
            self.cc_active = false
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_BAD_DATA_BYTE
        end
        if self.cc_len >= protocol.PACKED_BYTES_MAX then
            self.cc_active = false
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_FRAME_TOO_LARGE
        end
        local next_len = self.cc_len + 1
        self.cc_len = next_len
        self.cc_bytes[next_len] = string_char(value)
        self.cc_checksum = self.cc_checksum ~ value
        return true, nil
    end

    if cc == protocol.CC_FRAME_END then
        if not self.cc_active then
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_TOO_SHORT
        end
        self.cc_active = false
        if not is_valid_u7(value) or (self.cc_checksum & 0x7F) ~= value then
            self.decode_error_count = self.decode_error_count + 1
            return false, protocol.ERR_BAD_DATA_BYTE
        end
        local packed_bytes = ""
        if self.cc_len > 0 then
            packed_bytes = table_concat(self.cc_bytes, "", 1, self.cc_len)
        end
        local payload_bytes, err_code = protocol.unpack_7bit(packed_bytes)
        if err_code ~= nil then
            self.decode_error_count = self.decode_error_count + 1
            return false, err_code
        end
        dispatch_message(self, self.cc_msg_type, payload_bytes)
        return true, nil
    end

    return false, nil
end

return transport
end
-- END MODULE: transport_midi

-- BEGIN MODULE: mpc_adapter
package.preload["mpc_adapter"] = function(...)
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
mpc_adapter.TRACK_META_PSTRING_MAX = layouts.STATE_TRACK_META.pstring_bytes_max
mpc_adapter.CLIP_NAME_BYTES_MAX = layouts.STATE_CLIP.text_bytes_max
mpc_adapter.CLIP_COLS_MAX = 6
mpc_adapter.CLIP_ROWS_MAX = 8
mpc_adapter.KEY_LIGHTS_PADS_COUNT = 16
mpc_adapter.KEY_LIGHTS_SCALE_COUNT = 49
mpc_adapter.KEY_LIGHTS_DRUM_FIRST_NOTE = 36
mpc_adapter.KEY_LIGHTS_MODE_SCALE = 0
mpc_adapter.KEY_LIGHTS_MODE_DRUM = 1
mpc_adapter.SONG_STEPS_MAX = layouts.STATE_SONG.record_count_max
mpc_adapter.SONG_SEQUENCE_MAX = 15
mpc_adapter.SONG_REPEAT_MIN = 1
mpc_adapter.SONG_REPEAT_MAX = 99
mpc_adapter.SOUND_KNOB_COUNT = 8
mpc_adapter.SOUND_KNOB_INDEX_MAX = 7
mpc_adapter.SOUND_KNOB_BAR_MAX = 1000
mpc_adapter.SOUND_KNOB_PSTRING_MAX = layouts.STATE_SOUND_KNOB.pstring_bytes_max
mpc_adapter.EFFECTS_RPC_OP_MIN = 1
mpc_adapter.EFFECTS_RPC_OP_MAX = 19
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

-- Timeline, sequence, and sound knob flag bits.
mpc_adapter.TIMELINE_FLAG_LOOP = layouts.timeline_flag.LOOP
mpc_adapter.TIMELINE_FLAG_PUNCH = layouts.timeline_flag.PUNCH
mpc_adapter.SEQUENCE_FLAG_USED = layouts.sequence_flag.USED
mpc_adapter.SEQUENCE_FLAG_ACTIVE = layouts.sequence_flag.ACTIVE
mpc_adapter.KNOB_FLAG_USED = layouts.knob_flag.USED
mpc_adapter.KNOB_FLAG_BIPOLAR = layouts.knob_flag.BIPOLAR

-- Button IDs (MSG_CMD_PRESS_BUTTON byte 0).
mpc_adapter.BTN_PLAY = layouts.mpc_button.PLAY
mpc_adapter.BTN_STOP = layouts.mpc_button.STOP
mpc_adapter.BTN_RECORD = layouts.mpc_button.RECORD
mpc_adapter.BTN_OVERDUB = layouts.mpc_button.OVERDUB
mpc_adapter.BTN_UNDO = layouts.mpc_button.UNDO
mpc_adapter.BTN_REDO = layouts.mpc_button.REDO
mpc_adapter.BTN_LOOP = layouts.mpc_button.LOOP
mpc_adapter.BTN_METRONOME = layouts.mpc_button.METRONOME
mpc_adapter.BTN_QUANTIZE = layouts.mpc_button.QUANTIZE
mpc_adapter.BTN_AUTO = layouts.mpc_button.AUTO
mpc_adapter.BTN_TEMPO = layouts.mpc_button.TEMPO
mpc_adapter.BTN_SCALE = layouts.mpc_button.SCALE
mpc_adapter.BTN_ARP = layouts.mpc_button.ARP
mpc_adapter.BTN_FIXED_VEL = layouts.mpc_button.FIXED_VEL
mpc_adapter.BTN_SHIFT = layouts.mpc_button.SHIFT
mpc_adapter.BTN_BROWSER = layouts.mpc_button.BROWSER
mpc_adapter.BTN_PROGRAM_EDIT = layouts.mpc_button.PROGRAM_EDIT
mpc_adapter.BTN_MAIN = layouts.mpc_button.MAIN
mpc_adapter.BTN_ERASE = layouts.mpc_button.ERASE
mpc_adapter.BTN_SCENE = layouts.mpc_button.SCENE
mpc_adapter.BTN_PATTERN = layouts.mpc_button.PATTERN
mpc_adapter.BTN_INSTANCE = layouts.mpc_button.INSTANCE
mpc_adapter.BTN_MIDI = layouts.mpc_button.MIDI
mpc_adapter.BTN_MIXER = layouts.mpc_button.MIXER
mpc_adapter.BTN_SETUP = layouts.mpc_button.SETUP
mpc_adapter.BTN_PLAY_START = 26
mpc_adapter.BTN_COUNT_IN = 27
mpc_adapter.BTN_PRESET_UP = 28
mpc_adapter.BTN_PRESET_DOWN = 29
-- 30 (Key Mode Add) has no Lua handling yet.
mpc_adapter.BTN_GO_TO_START = 31
mpc_adapter.BTN_TIMING_CORRECT_TOGGLE = 32
mpc_adapter.BTN_SAMPLE_EDIT = 33
mpc_adapter.BTN_SAVE_PROJECT = 34

-- Effects / project RPC op codes (MSG_CMD_EFFECTS_RPC byte 0).
mpc_adapter.RPC_OP_EMPTY_PROJECT = 1
mpc_adapter.RPC_OP_OPEN_PROJECT = 2
mpc_adapter.RPC_OP_SELECT_ITEM = 3
mpc_adapter.RPC_OP_SAVE_VERSION = 4
mpc_adapter.RPC_OP_BROWSE_DRIVES = 5
mpc_adapter.RPC_OP_FX_BYPASS = 6
mpc_adapter.RPC_OP_FX_PRESET = 7
mpc_adapter.RPC_OP_SELECT_KEYGROUP = 8

-- RPC_OP_FX_PRESET's arg_a: which half of the helper/effects.c NOW/NEXT/KEEP round trip
-- (see the "Effects file bridge" section below) the helper is asking the script to run.
mpc_adapter.FX_PRESET_PHASE_SAVE_NOW = 0
mpc_adapter.FX_PRESET_PHASE_LOAD_NEXT = 1
mpc_adapter.FX_PRESET_PHASE_SAVE_KEEP = 2
mpc_adapter.FX_PRESET_PHASE_LOAD_KEEP = 3

-- RPC_OP_SELECT_KEYGROUP's arg_a: the keygroups-list row the cursor just moved
-- to (helper/app/app_controller.c app_controller_encoder_sound, sent on every
-- left-cursor-row change while APP_LIST_KIND_KEYGROUPS is showing). Recorded
-- as self.pad_mixer_target_keygroup below and consumed by
-- dispatch_pad_mixer_column, which steps the Pad Mixer's Effects tab toward
-- this column with real cursorLeft/cursorRight taps.

-- Sequence-tools RPC ops (MSG_CMD_EFFECTS_RPC byte 0). helper/app/app_controller.c's
-- Sequence Tools menu (docs/controls.md, "Sequence tools") sends one of these five.
mpc_adapter.RPC_OP_SEQUENCE_WINDOW = 9
mpc_adapter.RPC_OP_SEQUENCE_TEMPO = 10
mpc_adapter.RPC_OP_SEQUENCE_TRANSPOSE = 11
mpc_adapter.RPC_OP_SEQUENCE_ACTION = 12
mpc_adapter.RPC_OP_SEQUENCE_ADD_TO_SONG = 13

-- RPC_OP_SEQUENCE_WINDOW's arg_a: which of the MPC's own popups to open.
mpc_adapter.SEQUENCE_WINDOW_COPY_BARS = 0
mpc_adapter.SEQUENCE_WINDOW_TRANSPOSE_NOTES = 1
mpc_adapter.SEQUENCE_WINDOW_TIME_SIGNATURE = 2
-- "Sequence Settings": the popup with the sequence's own name field. mpc.currentSequence
-- has no name getter/setter at all (api-reference.md's coverage table lists it complete:
-- GetBPM/SetBPM/SetCurrentSequence/events, nothing else), so opening this popup for the
-- player to type in is the honest ceiling -- the same limit clip_tool_rename_row already
-- flags for rows.
mpc_adapter.SEQUENCE_WINDOW_NAME = 3

-- RPC_OP_SEQUENCE_TEMPO's arg_a: the tempo the sequence should end up playing at.
mpc_adapter.SEQUENCE_TEMPO_OWN = 0
mpc_adapter.SEQUENCE_TEMPO_GLOBAL = 1

-- RPC_OP_SEQUENCE_TRANSPOSE's arg_a: semitones + this bias, so -24..+24 fits a u8.
mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX = 24

-- RPC_OP_SEQUENCE_ACTION's arg_a: which job advance_sequence_action_job below should run.
-- Every one of these opens a real MPC popup (RequestModeChange) and presses one of its own
-- buttons by name (mpc.ui.popups.GetButtons/PushButton), never a raw screen coordinate.
mpc_adapter.SEQUENCE_ACTION_COPY_NEW = 0
mpc_adapter.SEQUENCE_ACTION_DOUBLE_LENGTH = 1
mpc_adapter.SEQUENCE_ACTION_HALF_LENGTH = 2
mpc_adapter.SEQUENCE_ACTION_INSERT_BARS = 3
mpc_adapter.SEQUENCE_ACTION_DELETE_BARS = 4
mpc_adapter.SEQUENCE_ACTION_CLEAR_NOTES = 5
mpc_adapter.SEQUENCE_ACTION_CLEAR_ALL = 6
-- Song Tools' own "Turn into one long sequence" (docs/controls.md, "Song"): reuses this same
-- job and RPC_OP_SEQUENCE_ACTION wholesale to open the real "Convert To Sequence" popup
-- (api-reference.md's "Mode and popup names") instead of a Song-specific op.
mpc_adapter.SEQUENCE_ACTION_CONVERT_SONG = 7

-- The four sequence-tools ops' own arg_b: helper/app/app_controller.c's Arrange Tools menu
-- (docs/controls.md, "Arrange", "Arrange tools") sends every one of these same ops with arg_b
-- set to this instead of Sequence Tools' 0, so the job below knows to show the MPC's Next
-- Sequence screen first and return to Arrange afterward ("The MPC shows its Next Sequence
-- screen meanwhile and comes back at the end").
mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE = 1

-- Project Tools' "Export mix" line (MSG_CMD_EFFECTS_RPC byte 0, docs/controls.md, "Projects",
-- "Project tools"): next free op after Sequence/Arrange Tools' own 9-13 above. The only one of
-- that menu's five lines needing a new wire command; opens the MPC's own Audio Mixdown Export
-- popup the exact "just open a popup" way RPC_OP_SEQUENCE_WINDOW below already does.
mpc_adapter.RPC_OP_EXPORT_MIX = 14

-- Song Tools' own ops (MSG_CMD_EFFECTS_RPC byte 0, docs/controls.md, "Song", "Song tools"):
-- next free ops after Project Tools' own 14. STEP_STAGE carries the step's own sequence index
-- (arg_a) and repeat count (arg_b) for "Copy the step"; STEP_COPY then carries where to insert
-- it (arg_a), committing the copy with the pair STEP_STAGE staged -- mpc.song.InsertStep takes
-- three arguments and the 3-byte wire payload has room for only two. STEP_REMOVE carries the
-- step to delete (arg_a); NAME and CLEAR carry nothing (mpc.song.SetName needs a string this
-- script cannot produce, and mpc.song.Clear() takes none).
mpc_adapter.RPC_OP_SONG_STEP_STAGE = 15
mpc_adapter.RPC_OP_SONG_STEP_COPY = 16
mpc_adapter.RPC_OP_SONG_STEP_REMOVE = 17
mpc_adapter.RPC_OP_SONG_NAME = 18
mpc_adapter.RPC_OP_SONG_CLEAR = 19

-- Window action codes (MSG_CMD_WINDOW_ACTION byte 0); see helper/app/app_controller.h
-- APP_WINDOW_ACTION_*.
mpc_adapter.WINDOW_ACTION_QLINK_MODE_PICKER = 1
mpc_adapter.WINDOW_ACTION_MPC_MENU = 2
mpc_adapter.WINDOW_ACTION_TRACK_LIST = 3
mpc_adapter.WINDOW_ACTION_PAD_MIXER = 4

-- Touch strip modes (MSG_CMD_STRIP_ACTION byte 0).
mpc_adapter.STRIP_MODE_OFF = layouts.strip_mode.OFF
mpc_adapter.STRIP_MODE_ROLL = layouts.strip_mode.ROLL
mpc_adapter.STRIP_MODE_FADER = layouts.strip_mode.FADER
mpc_adapter.STRIP_MODE_SCRUB = layouts.strip_mode.SCRUB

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

-- Clip Tools RPC op codes (MSG_CMD_CLIP_TOOL byte 0); see docs/controls.md, "Clips",
-- "Clip tools".
mpc_adapter.CLIP_TOOL_DUPLICATE_CLIP = layouts.clip_tool_op.DUPLICATE_CLIP
mpc_adapter.CLIP_TOOL_DUPLICATE_ROW = layouts.clip_tool_op.DUPLICATE_ROW
mpc_adapter.CLIP_TOOL_RENAME_CLIP = layouts.clip_tool_op.RENAME_CLIP
mpc_adapter.CLIP_TOOL_RENAME_ROW = layouts.clip_tool_op.RENAME_ROW
mpc_adapter.CLIP_TOOL_LOOP_LENGTH = layouts.clip_tool_op.LOOP_LENGTH
mpc_adapter.CLIP_TOOL_CLIP_SETTINGS = layouts.clip_tool_op.CLIP_SETTINGS
mpc_adapter.CLIP_TOOL_DELETE_CLIP = layouts.clip_tool_op.DELETE_CLIP
mpc_adapter.CLIP_TOOL_DELETE_ROW = layouts.clip_tool_op.DELETE_ROW
mpc_adapter.CLIP_TOOL_NEW_ROW_FROM_PLAYING = layouts.clip_tool_op.NEW_ROW_FROM_PLAYING
mpc_adapter.CLIP_TOOL_ROW_INTO_ARRANGEMENT = layouts.clip_tool_op.ROW_INTO_ARRANGEMENT
mpc_adapter.CLIP_TOOL_ROW_COLOR = layouts.clip_tool_op.ROW_COLOR

assert(mpc_adapter.TRACK_NAME_BYTES_MAX <= 64, "TRACK_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.MIXER_TRACKS_MAX == 8, "MIXER_TRACKS_MAX must be 8")
assert(mpc_adapter.QLINK_INDEX_MAX == 15, "QLINK_INDEX_MAX must match 16 Q-Links")
assert(mpc_adapter.QLINK_NAME_BYTES_MAX <= 64, "QLINK_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.SEQUENCE_NAME_BYTES_MAX <= 64, "SEQUENCE_NAME_BYTES_MAX out of bound")
assert(mpc_adapter.TRACK_META_PSTRING_MAX <= 64, "TRACK_META_PSTRING_MAX out of bound")
assert(mpc_adapter.CLIP_NAME_BYTES_MAX <= 64, "CLIP_NAME_BYTES_MAX out of bound")
assert(
    mpc_adapter.KEY_LIGHTS_SCALE_COUNT <= layouts.STATE_KEY_LIGHTS.opaque_bytes_max,
    "KEY_LIGHTS scale bytes exceed opaque_bytes_max"
)
assert(mpc_adapter.SONG_STEPS_MAX == 16, "SONG_STEPS_MAX must be 16")
assert(mpc_adapter.SOUND_KNOB_COUNT == 8, "SOUND_KNOB_COUNT must be 8")
assert(mpc_adapter.SOUND_KNOB_PSTRING_MAX <= 64, "SOUND_KNOB_PSTRING_MAX out of bound")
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

local function is_obj(v)
    local t = type(v)
    return t == "table" or t == "userdata"
end

local function is_callable(v)
    local t = type(v)
    return t == "function" or t == "userdata"
end

local function safe_field(obj, key)
    if not is_obj(obj) then
        return nil
    end
    local ok, val = pcall(function() return obj[key] end)
    if ok then
        return val
    end
    return nil
end

local function read_value(node, fallback)
    if is_obj(node) then
        local val = safe_field(node, "value")
        if val ~= nil then
            return val
        end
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
    if not is_obj(tbl) then
        return fallback, false
    end
    for index = 1, #keys do
        local field = safe_field(tbl, keys[index])
        if is_obj(field) then
            local val = safe_field(field, "value")
            if type(val) == "number" then
                return val, true
            end
        end
        if type(field) == "number" then
            return field, true
        elseif is_callable(field) then
            local ok, val = pcall(field)
            if ok and type(val) == "number" then
                return val, true
            end
        end
    end
    return fallback, false
end

local function read_bool_field(tbl, keys, fallback)
    if not is_obj(tbl) then
        return fallback, false
    end
    for index = 1, #keys do
        local field = safe_field(tbl, keys[index])
        if is_obj(field) then
            local val = safe_field(field, "value")
            if type(val) == "boolean" then
                return val, true
            end
        elseif type(field) == "boolean" then
            return field, true
        end
    end
    return fallback, false
end

local function read_string_field(tbl, keys, max_bytes)
    if not is_obj(tbl) then
        return "", false
    end
    for index = 1, #keys do
        local field = safe_field(tbl, keys[index])
        local text = nil
        if is_obj(field) then
            local val = safe_field(field, "value")
            if type(val) == "string" then
                text = val
            end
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
    if read_value(safe_field(track, "Mute"), false) then
        flags = flags | mpc_adapter.TRACK_FLAG_MUTE
    end
    if read_value(safe_field(track, "Solo"), false) then
        flags = flags | mpc_adapter.TRACK_FLAG_SOLO
    end
    if read_value(safe_field(track, "RecArm"), false) then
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
    local tracks = safe_field(mpc_api, "tracks")
    if not is_obj(tracks) then
        return nil
    end
    local normal = safe_field(tracks, "normalTracks")
    if not is_obj(normal) then
        return nil
    end
    local normal_count = read_value(safe_field(normal, "Count"), 0)
    if track_index >= 0 and track_index < normal_count then
        return safe_field(normal, track_index)
    end
    local masters = safe_field(tracks, "masterTracks")
    if is_obj(masters) then
        local master_count = read_value(safe_field(masters, "Count"), 0)
        local master_index = track_index - normal_count
        if master_index >= 0 and master_index < master_count then
            return safe_field(masters, master_index)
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
    [mpc_adapter.BTN_TEMPO] = "tapTempo",
    [mpc_adapter.BTN_SCALE] = "padPerform",
    [mpc_adapter.BTN_SHIFT] = "shift",
    [mpc_adapter.BTN_BROWSER] = "browser",
    [mpc_adapter.BTN_PROGRAM_EDIT] = "programEdit",
    [mpc_adapter.BTN_MAIN] = "main",
    [mpc_adapter.BTN_ERASE] = "erase",
    [mpc_adapter.BTN_PLAY_START] = "playStart",
}

local MODE_TOGGLE_BUTTONS = {
    [mpc_adapter.BTN_SCENE] = "Clip Matrix",
    [mpc_adapter.BTN_PATTERN] = "Grid View",
    [mpc_adapter.BTN_MIXER] = "Track Mixer",
    [mpc_adapter.BTN_INSTANCE] = "Next Sequence",
    [mpc_adapter.BTN_MIDI] = "Sampler",
}

-- Real MPC mode/popup name for each MSG_CMD_WINDOW_ACTION code (see
-- mpc_adapter.WINDOW_ACTION_* above for what each S61 gesture requests).
-- WINDOW_ACTION_MPC_MENU (2) is not here: "MPC Menu" has no engineMode mode or popup name, so
-- dispatch_window_action presses the real controlSurface "menu" button for it instead.
local WINDOW_ACTION_MODES = {
    [mpc_adapter.WINDOW_ACTION_QLINK_MODE_PICKER] = "Q-Links",
    [mpc_adapter.WINDOW_ACTION_TRACK_LIST] = "Track Select",
    [mpc_adapter.WINDOW_ACTION_PAD_MIXER] = "Pad Mixer",
    [5] = "Looper",
    [6] = "Track Mixer",
    [7] = "Main Mode",
    [8] = "Grid View",
    [9] = "Next Sequence",
    [10] = "Song",
}

local function press_button_obj(btn, is_pressed)
    if not is_obj(btn) then
        return false
    end
    local hold_fn = safe_field(btn, "Hold")
    local rel_fn = safe_field(btn, "Release")
    local press_fn = safe_field(btn, "Press")
    if is_pressed and is_callable(hold_fn) then
        pcall(hold_fn)
        return true
    elseif not is_pressed and is_callable(rel_fn) then
        pcall(rel_fn)
        return true
    elseif is_pressed and is_callable(press_fn) then
        pcall(press_fn)
        return true
    end
    return false
end

local function press_surface_button(surface, name, is_pressed)
    if not is_obj(surface) then
        return false
    end
    return press_button_obj(safe_field(surface, name), is_pressed)
end

local function dispatch_count_in(mpc_api, surface, is_pressed)
    if not is_pressed then
        return true
    end
    local seq = safe_field(mpc_api, "sequencer")
    local get_ci = safe_field(seq, "GetCountInEnable")
    local set_ci = safe_field(seq, "SetCountInEnable")
    if is_callable(get_ci) and is_callable(set_ci) then
        local ok, cur = pcall(get_ci)
        if ok then
            pcall(set_ci, not cur)
            return true
        end
    end
    local shift_btn = safe_field(surface, "shift")
    local metro_btn = safe_field(surface, "metronome")
    local sh_h = safe_field(shift_btn, "Hold")
    local sh_r = safe_field(shift_btn, "Release")
    local mt_h = safe_field(metro_btn, "Hold")
    local mt_r = safe_field(metro_btn, "Release")
    if is_callable(sh_h) and is_callable(sh_r)
        and is_callable(mt_h) and is_callable(mt_r)
    then
        pcall(sh_h)
        pcall(mt_h)
        pcall(mt_r)
        pcall(sh_r)
        return true
    end
    return false
end

local function press_surface_redo(surface, is_pressed)
    if not is_obj(surface) then
        return false
    end
    local shift_btn = safe_field(surface, "shift")
    local undo_btn = safe_field(surface, "undo")
    local sh_h = safe_field(shift_btn, "Hold")
    local sh_r = safe_field(shift_btn, "Release")
    local un_h = safe_field(undo_btn, "Hold")
    local un_r = safe_field(undo_btn, "Release")
    if is_callable(sh_h) and is_callable(sh_r) and is_callable(un_h) and is_callable(un_r) then
        if is_pressed then
            sh_h()
            un_h()
            un_r()
            sh_r()
        end
        return true
    end
    return false
end

-- Touch-strip pickup (STRIP_MODE_FADER) targets the knob last touched on the
-- current track/page. Call this whenever the active track or page changes, so
-- a stale target is never moved and the next strip touch re-arms pickup.
local function reset_strip_pickup(self)
    self.last_touched_param = nil
    local fader = self.strip_fader
    fader.armed = false
    fader.picked_up = false
    fader.target_u7 = nil
    fader.last_raw = nil
end

local function toggle_engine_mode(mpc_api, target_mode)
    local engine_mode = safe_field(mpc_api, "engineMode")
    if not is_obj(engine_mode) then
        return false
    end
    local cur = read_value(safe_field(engine_mode, "CurrentMode"), "")
    local next_mode = (cur == target_mode) and "Main Mode" or target_mode
    local req_fn = safe_field(engine_mode, "RequestModeChange")
    if is_callable(req_fn) then
        pcall(req_fn, next_mode)
        return true
    end
    return false
end

local function dispatch_auto_button(self, raw_state)
    local project = safe_field(self.mpc, "project")
    local filter = safe_field(project, "GlobalAutomationFilterType")
    if not is_obj(filter) then
        return false
    end
    if self.shift_held or raw_state == 2 then
        filter.value = "Off"
        return true
    end
    local cur = read_value(filter, "Read")
    filter.value = (cur == "Write") and "Read" or "Write"
    return true
end

local function dispatch_arp_button(self)
    local seq = safe_field(self.mpc, "sequencer")
    local arp = safe_field(seq, "arpeggiator")
    local set_en = safe_field(arp, "SetEnabled")
    if not is_callable(set_en) then
        return false
    end
    local cur_en, has_en = read_bool_field(arp, { "Enabled", "enabled" }, self.arp_enabled)
    local get_en = safe_field(arp, "GetEnabled")
    if not has_en and is_callable(get_en) then
        local ok, val = pcall(get_en)
        if ok and type(val) == "boolean" then
            cur_en = val
        end
    end
    local next_en = not cur_en
    pcall(set_en, next_en)
    self.arp_enabled = next_en
    return true
end

local function dispatch_preset_button(mpc_api, button_id)
    local tracks = safe_field(mpc_api, "tracks")
    local cur = safe_field(tracks, "currentTrack")
    local fn_name = (button_id == mpc_adapter.BTN_PRESET_UP)
        and "NextPluginPreset" or "PrevPluginPreset"
    local fn = safe_field(cur, fn_name)
    if is_callable(fn) then
        pcall(fn)
        return true
    end
    return false
end

local function dispatch_special_button(self, button_id, raw_state, surface)
    local is_pressed = raw_state ~= 0
    if button_id == mpc_adapter.BTN_FIXED_VEL then
        if not is_pressed then
            return true, true
        end
        local press_fn = safe_field(safe_field(surface, "fullLevel"), "Press")
        if is_callable(press_fn) then
            pcall(press_fn)
            return true, true
        end
        return true, false
    elseif button_id == mpc_adapter.BTN_QUANTIZE then
        if is_pressed then
            return true, true
        end
        local press_fn = safe_field(safe_field(surface, "tc"), "Press")
        if is_callable(press_fn) then
            pcall(press_fn)
            return true, true
        end
        return true, false
    elseif button_id == mpc_adapter.BTN_AUTO then
        return true, (not is_pressed) or dispatch_auto_button(self, raw_state)
    elseif button_id == mpc_adapter.BTN_ARP then
        return true, (not is_pressed) or dispatch_arp_button(self)
    elseif button_id == mpc_adapter.BTN_SETUP then
        return true, true
    elseif button_id == mpc_adapter.BTN_PRESET_UP
        or button_id == mpc_adapter.BTN_PRESET_DOWN
    then
        return true, (not is_pressed) or dispatch_preset_button(self.mpc, button_id)
    end
    local target_mode = MODE_TOGGLE_BUTTONS[button_id]
    if target_mode ~= nil then
        if not is_pressed then
            return true, true
        end
        local mode_ok = toggle_engine_mode(self.mpc, target_mode)
        if mode_ok then
            reset_strip_pickup(self)
        end
        return true, mode_ok
    end
    return false, false
end

-- Virtual (no real MPC key) Shift-chord buttons; see mpc_adapter.BTN_GO_TO_START and
-- neighbours above, and docs/controls.md, "Buttons", for the S61 gesture each one is.
local function dispatch_virtual_button(mpc_api, seq, button_id)
    if button_id == mpc_adapter.BTN_GO_TO_START and is_callable(safe_field(seq, "JumpToPulse")) then
        seq.JumpToPulse(0)
        return true
    elseif button_id == mpc_adapter.BTN_TIMING_CORRECT_TOGGLE
        and is_obj(safe_field(safe_field(seq, "quantiser"), "Enabled"))
    then
        seq.quantiser.Enabled.value = not read_value(seq.quantiser.Enabled, false)
        return true
    elseif button_id == mpc_adapter.BTN_SAMPLE_EDIT
        and is_callable(safe_field(safe_field(mpc_api, "engineMode"), "RequestModeChange"))
    then
        mpc_api.engineMode.RequestModeChange("Sample Edit")
        return true
    elseif button_id == mpc_adapter.BTN_SAVE_PROJECT
        and is_callable(safe_field(safe_field(mpc_api, "project"), "Save"))
    then
        mpc_api.project.Save()
        return true
    end
    return false
end

local function dispatch_transport_button(mpc_api, seq, cmd, button_id)
    if button_id == mpc_adapter.BTN_PLAY and is_callable(safe_field(seq, "Play")) then
        seq.Play()
        return true
    elseif button_id == mpc_adapter.BTN_PLAY_START
        and is_callable(safe_field(seq, "PlayStart"))
    then
        pcall(seq.PlayStart)
        return true
    elseif button_id == mpc_adapter.BTN_STOP and is_callable(safe_field(seq, "Stop")) then
        seq.Stop()
        return true
    elseif button_id == mpc_adapter.BTN_RECORD and is_callable(safe_field(seq, "Record")) then
        seq.Record()
        return true
    elseif button_id == mpc_adapter.BTN_OVERDUB and is_callable(safe_field(seq, "Overdub")) then
        seq.Overdub()
        return true
    elseif button_id == mpc_adapter.BTN_UNDO and is_callable(safe_field(cmd, "Undo")) then
        cmd.Undo()
        return true
    elseif button_id == mpc_adapter.BTN_REDO and is_callable(safe_field(cmd, "Redo")) then
        cmd.Redo()
        return true
    elseif button_id == mpc_adapter.BTN_LOOP and is_obj(safe_field(seq, "Loop")) then
        seq.Loop.value = not read_value(seq.Loop, false)
        return true
    elseif button_id == mpc_adapter.BTN_METRONOME
        and is_obj(safe_field(seq, "MetronomeEnabled"))
    then
        seq.MetronomeEnabled.value = not read_value(seq.MetronomeEnabled, false)
        return true
    end
    return dispatch_virtual_button(mpc_api, seq, button_id)
end

local function dispatch_press_button(self, payload_bytes)
    if #payload_bytes < 2 then
        return false
    end
    local mpc_api = self.mpc
    local button_id = string_byte(payload_bytes, 1)
    local raw_state = string_byte(payload_bytes, 2)
    local is_pressed = raw_state ~= 0
    local surface = safe_field(mpc_api, "controlSurface")

    if button_id == mpc_adapter.BTN_SHIFT then
        self.shift_held = is_pressed
    end
    local handled, ok = dispatch_special_button(self, button_id, raw_state, surface)
    if handled then
        return ok
    end
    local surface_name = SURFACE_BUTTON_MAP[button_id]
    if surface_name ~= nil and press_surface_button(surface, surface_name, is_pressed) then
        return true
    end
    if button_id == mpc_adapter.BTN_REDO and press_surface_redo(surface, is_pressed) then
        return true
    end
    if button_id == mpc_adapter.BTN_COUNT_IN then
        return dispatch_count_in(mpc_api, surface, is_pressed)
    end
    if not is_pressed then
        return true
    end

    local seq = safe_field(mpc_api, "sequencer")
    local cmd = safe_field(mpc_api, "commandManager")
    return dispatch_transport_button(mpc_api, seq, cmd, button_id)
end

local function dispatch_launch_clip(mpc_api, clip_aperture, payload_bytes)
    if #payload_bytes < 2 then
        return false
    end
    local track_index = string_byte(payload_bytes, 1)
    local clip_row = string_byte(payload_bytes, 2)
    local matrix = safe_field(mpc_api, "clipMatrix")

    if clip_row == 0 and is_callable(safe_field(matrix, "TriggerArrangeTrack")) then
        matrix.TriggerArrangeTrack(track_index)
        return true
    end
    if is_callable(safe_field(clip_aperture, "TriggerClip")) then
        clip_aperture.TriggerClip(track_index, clip_row)
        return true
    end
    if is_callable(safe_field(matrix, "TriggerClip")) then
        matrix.TriggerClip(track_index, clip_row)
        return true
    end
    return false
end

local function dispatch_track_send(track, send_index, value_u8)
    local normalized = clamp_int(value_u8, 0, 127) / 127.0
    local sends = safe_field(track, "Sends")
    local send_node = safe_field(sends, send_index)
    if is_obj(send_node) then
        send_node.value = normalized
        return true
    end
    local send_field = safe_field(track, "Send" .. send_index)
    if is_obj(send_field) then
        send_field.value = normalized
        return true
    end
    return false
end

local MASTER_TRACK_TYPES = {
    ["Master"] = true,
    ["Output"] = true,
    ["Return"] = true,
    ["Submix"] = true,
}

-- MSG_STATE_TRACK_META bank_kind classification. The SDK's real Type enum (see
-- api-reference.md, "normalTracks / masterTracks") is only ever "Drum", "Keygroup",
-- "Clip", "Plugin", "MIDI", "CV", "Audio", "Send", "Submix", "Output", or "Input" --
-- "Return" and "Master" (above) are not real Type values; MPC's own UI just calls
-- "Send" tracks "Returns" (docs/controls.md, "Mixer"). A Type absent from this table
-- (all normal-track types, plus any unrecognised master type) is bank_kind NORMAL.
local TRACK_BANK_KIND_BY_TYPE = {
    ["Send"] = layouts.track_bank_kind.RETURN,
    ["Output"] = layouts.track_bank_kind.OUTPUT,
    ["Submix"] = layouts.track_bank_kind.SUBMIX,
}

local function dispatch_track_monitor(mpc_api, track_index, track, value_u8)
    local tracks = safe_field(mpc_api, "tracks")
    local normal = safe_field(tracks, "normalTracks")
    local normal_count = read_value(safe_field(normal, "Count"), 0)
    if track_index >= normal_count then
        return false
    end
    local ttype = read_string_field(track, { "Type" }, 32)
    if ttype == "Audio" or MASTER_TRACK_TYPES[ttype] then
        return false
    end
    local mode = clamp_int(value_u8, 0, 3)
    local set_mon = safe_field(tracks, "SetTrackMonitorState")
    local tname, has_name = read_string_field(track, { "Name" }, 128)
    if is_callable(set_mon) and has_name and #tname > 0 then
        pcall(set_mon, tname, mode)
        return true
    end
    return false
end

-- Read-only counterpart of dispatch_track_monitor above, for MSG_STATE_MIXER's
-- monitor field: same real mpc.tracks.GetTrackMonitorState(trackName) API as the
-- SetTrackMonitorState it already writes through. Falls back to OFF (0) rather
-- than guessing when the track has no name or the mock/firmware lacks the getter.
local function read_track_monitor_u8(mpc_api, track)
    local tracks = safe_field(mpc_api, "tracks")
    local get_mon = safe_field(tracks, "GetTrackMonitorState")
    if not is_callable(get_mon) then
        return 0
    end
    local tname, has_name = read_string_field(track, { "Name" }, 128)
    if not has_name or #tname == 0 then
        return 0
    end
    local ok, val = pcall(get_mon, tname)
    if ok and type(val) == "number" then
        return clamp_int(val, 0, 3)
    end
    return 0
end

-- Shared by dispatch_track_param (the knob that touched it) and the touch-strip
-- fader pickup (the knob last touched, per docs/controls.md "Touch strip").
local function write_track_param(mpc_api, track, track_index, param_id, value_u8)
    if param_id == mpc_adapter.PARAM_VOLUME and is_obj(safe_field(track, "Volume")) then
        track.Volume.value = clamp_int(value_u8, 0, 127) / 127.0
        return true
    elseif param_id == mpc_adapter.PARAM_PAN and is_obj(safe_field(track, "Pan")) then
        track.Pan.value = clamp_int(value_u8, 0, 127) / 127.0
        return true
    elseif param_id == mpc_adapter.PARAM_MUTE and is_obj(safe_field(track, "Mute")) then
        track.Mute.value = (value_u8 ~= 0)
        return true
    elseif param_id == mpc_adapter.PARAM_SOLO and is_obj(safe_field(track, "Solo")) then
        track.Solo.value = (value_u8 ~= 0)
        return true
    elseif param_id == mpc_adapter.PARAM_MONITOR then
        return dispatch_track_monitor(mpc_api, track_index, track, value_u8)
    elseif param_id >= mpc_adapter.PARAM_SEND_1 and param_id <= mpc_adapter.PARAM_SEND_4 then
        local send_index = param_id - mpc_adapter.PARAM_SEND_1 + 1
        return dispatch_track_send(track, send_index, value_u8)
    end
    return false
end

-- Shared by read_track_param_u7 (touch-strip pickup) and build_mixer_payload
-- (MSG_STATE_MIXER send_1..4 fields): track.Sends[n] first, track["Send"..n]
-- fallback, matching dispatch_track_send's write-side order. nil means unreadable.
local function read_track_send_u7(track, send_index)
    local sends = safe_field(track, "Sends")
    local v = read_value(safe_field(sends, send_index), nil)
    if v == nil then
        v = read_value(safe_field(track, "Send" .. send_index), nil)
    end
    if type(v) == "number" then
        return norm_float_to_u7(v, 0)
    end
    return nil
end

-- Current value of a track param as a 0..127 fader position, for touch-strip
-- pickup. nil means "no readable target", so the caller must write straight
-- through instead of waiting for a crossing (PARAM_MONITOR has no such read).
local function read_track_param_u7(track, param_id)
    if param_id == mpc_adapter.PARAM_VOLUME then
        local v = read_value(safe_field(track, "Volume"), nil)
        if type(v) == "number" then
            return norm_float_to_u7(v, 0)
        end
    elseif param_id == mpc_adapter.PARAM_PAN then
        local v = read_value(safe_field(track, "Pan"), nil)
        if type(v) == "number" then
            return norm_float_to_u7(v, 0)
        end
    elseif param_id == mpc_adapter.PARAM_MUTE then
        local v = read_value(safe_field(track, "Mute"), nil)
        if type(v) == "boolean" then
            return v and 127 or 0
        end
    elseif param_id == mpc_adapter.PARAM_SOLO then
        local v = read_value(safe_field(track, "Solo"), nil)
        if type(v) == "boolean" then
            return v and 127 or 0
        end
    elseif param_id >= mpc_adapter.PARAM_SEND_1 and param_id <= mpc_adapter.PARAM_SEND_4 then
        return read_track_send_u7(track, param_id - mpc_adapter.PARAM_SEND_1 + 1)
    end
    return nil
end

local function dispatch_track_param(self, payload_bytes)
    if #payload_bytes < layouts.CMD_TRACK_PARAM.header_bytes then
        return false
    end
    local mpc_api = self.mpc
    local track_index = string_byte(payload_bytes, 1)
    local param_id = string_byte(payload_bytes, 2)
    local value_u8 = string_byte(payload_bytes, 3)

    local track = resolve_track(mpc_api, track_index)
    if not is_obj(track) then
        return false
    end

    local applied = write_track_param(mpc_api, track, track_index, param_id, value_u8)
    if applied then
        self.last_touched_param = { track_index = track_index, param_id = param_id }
    end
    return applied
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

    local surface = safe_field(mpc_api, "controlSurface")
    local qlinks = safe_field(surface, "qlinks")
    local qlink = safe_field(qlinks, qlink_index)
    local twist_fn = safe_field(qlink, "Twist")
    if not is_callable(twist_fn) then
        return false
    end
    twist_fn(delta_clicks, fine_mode)
    return true
end

local NAV_BUTTON_SURFACE_MAP = {
    [layouts.nav_button.CURSOR_LEFT] = "cursorLeft",
    [layouts.nav_button.CURSOR_RIGHT] = "cursorRight",
    [layouts.nav_button.CURSOR_UP] = "cursorUp",
    [layouts.nav_button.CURSOR_DOWN] = "cursorDown",
}

local function dispatch_nav_dial(mpc_api, payload_bytes)
    if #payload_bytes < layouts.CMD_NAV_DIAL.header_bytes then
        return false
    end
    local delta = decode_i8(string_byte(payload_bytes, 1))
    local surface = safe_field(mpc_api, "controlSurface")
    local dial = safe_field(surface, "dataDial")
    local twist_fn = safe_field(dial, "Twist")
    if not is_callable(twist_fn) then
        return false
    end
    pcall(twist_fn, delta)
    return true
end

local function dispatch_nav_button(mpc_api, payload_bytes)
    if #payload_bytes < layouts.CMD_NAV_BUTTON.header_bytes then
        return false
    end
    local nav_button_id = string_byte(payload_bytes, 1)
    local pressed = string_byte(payload_bytes, 2) ~= 0
    local surface = safe_field(mpc_api, "controlSurface")
    if nav_button_id == layouts.nav_button.DIAL_ENTER then
        return press_button_obj(safe_field(surface, "dataDial"), pressed)
    end
    local name = NAV_BUTTON_SURFACE_MAP[nav_button_id]
    if name == nil then
        return false
    end
    return press_surface_button(surface, name, pressed)
end

local function decode_rgb24(color_val)
    local rgb = clamp_int(color_val, 0, 0xFFFFFF)
    return (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF
end

local function count_available_tracks(tracks)
    local total = 0
    local normal = safe_field(tracks, "normalTracks")
    if is_obj(normal) then
        total = total + clamp_int(read_value(safe_field(normal, "Count"), 0), 0, 255)
    end
    local masters = safe_field(tracks, "masterTracks")
    if is_obj(masters) then
        total = total + clamp_int(read_value(safe_field(masters, "Count"), 0), 0, 255)
    end
    return total
end

local function dispatch_select_track(self, payload_bytes)
    if #payload_bytes < layouts.CMD_SELECT_TRACK.header_bytes then
        return false
    end
    local tracks = safe_field(self.mpc, "tracks")
    local cur = safe_field(tracks, "currentTrack")
    local idx_node = safe_field(cur, "Index")
    if not is_obj(idx_node) then
        return false
    end
    local total_tracks = count_available_tracks(tracks)
    if total_tracks <= 0 then
        return false
    end
    local req_index = string_byte(payload_bytes, 1)
    idx_node.value = clamp_int(req_index, 0, total_tracks - 1)
    reset_strip_pickup(self)
    return true
end

local function dispatch_strip_roll(self, value_u8, pressed)
    local seq = safe_field(self.mpc, "sequencer")
    if not is_obj(seq) then
        return false
    end
    local handled = false
    local arp = safe_field(seq, "arpeggiator")
    local set_en = safe_field(arp, "SetEnabled")
    if is_callable(set_en) then
        set_en(pressed)
        self.strip_roll_active = pressed
        handled = true
    end
    local quant = safe_field(seq, "quantiser")
    local set_div = safe_field(quant, "SetTimeDivision")
    if is_callable(set_div) then
        local div_idx = clamp_int(math.floor(clamp_int(value_u8, 0, 127) * 7 / 127 + 0.5), 0, 7)
        set_div(div_idx)
        handled = true
    end
    return handled
end

-- Touch-strip fader: docs/controls.md says "it is a fader for the knob you
-- touched last. It starts from the knob's value, so nothing jumps." Pick up
-- the last-touched (track, param) from dispatch_track_param, falling back to
-- the current track's Volume if nothing has been touched yet, and only start
-- moving the parameter once the strip crosses its current value.
local function dispatch_strip_fader(self, value_u8)
    local mpc_api = self.mpc
    local touched = self.last_touched_param
    local track_index, param_id
    if touched ~= nil then
        track_index, param_id = touched.track_index, touched.param_id
    else
        local tracks = safe_field(mpc_api, "tracks")
        local cur = safe_field(tracks, "currentTrack")
        track_index = clamp_int(read_value(safe_field(cur, "Index"), 0), 0, 255)
        param_id = mpc_adapter.PARAM_VOLUME
    end

    local track = resolve_track(mpc_api, track_index)
    if not is_obj(track) then
        return false
    end

    local raw = clamp_int(value_u8, 0, 127)
    local fader = self.strip_fader
    if not fader.armed then
        fader.armed = true
        fader.target_u7 = read_track_param_u7(track, param_id)
        fader.picked_up = fader.target_u7 == nil
        fader.last_raw = raw
    end

    if not fader.picked_up then
        local target = fader.target_u7
        local prev = fader.last_raw
        local crossed = raw == target
            or (prev ~= nil and (
                (prev < target and raw >= target) or (prev > target and raw <= target)
            ))
        fader.last_raw = raw
        if not crossed then
            return true
        end
        fader.picked_up = true
    end

    return write_track_param(mpc_api, track, track_index, param_id, raw)
end

local function dispatch_strip_scrub(mpc_api, value_u8)
    local seq = safe_field(mpc_api, "sequencer")
    local jump_fn = safe_field(seq, "JumpToPulse")
    if not is_callable(jump_fn) then
        return false
    end
    local total_pulses = 0
    local end_fn = safe_field(seq, "GetEndOrLoop")
    if is_callable(end_fn) then
        local ok_len, end_val = pcall(end_fn)
        if ok_len and type(end_val) == "number" and end_val > 0 then
            total_pulses = end_val
        end
    end
    local target_pulse = math.floor((clamp_int(value_u8, 0, 127) / 127.0) * total_pulses + 0.5)
    jump_fn(target_pulse)
    return true
end

local function dispatch_strip_action(self, payload_bytes)
    if #payload_bytes < layouts.CMD_STRIP_ACTION.header_bytes then
        return false
    end
    local mode = string_byte(payload_bytes, 1)
    local value_u8 = string_byte(payload_bytes, 2)
    local pressed = string_byte(payload_bytes, 3) ~= 0

    if mode == mpc_adapter.STRIP_MODE_ROLL then
        return dispatch_strip_roll(self, value_u8, pressed)
    elseif mode == mpc_adapter.STRIP_MODE_FADER then
        return dispatch_strip_fader(self, value_u8)
    elseif mode == mpc_adapter.STRIP_MODE_SCRUB then
        return dispatch_strip_scrub(self.mpc, value_u8)
    elseif mode == mpc_adapter.STRIP_MODE_OFF then
        if self.strip_roll_active then
            local seq = safe_field(self.mpc, "sequencer")
            local arp = safe_field(seq, "arpeggiator")
            local set_en = safe_field(arp, "SetEnabled")
            if is_callable(set_en) then
                set_en(false)
            end
            self.strip_roll_active = false
        end
        -- End of touch: the next touch is a fresh pickup session.
        local fader = self.strip_fader
        fader.armed = false
        fader.picked_up = false
        fader.target_u7 = nil
        fader.last_raw = nil
        return true
    end
    return false
end

local function finish_project_open(mpc_api)
    local engine_mode = safe_field(mpc_api, "engineMode")
    if not is_obj(engine_mode) then
        return
    end
    local popup = read_value(safe_field(engine_mode, "CurrentPopup"), "No Popup")
    if popup ~= "No Popup" and popup ~= "New Project" and popup ~= "Progress" then
        return
    end
    local mode = read_value(safe_field(engine_mode, "CurrentMode"), "")
    if mode ~= "Startup Wizard" and mode ~= "New Project" then
        return
    end
    if popup == "New Project" then
        local ui = safe_field(mpc_api, "ui")
        local popups = safe_field(ui, "popups")
        local close_fn = safe_field(popups, "CloseCurrentPopup")
        if is_callable(close_fn) then
            pcall(close_fn)
        end
    end
    local req_fn = safe_field(engine_mode, "RequestModeChange")
    if is_callable(req_fn) then
        pcall(req_fn, "Main Mode")
    end
end

-- Every /tmp/s61fx/*.lua file this adapter reads (path.lua, sample.lua,
-- folder.lua, scale.lua, projects.lua, ...) is written by the native helper,
-- but /tmp/s61fx itself is a world-writable directory: any local process can
-- plant a file there ahead of the helper. `dofile` would run a planted file
-- with this script's own full privileges (globals, mpc.*, io, os, ...), so
-- every call site below goes through this loader instead, which compiles the
-- file with an empty environment (loadfile's own third argument, not a
-- forbidden io.* call): it can still `return` plain data (every format here
-- is a literal table/values, never a function call), but it can touch
-- nothing else. Same (ok, ...) shape as `pcall(dofile, path)`, so it is a
-- drop-in replacement at each call site.
--
-- A `for`/`while` loop that doubles a string each turn still defeats both
-- checks below (each turn is a handful of steps, under any interval that
-- would not also slow a real file's few hundred steps). Closing that for
-- good means never executing the file's content as code at all: reading it
-- with mpc.filesystem.Read (real, already in this repo's own schema
-- allowlist in tools/test_lua_protocol.py, just unused) and parsing the
-- literal-only grammar by hand. Deliberately not done: this deploys to the
-- owner's own MPC Live III, official firmware, no network access, and no
-- other local account ever runs code here, so there is no process able to
-- plant a file in EFFECTS_FOLDER in the first place (see
-- effects_folder_ready in helper/effects.c) -- every bypass below this
-- point, this one included, needs that precondition first.
-- Generous for a plain data file (the biggest, a 64-entry folder listing,
-- takes a few hundred instructions); aborts a planted infinite loop instead
-- of hanging the MPC engine's own thread, since the chunk runs synchronously
-- from HandleTimer. Runs on its own coroutine with the hook installed only
-- there, never on the main thread, so nothing can leave it armed past this
-- call even if some step between install and clear were skipped.
local SANDBOXED_DOFILE_STEP_LIMIT = 200000

-- A loop such as `for i = 1, 40 do s = s .. s end` costs only a handful of
-- steps per turn yet doubles a string each time, so a step count checked
-- only occasionally would already see a multi-gigabyte string by its first
-- look. Checking every single step catches the size right as it crosses
-- the limit below, not some number of doublings later.
local SANDBOXED_DOFILE_HOOK_INTERVAL = 1
local SANDBOXED_DOFILE_MEMORY_GROWTH_KB_MAX = 4096

-- A fresh closure per call (steps and baseline_kb are call-local) so two
-- calls, even nested ones, never share a counter.
local function sandboxed_dofile_hook_factory(baseline_kb)
    local steps = 0
    return function()
        steps = steps + SANDBOXED_DOFILE_HOOK_INTERVAL
        if steps >= SANDBOXED_DOFILE_STEP_LIMIT
            or collectgarbage("count") - baseline_kb > SANDBOXED_DOFILE_MEMORY_GROWTH_KB_MAX then
            error("sandboxed_dofile: resource limit exceeded", 0)
        end
    end
end

-- A string method call such as ("x"):rep(2^31) is one bytecode step no
-- matter how much C-level work rep() then does, so neither check above can
-- bound it: the step ceiling never sees the step coming, and the memory
-- check only runs between steps, after rep() has already finished growing
-- the string. Clearing the shared string metatable's __index for the call
-- turns every such method into "attempt to call a nil value" instead; no
-- legitimate file here calls one, every format is a plain literal table or
-- value.
-- The setup below (coroutine.create, sethook, ...) cannot itself fail for
-- the well-typed arguments this always passes, but it runs inside its own
-- pcall anyway so the metatable restore after it is unconditional, not
-- dependent on every one of those calls staying error-free. coroutine.resume
-- never raises on its own -- a chunk's own error already comes back as
-- `results[1] == false`, not a thrown error -- so only a true setup failure
-- takes this path.
local function sandboxed_dofile_run(chunk)
    local co = coroutine.create(chunk)
    local baseline_kb = collectgarbage("count")
    local hook = sandboxed_dofile_hook_factory(baseline_kb)
    debug.sethook(co, hook, "", SANDBOXED_DOFILE_HOOK_INTERVAL)
    return table.pack(coroutine.resume(co))
end

local function sandboxed_dofile(path)
    local chunk, err = loadfile(path, "t", {})
    if not chunk then
        return false, err
    end
    local string_mt = debug.getmetatable("")
    local old_index = string_mt and string_mt.__index
    if string_mt then
        string_mt.__index = nil
    end
    local setup_ok, results = pcall(sandboxed_dofile_run, chunk)
    if string_mt then
        string_mt.__index = old_index
    end
    if not setup_ok then
        return false, results
    end
    return table.unpack(results, 1, results.n)
end

-- "Look on the drives" (docs/controls.md, "Projects") past the power-on
-- project list: folder.lua (helper/instruments.c FOLDER_FILE, tell_folder),
-- addressed by the same 1-based row order the S61 showed it in. A
-- project-file row is a 4-element entry (name, path, when, number); a
-- sub-folder row is 3-element and has no path to open.
local function resolve_folder_path(index)
    local ok, folder = sandboxed_dofile("/tmp/s61fx/folder.lua")
    if not ok or type(folder) ~= "table" or index < 1 or index > #folder then
        return nil
    end
    local entry = folder[index]
    if type(entry) == "table" and #entry >= 4 and type(entry[2]) == "string" and #entry[2] > 0 then
        return entry[2]
    end
    return nil
end

local function resolve_project_path(project_index)
    if type(project_index) ~= "number" or project_index < 1 then
        return nil
    end
    local ok, projects = sandboxed_dofile("/tmp/s61fx/projects.lua")
    if not ok or type(projects) ~= "table" then
        return resolve_folder_path(project_index)
    end
    local idx = project_index
    if idx <= #projects then
        local entry = projects[idx]
        if type(entry) == "table" and type(entry[2]) == "string" and #entry[2] > 0 then
            return entry[2]
        end
        return nil
    end
    idx = idx - #projects
    if type(projects.demos) == "table" then
        if idx <= #projects.demos then
            local entry = projects.demos[idx]
            if type(entry) == "table" and type(entry[2]) == "string" and #entry[2] > 0 then
                return entry[2]
            end
            return nil
        end
        idx = idx - #projects.demos
    end
    if type(projects.templates) == "table" and idx <= #projects.templates then
        local entry = projects.templates[idx]
        if type(entry) == "table" and type(entry[2]) == "string" and #entry[2] > 0 then
            return entry[2]
        end
        return nil
    end
    -- Beyond the power-on list entirely: this index addresses a row of the
    -- deeper drive/folder browse instead (resolve_folder_path above).
    return resolve_folder_path(idx)
end

local function dispatch_window_action(self, payload_bytes)
    if #payload_bytes < layouts.CMD_WINDOW_ACTION.header_bytes then
        return false
    end
    local action = string_byte(payload_bytes, 1)
    if action == mpc_adapter.WINDOW_ACTION_MPC_MENU then
        local menu_press = safe_field(safe_field(self.mpc, "controlSurface"), "menu")
        local press_fn = safe_field(menu_press, "Press")
        if is_callable(press_fn) then
            pcall(press_fn)
            return true
        end
        return false
    end
    local mode_name = WINDOW_ACTION_MODES[action]
    if mode_name == nil then
        return false
    end
    local engine_mode = safe_field(self.mpc, "engineMode")
    if not is_obj(engine_mode) then
        return false
    end
    local req_fn = safe_field(engine_mode, "RequestModeChange")
    if is_callable(req_fn) then
        pcall(req_fn, mode_name)
        reset_strip_pickup(self)
        return true
    end
    return false
end

local function resolve_save_version_path(arg_a)
    local ok, projects = sandboxed_dofile("/tmp/s61fx/projects.lua")
    if not ok or type(projects) ~= "table" then
        return nil
    end
    if type(arg_a) == "number" and arg_a >= 1 and arg_a <= #projects then
        local entry = projects[arg_a]
        if type(entry) == "table" and type(entry[5]) == "string" and #entry[5] > 0 then
            return entry[5]
        end
    end
    if type(projects.now) == "table"
        and type(projects.now[5]) == "string"
        and #projects.now[5] > 0
    then
        return projects.now[5]
    end
    if type(projects.next_version) == "string" and #projects.next_version > 0 then
        return projects.next_version
    end
    if type(projects.save_path) == "string" and #projects.save_path > 0 then
        return projects.save_path
    end
    if type(projects[1]) == "table"
        and type(projects[1][5]) == "string"
        and #projects[1][5] > 0
    then
        return projects[1][5]
    end
    return nil
end

local function resolve_current_track_name(mpc_api)
    local tracks = safe_field(mpc_api, "tracks")
    local cur = safe_field(tracks, "currentTrack")
    local name, has_name = read_string_field(cur, { "Name" }, 128)
    if has_name and #name > 0 then
        return name
    end
    local idx = clamp_int(read_value(safe_field(cur, "Index"), 0), 0, 255)
    local resolved = resolve_track(mpc_api, idx)
    name, has_name = read_string_field(resolved, { "Name" }, 128)
    if has_name and #name > 0 then
        return name
    end
    return nil
end

-- ---------------------------------------------------------------------------
-- Effects file bridge (helper/effects.c): TRACK/NOW/NEXT/KEEP round trip.
-- effects.c has no mpc.* access; it only reads and writes these paths under its
-- EFFECTS_FOLDER ("/tmp/s61fx", must match the helper) and waits for the script to
-- produce or consume them via the real "Save Track"/"Save Track FX Rack"/"Load"
-- actions below. Keep new code for other, not-yet-assigned effects work (pages.lua,
-- sound.lua, inserts.lua, ...) out of this section.
-- ---------------------------------------------------------------------------
local EFFECTS_FX_NOW_PATH = "/tmp/s61fx/now.xfx"      -- helper/effects.c NOW
local EFFECTS_FX_NEXT_PATH = "/tmp/s61fx/next.xfx"    -- helper/effects.c NEXT
local EFFECTS_FX_KEEP_PATH = "/tmp/s61fx/keep.xfx"    -- helper/effects.c KEEP

-- helper/effects.c waits up to TRACK_TRIES * 50 ms (~8 s) for a save to land, so a
-- save started mid-take must not run: it would stall the MPC engine while notes drop.
local function is_recording_or_overdubbing(mpc_api)
    local seq = safe_field(mpc_api, "sequencer")
    return read_value(safe_field(seq, "RecordState"), 0) ~= 0
        or read_value(safe_field(seq, "OverdubState"), 0) ~= 0
end

-- Saves the current track, or its FX rack, to `path` via the named real mpc.project.*
-- method (SaveTrack or SaveTrackFXRack), unless mid-recording. Shared by the track
-- snapshot (TRACK, for the not-yet-assigned pages.lua/sound.lua instrument reads) and
-- the FX-chain save phases below; both follow the same "not while recording" rule.
local function save_current_track_to(mpc_api, method_name, path)
    if is_recording_or_overdubbing(mpc_api) then
        return false
    end
    local track_name = resolve_current_track_name(mpc_api)
    if track_name == nil then
        return false
    end
    local project = safe_field(mpc_api, "project")
    local save_fn = safe_field(project, method_name)
    if not is_callable(save_fn) then
        return false
    end
    local ok, result = pcall(save_fn, track_name, path)
    return ok and result ~= false
end

-- Loads the FX rack file the helper wrote (NEXT or KEEP) back onto the current track.
local function load_fx_rack_from(mpc_api, path)
    local project = safe_field(mpc_api, "project")
    local load_fn = safe_field(project, "Load")
    if not is_callable(load_fn) then
        return false
    end
    local ok, result = pcall(load_fn, path)
    return ok and result ~= false
end

-- RPC_OP_FX_PRESET's arg_a picks the half of the round trip to run now.
local function dispatch_fx_preset_phase(mpc_api, phase)
    if phase == mpc_adapter.FX_PRESET_PHASE_SAVE_NOW then
        return save_current_track_to(mpc_api, "SaveTrackFXRack", EFFECTS_FX_NOW_PATH)
    elseif phase == mpc_adapter.FX_PRESET_PHASE_LOAD_NEXT then
        return load_fx_rack_from(mpc_api, EFFECTS_FX_NEXT_PATH)
    elseif phase == mpc_adapter.FX_PRESET_PHASE_SAVE_KEEP then
        return save_current_track_to(mpc_api, "SaveTrackFXRack", EFFECTS_FX_KEEP_PATH)
    elseif phase == mpc_adapter.FX_PRESET_PHASE_LOAD_KEEP then
        return load_fx_rack_from(mpc_api, EFFECTS_FX_KEEP_PATH)
    end
    return false
end

-- True for the FX_PRESET phases that call mpc.project.Load: MPC OS 3.11 requires Load
-- to run from HandleTimer, never from HandleMIDICC (the CC-framed CMD_EFFECTS_RPC
-- delivery path), same as the project-open/new/save ops above.
local function fx_preset_phase_needs_timer(phase)
    return phase == mpc_adapter.FX_PRESET_PHASE_LOAD_NEXT
        or phase == mpc_adapter.FX_PRESET_PHASE_LOAD_KEEP
end

local function dispatch_project_rpc(mpc_api, op, arg_a)
    local project = safe_field(mpc_api, "project")
    if op == mpc_adapter.RPC_OP_EMPTY_PROJECT then
        local new_fn = safe_field(project, "New")
        if is_callable(new_fn) then
            pcall(new_fn, true)
            finish_project_open(mpc_api)
            return true
        end
    elseif op == mpc_adapter.RPC_OP_OPEN_PROJECT then
        local load_fn = safe_field(project, "Load")
        if is_callable(load_fn) then
            local path = resolve_project_path(arg_a)
            if path ~= nil then
                pcall(load_fn, path)
                finish_project_open(mpc_api)
                return true
            end
        end
    elseif op == mpc_adapter.RPC_OP_SAVE_VERSION then
        local save_fn = safe_field(project, "Save")
        if is_callable(save_fn) then
            local next_path = resolve_save_version_path(arg_a)
            if next_path ~= nil then
                pcall(save_fn, next_path)
            else
                pcall(save_fn)
            end
            return true
        end
    elseif op == mpc_adapter.RPC_OP_EXPORT_MIX then
        -- docs/controls.md, "Projects", "Project tools": "Export mix | Open the MPC's export
        -- window." mpc-sdk api-reference.md's popup-names list has "Audio Mixdown Export"; opened
        -- the same RequestModeChange way dispatch_sequence_window opens its own popups, since the
        -- player keeps the MPC's own window open from here (no job to finish).
        local req_fn = safe_field(safe_field(mpc_api, "engineMode"), "RequestModeChange")
        if is_callable(req_fn) then
            pcall(req_fn, "Audio Mixdown Export")
            return true
        end
    end
    return false
end

local function dispatch_fx_rpc(mpc_api, op, arg_a, arg_b)
    if op == mpc_adapter.RPC_OP_FX_BYPASS then
        local tracks = safe_field(mpc_api, "tracks")
        local track_name = resolve_current_track_name(mpc_api)
        if track_name == nil then
            return false
        end
        local enabled = (arg_b ~= 0)
        if arg_a == 4 then
            local set_global = safe_field(tracks, "SetGlobalInsertEnabled")
            if is_callable(set_global) then
                pcall(set_global, track_name, enabled)
                return true
            end
        elseif arg_a >= 0 and arg_a < 4 then
            local set_ins = safe_field(tracks, "SetInsertEnabled")
            if is_callable(set_ins) then
                pcall(set_ins, track_name, arg_a, enabled)
                return true
            end
        end
    elseif op == mpc_adapter.RPC_OP_FX_PRESET then
        return dispatch_fx_preset_phase(mpc_api, arg_a)
    end
    return false
end

-- ---------------------------------------------------------------------------
-- Sequence tools RPC (MSG_CMD_EFFECTS_RPC ops 9-11): the three sequence-edit
-- popups and the own/global tempo switch that oracle commit 8fe0bea ("Copy
-- tracks, set them up, and transpose sequences") added. RPC_OP_SEQUENCE_
-- TRANSPOSE (arg_a) only records what to do here -- it has no single mpc.*
-- call, so it runs as a job advanced from poll_sequences_file below, once per
-- HandleTimer tick, the same way dispatch_pad_insert_window above steps its
-- own job. No C sender is wired to any of the three ops yet; see this
-- agent's report for the gap, the same one FX_PRESET had.
-- ---------------------------------------------------------------------------

-- mpc-sdk api-reference.md, "Mode and popup names": these four are real popup
-- names, opened the same way dispatch_window_action opens a mode, by
-- RequestModeChange.
local SEQUENCE_WINDOW_POPUPS = {
    [mpc_adapter.SEQUENCE_WINDOW_COPY_BARS] = "Sequence Edit Copy Bars",
    [mpc_adapter.SEQUENCE_WINDOW_TRANSPOSE_NOTES] = "Sequence Edit Transpose",
    [mpc_adapter.SEQUENCE_WINDOW_TIME_SIGNATURE] = "Sequence Edit Time Signature",
    [mpc_adapter.SEQUENCE_WINDOW_NAME] = "Sequence Settings",
}

-- Arrange Tools' Copy bars/Time signature lines (arg_b == SEQUENCE_RPC_ARG_B_FROM_ARRANGE) show
-- the Next Sequence screen first, same as Sequence Tools already sees it since that is the
-- screen its own menu opens from; there is no completion signal for a popup the player keeps
-- open to use (unlike the job-driven RPC_OP_SEQUENCE_ACTION below), so this cannot also return
-- to Arrange once the player closes it -- the honest ceiling the docs/controls.md "comes back at
-- the end" promise meets here.
local function dispatch_sequence_window(mpc_api, arg_a, arg_b)
    local popup_name = SEQUENCE_WINDOW_POPUPS[arg_a]
    if popup_name == nil then
        return false
    end
    local req_fn = safe_field(safe_field(mpc_api, "engineMode"), "RequestModeChange")
    if not is_callable(req_fn) then
        return false
    end
    if arg_b == mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE then
        pcall(req_fn, "Next Sequence")
    end
    pcall(req_fn, popup_name)
    return true
end

-- Whether the sequence already plays at the tempo `arg_a` asks for.
-- mpc.currentSequence has GetBPM/SetBPM but no "is this the global tempo"
-- flag, so this nudges nothing and only compares what the sequence's own
-- tempo says against mpc.project.BPM (what actually plays): on the global
-- tempo the two always agree; on its own tempo they agree only by
-- coincidence. That coincidence -- baseline's `useTempo` resolved it with a
-- second SetBPM nudge and a look a few ticks later -- is left as "global"
-- here instead of reproducing that multi-tick probe.
local function sequence_plays_global(mpc_api)
    local current_seq = safe_field(mpc_api, "currentSequence")
    local get_bpm = safe_field(current_seq, "GetBPM")
    local project_bpm = read_value(safe_field(safe_field(mpc_api, "project"), "BPM"), nil)
    if not is_callable(get_bpm) or type(project_bpm) ~= "number" then
        return nil
    end
    local ok, own_bpm = pcall(get_bpm)
    if not ok or type(own_bpm) ~= "number" then
        return nil
    end
    return math.abs(own_bpm - project_bpm) <= 0.05
end

-- Shift + Tap Tempo is the MPC's own gesture for switching a sequence
-- between its own tempo and the global one; there is no mpc.* setter for it,
-- only this toggle, so this only presses it when the sequence is not
-- already at the tempo arg_a asks for. Arrange Tools' own Tempo line (arg_b ==
-- SEQUENCE_RPC_ARG_B_FROM_ARRANGE) has no popup to wait on, so -- unlike dispatch_sequence_
-- window above -- this single call can show Next Sequence and return to Arrange both, start to
-- finish, in the one tick it runs.
local function dispatch_sequence_tempo(mpc_api, arg_a, arg_b)
    local want_global = arg_a ~= mpc_adapter.SEQUENCE_TEMPO_OWN
    local is_global = sequence_plays_global(mpc_api)
    if is_global == nil then
        return false
    end
    local from_arrange = arg_b == mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
    local req_fn = safe_field(safe_field(mpc_api, "engineMode"), "RequestModeChange")
    if from_arrange and is_callable(req_fn) then
        pcall(req_fn, "Next Sequence")
    end
    if is_global == want_global then
        if from_arrange and is_callable(req_fn) then
            pcall(req_fn, "Arrange")
        end
        return true -- already there; pressing the toggle would flip it the wrong way
    end
    local surface = safe_field(mpc_api, "controlSurface")
    local hold_fn = safe_field(safe_field(surface, "shift"), "Hold")
    local release_fn = safe_field(safe_field(surface, "shift"), "Release")
    local press_fn = safe_field(safe_field(surface, "tapTempo"), "Press")
    if not (is_callable(hold_fn) and is_callable(press_fn) and is_callable(release_fn)) then
        return false
    end
    pcall(hold_fn)
    pcall(press_fn)
    pcall(release_fn)
    if from_arrange and is_callable(req_fn) then
        pcall(req_fn, "Arrange")
    end
    return true
end

-- docs/controls.md, "Sequence tools", "Add to the song": "Put it at the end of the song."
-- mpc.song.PushStep is a real, single-call API (api-reference.md's mpc.song coverage is
-- complete: PushStep/InsertStep/DeleteStep/ModifySequence/ModifyRepeats/Clear), unlike every
-- RPC_OP_SEQUENCE_ACTION item below, so this needs no job.
local function dispatch_sequence_add_to_song(mpc_api, sequence_index)
    local song = safe_field(mpc_api, "song")
    local push_fn = safe_field(song, "PushStep")
    if not is_callable(push_fn) then
        return false
    end
    pcall(push_fn, sequence_index, 1) -- once, at the end ("Add to the song", not "Hold")
    return true
end

local function dispatch_sequence_rpc(mpc_api, op, arg_a, arg_b)
    if op == mpc_adapter.RPC_OP_SEQUENCE_WINDOW then
        return dispatch_sequence_window(mpc_api, arg_a, arg_b)
    elseif op == mpc_adapter.RPC_OP_SEQUENCE_TEMPO then
        return dispatch_sequence_tempo(mpc_api, arg_a, arg_b)
    elseif op == mpc_adapter.RPC_OP_SEQUENCE_ADD_TO_SONG then
        return dispatch_sequence_add_to_song(mpc_api, arg_a)
    end
    return false
end

-- docs/controls.md, "Song", "Song tools": "Remove the step" is a real, single-call
-- mpc.song.DeleteStep(stepIndex); "Clear" is the real, single-call, no-argument
-- mpc.song.Clear(). "Copy the step" (RPC_OP_SONG_STEP_STAGE/STEP_COPY) is handled straight in
-- dispatch_effects_rpc instead, below, since it needs self.song_step_pending across two
-- messages; "Name the song" has no real dispatch at all (see RPC_OP_SONG_NAME's own comment
-- above) and is left unhandled here on purpose, the same honest gap clip_tool_rename_row flags
-- for clip rows.
local function dispatch_song_rpc(mpc_api, op, arg_a)
    local song = safe_field(mpc_api, "song")
    if op == mpc_adapter.RPC_OP_SONG_STEP_REMOVE then
        local delete_fn = safe_field(song, "DeleteStep")
        if not is_callable(delete_fn) then
            return false
        end
        pcall(delete_fn, arg_a)
        return true
    end
    if op == mpc_adapter.RPC_OP_SONG_CLEAR then
        local clear_fn = safe_field(song, "Clear")
        if not is_callable(clear_fn) then
            return false
        end
        pcall(clear_fn)
        return true
    end
    return false
end

-- The on-screen TRANSPOSE field (Main page, narrow channel strips) and the
-- icon that switches strips narrow/wide, both baseline's own fixed screen
-- places (kompleteKontrolS61Controls.lua SEQUENCES section, `transposeField`
-- / `stripIcon`). There is no mpc.* call for a sequence's whole-transpose
-- value, only this field, so a job taps it for real through mpc.tui.
local SEQUENCE_TRANSPOSE_FIELD = { 1110, 253 }
local SEQUENCE_STRIP_ICON = { 150, 150 }
local SEQUENCE_TOOL_JOB_TICKS_MAX = 50 -- ~2s of HandleTimer ticks; abandon a stuck job

-- Releases self.pending_tap (see tap_screen_point below) right now, if one is
-- held, matching baseline's display.finger.lift().
local function release_pending_tap(self)
    local pending = self.pending_tap
    if pending == nil then
        return false
    end
    self.pending_tap = nil
    local up_fn = safe_field(safe_field(self.mpc, "tui"), "MouseUp")
    if is_callable(up_fn) then
        pcall(up_fn, pending.point[1], pending.point[2])
    end
    return true
end

-- Ticks self.pending_tap one HandleTimer tick closer to release, firing the
-- real MouseUp once two ticks have passed. Called every tick (see
-- poll_sequences_file below) regardless of the sequence-tools job's own
-- state, since a job can move its stage on before the hold is due.
local function advance_pending_tap(self)
    local pending = self.pending_tap
    if pending == nil then
        return false
    end
    pending.ticks_left = pending.ticks_left - 1
    if pending.ticks_left > 0 then
        return false
    end
    return release_pending_tap(self)
end

-- A tap that stays down for two HandleTimer ticks before releasing: the MPC
-- can miss one that releases within the same tick it arrived (baseline's
-- b1de36e13ac "Hold the taps on the MPC's screen for two ticks",
-- display.finger.tap/tick/lift). Any tap still held from before is released
-- at once first, matching display.finger.tap's own display.finger.lift().
local function tap_screen_point(self, point)
    release_pending_tap(self)
    local down_fn = safe_field(safe_field(self.mpc, "tui"), "MouseDown")
    if not is_callable(down_fn) then
        return false
    end
    pcall(down_fn, point[1], point[2])
    self.pending_tap = { point = point, ticks_left = 2 }
    return true
end

-- Starts the job RPC_OP_SEQUENCE_TRANSPOSE asks for; advance_sequence_tool_job
-- below drives it one stage per HandleTimer tick. Arrange Tools' own Transpose line (arg_b ==
-- SEQUENCE_RPC_ARG_B_FROM_ARRANGE) starts one stage earlier, showing Next Sequence before the
-- job's own "enter_main" already does its RequestModeChange("Main Mode"); the job then returns
-- to Arrange once it is otherwise done (see the "restore_arrange" stage below).
local function start_sequence_transpose_job(self, arg_a, arg_b)
    local bias = mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX
    local steps = clamp_int(arg_a, 0, bias * 2) - bias
    local from_arrange = arg_b == mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
    local first_stage = from_arrange and "enter_next_sequence" or "enter_main"
    self.sequence_tool_job = {
        steps = steps, stage = first_stage, ticks = 0, from_arrange = from_arrange
    }
end

-- Ends `job` on the field named `job_field`: back to Arrange first if the job started there
-- (one more tick), otherwise done right away. Shared by both jobs below so "show Next Sequence,
-- come back to Arrange at the end" (docs/controls.md, "Arrange tools") lives in one place.
local function finish_tools_job(self, job_field, job)
    if job.from_arrange then
        job.stage = "restore_arrange"
        return
    end
    self[job_field] = nil
end

-- One stage of the transpose job per call: switch to Main Mode, go narrow if
-- the channel strips are wide (the TRANSPOSE field is only where baseline
-- put it, in the narrow layout), tap the field, twist the data dial hard
-- down then back up by `steps` in the same tick (the field has no direct
-- setter, only this relative one -- same trick as baseline's `transpose`),
-- and go back wide if this job is the one that went narrow. `view` is this
-- tick's sequences.lua read (helper/sequences.c SEQ_MAIN/SEQ_MAIN_WIDE), or
-- nil if it could not be read; the job simply waits another tick rather
-- than guess.
--
-- The hard-down clamp and the compensating twist below run back to back in
-- one tick, not staged across two: baseline originally split them (one tick
-- clamped to the minimum, the next compensated), and anything that cut the
-- job off in between -- another RPC overwriting self.sequence_tool_job, the
-- tick budget running out, the screen changing under it -- left the
-- sequence clamped at its minimum transpose instead of its original value.
-- Firing both in the same tick, after a fresh screen check, closes that
-- window (baseline's own fix, commit 76a5cb1c2, "Interrupting a transpose
-- leaves the sequence as it was").
--
-- Returns false, asking the caller to wait another tick, unless the screen is
-- confirmed narrow right now: SEQUENCE_TRANSPOSE_FIELD is a fixed coordinate
-- that is only the TRANSPOSE field in that layout, so "wide" must fail this
-- check exactly like any other unconfirmed screen, not pass it -- re-checked
-- here too, not just at the stage that led here, since a popup, a page
-- change, or the strips going wide again can still land in the single tick
-- between that check and this one.
local function run_sequence_transpose_tap(self, job, screen)
    if screen ~= "main" then
        return false
    end
    tap_screen_point(self, SEQUENCE_TRANSPOSE_FIELD)
    local twist_fn = safe_field(safe_field(self.mpc, "controlSurface"), "dataDial")
    twist_fn = safe_field(twist_fn, "Twist")
    if is_callable(twist_fn) then
        pcall(twist_fn, -100)
        pcall(twist_fn, job.steps + mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX)
    end
    return true
end

local function advance_sequence_tool_job(self, view)
    -- Ticked every call, job or no job: a deferred MouseUp (see
    -- tap_screen_point above) must still fire on schedule even after the job
    -- that started it has already finished or been abandoned.
    local tap_released = advance_pending_tap(self)
    local job = self.sequence_tool_job
    if job == nil then
        return tap_released
    end
    job.ticks = job.ticks + 1
    if job.ticks > SEQUENCE_TOOL_JOB_TICKS_MAX then
        self.sequence_tool_job = nil
        return tap_released
    end
    local screen = is_obj(view) and view.screen or nil
    local req_fn = safe_field(safe_field(self.mpc, "engineMode"), "RequestModeChange")
    if job.stage == "enter_next_sequence" then
        if is_callable(req_fn) then
            pcall(req_fn, "Next Sequence")
        end
        job.stage = "enter_main"
    elseif job.stage == "enter_main" then
        if is_callable(req_fn) then
            pcall(req_fn, "Main Mode")
        end
        if screen == "main" or screen == "wide" then
            job.stage = screen == "wide" and "widen_check" or "tap"
        end
    elseif job.stage == "widen_check" then
        job.widened = tap_screen_point(self, SEQUENCE_STRIP_ICON)
        job.stage = "wait_narrow"
    elseif job.stage == "wait_narrow" then
        if screen == "main" then
            job.stage = "tap"
        end
    elseif job.stage == "tap" then
        if not run_sequence_transpose_tap(self, job, screen) then
            return true
        end
        if job.widened then
            job.stage = "await_release"
        else
            finish_tools_job(self, "sequence_tool_job", job) -- no widen, so nothing to restore
        end
    elseif job.stage == "await_release" then
        -- Waits for the TRANSPOSE-field tap's own two-tick hold to finish
        -- (b1de36e13ac) before "restore" taps the strip icon and cuts it short.
        if self.pending_tap == nil then
            job.stage = "restore"
        end
    elseif job.stage == "restore" then
        tap_screen_point(self, SEQUENCE_STRIP_ICON)
        finish_tools_job(self, "sequence_tool_job", job)
    elseif job.stage == "restore_arrange" then
        -- Same rule as await_release: the tap "tap" or "restore" just issued
        -- must release before the page changes out from under it.
        if self.pending_tap ~= nil then
            return true
        end
        if is_callable(req_fn) then
            pcall(req_fn, "Arrange")
        end
        self.sequence_tool_job = nil
    else
        self.sequence_tool_job = nil
        return false
    end
    return true
end

-- docs/controls.md, "Sequence tools": the six RPC_OP_SEQUENCE_ACTION items. Each opens one real
-- MPC popup (RequestModeChange) and presses one of its own buttons by name
-- (mpc.ui.popups.GetButtons/PushButton), the same real, verified mechanism
-- dispatch_pad_insert_window already uses for "Insert Effects List" -- never a raw screen
-- coordinate, unlike the Transpose job above. `confirm` is only set for the two Clear items,
-- whose own popup raises a second "MPC Question" popup to confirm.
local SEQUENCE_ACTION_SPECS = {
    [mpc_adapter.SEQUENCE_ACTION_COPY_NEW] =
        { popup = "Sequence Edit Copy Sequence", press = "do it" },
    [mpc_adapter.SEQUENCE_ACTION_DOUBLE_LENGTH] =
        { popup = "Sequence Edit", press = "double" },
    [mpc_adapter.SEQUENCE_ACTION_HALF_LENGTH] =
        { popup = "Sequence Edit", press = "half" },
    [mpc_adapter.SEQUENCE_ACTION_INSERT_BARS] =
        { popup = "Sequence Edit Insert Blank Bars", press = "do it" },
    [mpc_adapter.SEQUENCE_ACTION_DELETE_BARS] =
        { popup = "Sequence Edit Delete Bars", press = "do it" },
    [mpc_adapter.SEQUENCE_ACTION_CLEAR_NOTES] =
        { popup = "Sequence Edit", press = "clear event", confirm = "clear event" },
    [mpc_adapter.SEQUENCE_ACTION_CLEAR_ALL] =
        { popup = "Sequence Edit", press = "clear all", confirm = "clear all" },
    -- Song Tools' own "Turn into one long sequence" (docs/controls.md, "Song"): the real
    -- "Convert To Sequence" popup, pressed the same "do it" way Copy to a new sequence/Insert
    -- bars/Delete bars above press their own single confirm button.
    [mpc_adapter.SEQUENCE_ACTION_CONVERT_SONG] =
        { popup = "Convert To Sequence", press = "do it" },
}

-- Finds the open popup's own button whose name contains `keyword` (case-insensitively) and
-- presses it, falling back to the first button GetButtons() lists -- the popup's exact wording
-- is not fixed by the SDK, the same fallback dispatch_pad_insert_window already relies on.
local function press_popup_button(mpc_api, keyword)
    local popups = safe_field(safe_field(mpc_api, "ui"), "popups")
    local get_buttons = safe_field(popups, "GetButtons")
    local push_fn = safe_field(popups, "PushButton")
    if not is_callable(get_buttons) or not is_callable(push_fn) then
        return false
    end
    local ok, buttons = pcall(get_buttons)
    if not ok or type(buttons) ~= "table" or #buttons == 0 then
        return false
    end
    local target = buttons[1]
    for _, name in ipairs(buttons) do
        if type(name) == "string" and string.find(string.lower(name), keyword, 1, true) then
            target = name
            break
        end
    end
    pcall(push_fn, target)
    return true
end

-- Starts the job RPC_OP_SEQUENCE_ACTION asks for; advance_sequence_action_job below drives it
-- one stage per HandleTimer tick, separately from the Transpose job above (the two never run
-- at once: both close the whole menu before the RPC that starts either one is even sent).
-- Arrange Tools' own lines (arg_b == SEQUENCE_RPC_ARG_B_FROM_ARRANGE) start one stage earlier,
-- showing Next Sequence before the job's own "open" stage opens the action's popup over it, and
-- return to Arrange once otherwise done (see the "restore_arrange" stage below).
local function start_sequence_action_job(self, arg_a, arg_b)
    local spec = SEQUENCE_ACTION_SPECS[arg_a]
    if spec == nil then
        return
    end
    local from_arrange = arg_b == mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
    local first_stage = from_arrange and "enter_next_sequence" or "open"
    self.sequence_action_job = {
        spec = spec, stage = first_stage, ticks = 0, from_arrange = from_arrange
    }
end

-- One stage per call: open the popup, press its own button, and -- only for Clear's two items,
-- whose `confirm` field is set -- wait for the "MPC Question" popup the first press raises and
-- press its confirm button too.
local function advance_sequence_action_job(self)
    local job = self.sequence_action_job
    if job == nil then
        return false
    end
    job.ticks = job.ticks + 1
    if job.ticks > SEQUENCE_TOOL_JOB_TICKS_MAX then
        self.sequence_action_job = nil
        return false
    end
    local req_fn = safe_field(safe_field(self.mpc, "engineMode"), "RequestModeChange")
    if job.stage == "enter_next_sequence" then
        if is_callable(req_fn) then
            pcall(req_fn, "Next Sequence")
        end
        job.stage = "open"
    elseif job.stage == "open" then
        if is_callable(req_fn) then
            pcall(req_fn, job.spec.popup)
        end
        job.stage = "press"
    elseif job.stage == "press" then
        press_popup_button(self.mpc, job.spec.press)
        if job.spec.confirm == nil then
            finish_tools_job(self, "sequence_action_job", job)
        else
            job.stage = "await_confirm"
        end
    elseif job.stage == "await_confirm" then
        local popup = read_value(safe_field(safe_field(self.mpc, "engineMode"), "CurrentPopup"), "")
        if popup == "MPC Question" then
            press_popup_button(self.mpc, job.spec.confirm)
            finish_tools_job(self, "sequence_action_job", job)
        end
    elseif job.stage == "restore_arrange" then
        if is_callable(req_fn) then
            pcall(req_fn, "Arrange")
        end
        self.sequence_action_job = nil
    else
        self.sequence_action_job = nil
        return false
    end
    return true
end

local function execute_effects_rpc(mpc_api, op, arg_a, arg_b)
    local handled = dispatch_project_rpc(mpc_api, op, arg_a)
    if not handled then
        handled = dispatch_fx_rpc(mpc_api, op, arg_a, arg_b)
    end
    if not handled then
        handled = dispatch_sequence_rpc(mpc_api, op, arg_a, arg_b)
    end
    if not handled then
        handled = dispatch_song_rpc(mpc_api, op, arg_a)
    end
    return handled
end

local function dispatch_effects_rpc(self, payload_bytes)
    if #payload_bytes < layouts.CMD_EFFECTS_RPC.header_bytes then
        return false
    end
    local op = string_byte(payload_bytes, 1)
    local arg_a = string_byte(payload_bytes, 2)
    local arg_b = string_byte(payload_bytes, 3)
    if op < mpc_adapter.EFFECTS_RPC_OP_MIN or op > mpc_adapter.EFFECTS_RPC_OP_MAX then
        return false
    end
    if op == mpc_adapter.RPC_OP_SEQUENCE_TRANSPOSE then
        start_sequence_transpose_job(self, arg_a, arg_b)
        self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
        return true
    end
    if op == mpc_adapter.RPC_OP_SEQUENCE_ACTION then
        start_sequence_action_job(self, arg_a, arg_b)
        self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
        return true
    end
    if op == mpc_adapter.RPC_OP_SELECT_KEYGROUP then
        self.pad_mixer_target_keygroup = arg_a
        self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
        return true
    end
    -- docs/controls.md, "Song", "Song tools", "Copy the step": mpc.song.InsertStep needs three
    -- arguments (step index, sequence index, repeats), one more than the 3-byte wire payload
    -- has room for, so STEP_STAGE stashes the sequence/repeats pair here first and STEP_COPY
    -- commits the insert with whichever pair was last staged -- needs self, so both are handled
    -- here rather than through execute_effects_rpc/dispatch_song_rpc below.
    if op == mpc_adapter.RPC_OP_SONG_STEP_STAGE then
        self.song_step_pending = { sequence_index = arg_a, repeats = arg_b }
        self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
        return true
    end
    if op == mpc_adapter.RPC_OP_SONG_STEP_COPY then
        local pending = self.song_step_pending
        self.song_step_pending = nil
        if pending ~= nil then
            local insert_fn = safe_field(safe_field(self.mpc, "song"), "InsertStep")
            if is_callable(insert_fn) then
                pcall(insert_fn, arg_a, pending.sequence_index, pending.repeats)
            end
        end
        self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
        return true
    end
    local defer = self.defer_project_rpc and (
        (op >= 1 and op <= 4)
        or (op == mpc_adapter.RPC_OP_FX_PRESET and fx_preset_phase_needs_timer(arg_a))
    )
    if defer then
        self.pending_project_job = { op = op, arg_a = arg_a, arg_b = arg_b }
    else
        execute_effects_rpc(self.mpc, op, arg_a, arg_b)
    end
    self.last_effects_rpc = { op = op, arg_a = arg_a, arg_b = arg_b }
    return true
end

-- ---------------------------------------------------------------------------
-- Instruments/Sound/Inserts file bridge (helper/effects.c, helper/instruments.c):
-- pages.lua, strips.lua, sound.lua, inserts.lua, path.lua, sample.lua round trip.
-- Same split as the FX-chain bridge above: these helper subsystems have no
-- mpc.* access, so each writes a path or a table as Lua source for the script
-- to `dofile`, then waits for the script to act on it for real. All of this is
-- polled once per HandleTimer tick (poll_effects_files below) -- never from
-- HandleMIDICC/HandleMIDISysex, matching the FX-chain bridge's own rule.
--
-- docs/controls.md, "Keygroup tracks": "Each keygroup has four insert effects
-- of its own on the INSERTS page ... While an effect loads, the MPC goes to
-- its Pad Mixer and comes back by itself." dispatch_pad_insert_window and
-- dispatch_pad_mixer_column below are that automatic navigation, driven by
-- helper/wave.c's screen reading (helper/effects.c tell_pad -> inserts.lua).
--
-- helper/effects.c's single-letter command queue ('z'/'D'/'V'/'U'/'O'/'G'/...,
-- see helper/effects.h) that produces these files currently has no caller
-- anywhere in helper/: app_backend_request_effects_slot and app_backend_nav
-- (helper/app/app_backend.h) are unused, and app_controller.c only ever sends
-- MSG_CMD_EFFECTS_RPC to the script, never receives it. Until a C change adds
-- that request path, these files are never written on real hardware; the
-- functions below are a ready, tested consumer waiting for that wiring (see
-- this agent's report for the exact gap).
-- ---------------------------------------------------------------------------
local EFFECTS_PAGES_PATH = "/tmp/s61fx/pages.lua"        -- helper/effects.c PAGES
local EFFECTS_STRIPS_PATH = "/tmp/s61fx/strips.lua"      -- helper/effects.c STRIPS
local EFFECTS_SOUND_PATH = "/tmp/s61fx/sound.lua"        -- helper/effects.c SOUND
local EFFECTS_INSERTS_PATH = "/tmp/s61fx/inserts.lua"    -- helper/effects.c INSERTS
local EFFECTS_PATH_LUA_PATH = "/tmp/s61fx/path.lua"      -- helper/instruments.c PATH_FILE
local EFFECTS_SAMPLE_LUA_PATH = "/tmp/s61fx/sample.lua"  -- helper/instruments.c SAMPLE_FILE

-- dofile, failing closed to nil on any error: these files are polled every
-- tick, so a transient miss (absent, mid-rename, malformed) must never raise.
local function dofile_table(path)
    local ok, result = sandboxed_dofile(path)
    if not ok or type(result) ~= "table" then
        return nil
    end
    return result
end

local function dofile_values(path)
    local ok, a, b, c, d = sandboxed_dofile(path)
    if not ok then
        return nil
    end
    return a, b, c, d
end

-- A path.lua/sample.lua job, applied once via mpc.project.Load and then
-- remembered so the same file is not reloaded every tick: the helper only
-- rewrites it when the user picks something new (a changed `number` counts as
-- new too, since re-picking the same file is still a fresh pick).
local function apply_path_job(self, field_name, path, number, extra)
    if type(path) ~= "string" or #path == 0 or type(number) ~= "number" then
        return false
    end
    local last = self[field_name]
    if last ~= nil and last.path == path and last.number == number and last.extra == extra then
        return false
    end
    self[field_name] = { path = path, number = number, extra = extra }
    local load_fn = safe_field(safe_field(self.mpc, "project"), "Load")
    if not is_callable(load_fn) then
        return false
    end
    local ok, result = pcall(load_fn, path)
    return ok and result ~= false
end

-- path.lua: "return path, number[, plugin]" (helper/instruments.c tell_path):
-- an instrument, preset, or plain file picked on the Instruments or
-- Sound-Settings page list, including a bare-preset write whose path is
-- PRESET_FILE (next.xpl, helper/instruments.c write_instrument_preset). Both
-- load the same way baseline's INSTRUMENTS section did: mpc.project.Load.
function mpc_adapter:poll_instrument_path_job()
    local path, number, plugin = dofile_values(EFFECTS_PATH_LUA_PATH)
    return apply_path_job(self, "last_path_job", path, number, plugin)
end

-- sample.lua: "return path, name, frames, number" (helper/instruments.c
-- tell_sample): a sample picked on the Instruments page's Samples tab. An
-- empty path is a folder entry or a file the helper could not read.
function mpc_adapter:poll_instrument_sample_job()
    local path, name, _frames, number = dofile_values(EFFECTS_SAMPLE_LUA_PATH)
    return apply_path_job(self, "last_sample_job", path, number, name)
end

local FOLDER_LUA_PATH = "/tmp/s61fx/folder.lua" -- helper/instruments.c FOLDER_FILE
local MEMORY_LUA_PATH = "/tmp/s61fx/memory.lua" -- helper/instruments.c MEMORY_FILE

-- folder.lua: { number = N, { name, path, number } | { name, path, when,
-- number }, ... } (helper/instruments.c tell_folder, driven by its 'S'
-- command -- same not-yet-wired single-letter queue as PAGES/STRIPS/SOUND/
-- INSERTS above). One drive/folder's own listing for the S61's "Look on the
-- drives" browse, dual-pane with the Project Selector's power-on list
-- (docs/controls.md, "Projects"). Pure dofile-and-relay: the row itself is
-- drawn by the S61 side, not this script; the only mpc.* action it ever
-- leads to is the existing RPC_OP_OPEN_PROJECT -> mpc.project.Load(path)
-- above (resolve_project_path falls back to resolve_folder_path, which reads
-- this same file by row position once that row is picked).
function mpc_adapter:poll_folder_file()
    return dofile_table(FOLDER_LUA_PATH)
end

-- memory.lua: { need_mb, free_mb } (helper/instruments.c check_project,
-- driven by its 's' command -- same queue). Written once a folder.lua
-- project pick may not fit in memory (docs/controls.md, "Projects": "it
-- shows both numbers, and you choose Go back or Open it anyway"). Exposed as
-- a reader only: the warning itself is the S61's own screen, not this
-- script's, and "Open it anyway" is the same RPC_OP_OPEN_PROJECT path as any
-- other pick, with no separate mpc.* action here.
function mpc_adapter:poll_memory_file()
    return dofile_table(MEMORY_LUA_PATH)
end

-- Single press-and-release of a real control-surface button (api-reference.md's
-- button kind has its own Press(): "Single press and release", distinct from
-- the Hold/Release pair dispatch_nav_button uses for a real, held physical
-- key). Used below for a list-navigation step this script decides on its own,
-- not one relayed from an actual key event.
local function tap_surface_button(surface, name)
    if not is_obj(surface) then
        return false
    end
    local press_fn = safe_field(safe_field(surface, name), "Press")
    if not is_callable(press_fn) then
        return false
    end
    pcall(press_fn)
    return true
end

-- The MPC's own Load-effect popup (mpc.ui.popups; "Insert Effects List" in
-- engineMode.CurrentPopup's name list) is open over the pad/keygroup INSERTS
-- page (inserts.lua window = true). Steps it to the row "before" (helper/
-- effects.c before_rack) with cursorDown taps, then confirms: the popup opens
-- with its first row marked, so counting taps from there reaches that row
-- deterministically, and `named` (the row's own filename, read off the MPC's
-- screen by wave.c is_our_file) is the ground truth that confirms arrival.
local function dispatch_pad_insert_window(self, inserts)
    if inserts.named == true then
        local popups = safe_field(safe_field(self.mpc, "ui"), "popups")
        local get_buttons = safe_field(popups, "GetButtons")
        local push_fn = safe_field(popups, "PushButton")
        if not is_callable(get_buttons) or not is_callable(push_fn) then
            return false
        end
        local ok, buttons = pcall(get_buttons)
        if not ok or type(buttons) ~= "table" or #buttons == 0 then
            return false
        end
        -- The popup's own wording for "accept the marked row" is not fixed by
        -- the SDK; match any button whose name says so and fall back to the
        -- first (GetButtons lists only what is actually available here).
        local target = buttons[1]
        for _, name in ipairs(buttons) do
            if type(name) == "string" and string.find(string.lower(name), "load", 1, true) then
                target = name
                break
            end
        end
        pcall(push_fn, target)
        self.pad_window_nav = nil
        return true
    end
    local before = inserts.before
    if type(before) ~= "number" or before < 0 then
        return false
    end
    local nav = self.pad_window_nav
    if nav == nil then
        nav = { sent = 0 }
        self.pad_window_nav = nav
    end
    if nav.sent >= before then
        return false -- at the target row already; wait for `named` to catch up
    end
    local handled = tap_surface_button(safe_field(self.mpc, "controlSurface"), "cursorDown")
    if handled then
        nav.sent = nav.sent + 1
    end
    return handled
end

-- The Pad Mixer's Effects tab (inserts.lua column = 0-7, helper/wave.c
-- mixer_column) is showing a different keygroup than
-- self.pad_mixer_target_keygroup, which whatever starts a keygroup effect
-- load sets before the MPC opens its own Pad Mixer (not yet wired to
-- anything -- see this agent's report). Steps one column per tick with a real
-- cursorLeft/cursorRight tap; the next tick's freshly-read column (from the
-- MPC's own screen) confirms whether it landed before stepping again.
local function dispatch_pad_mixer_column(self, current_column)
    local target = self.pad_mixer_target_keygroup
    if target == nil or target == current_column then
        self.pad_mixer_target_keygroup = nil
        return false
    end
    local name = target > current_column and "cursorRight" or "cursorLeft"
    return tap_surface_button(safe_field(self.mpc, "controlSurface"), name)
end

-- inserts.lua: { page, on, all, window, named, before, total [, column, every] }
-- (helper/effects.c tell_pad, helper/wave.h PAD_*). window/column/every are
-- the three states this script must act on for real, per docs.md's keygroup
-- insert-effects automation; page/on/all describe the plain INSERTS page's
-- own switches, relayed to the S61's screen elsewhere (helper/app/
-- app_pages_sound.c), not this function's job. every = true: the Keygroup
-- field is on All, so one load reaches every keygroup identically and no
-- column needs to match.
function mpc_adapter:poll_pad_insert_nav()
    local inserts = dofile_table(EFFECTS_INSERTS_PATH)
    if inserts == nil then
        self.pad_window_nav = nil
        return false
    end
    if inserts.window == true then
        return dispatch_pad_insert_window(self, inserts)
    end
    self.pad_window_nav = nil
    if inserts.column ~= nil and inserts.every ~= true then
        return dispatch_pad_mixer_column(self, inserts.column)
    end
    return false
end

-- sound.lua: { ok, legacy [, points], [N] = { ... }, ..., inserts = { [pad] =
-- { used, on, enabled }, ... } } (helper/effects.c tell_sound). A pad/keygroup
-- entry with low/high fields is a keygroup (helper/effects.c put_sound,
-- is_keygroup). This script does not yet derive any mpc.* action from it on
-- its own; exposed as a reader so whatever sets
-- self.pad_mixer_target_keygroup can tell pads from keygroups.
function mpc_adapter:read_sound_state()
    return dofile_table(EFFECTS_SOUND_PATH)
end

-- pages.lua: { name, pages = { { name, button, place }, ... } } (helper/
-- effects.c tell_pages) and strips.lua: { [names of the Track Mixer's
-- Effects-tab columns] } (helper/effects.c tell_strips). Both describe what
-- the MPC's own screen currently shows for the Sound-Settings page's FX view;
-- exposed as readers for that page's own relay to the S61 hardware
-- (helper/app/app_pages_sound.c) rather than duplicated here.
function mpc_adapter:read_pages_state()
    return dofile_table(EFFECTS_PAGES_PATH)
end

function mpc_adapter:read_strips_state()
    return dofile_table(EFFECTS_STRIPS_PATH)
end

-- Runs every helper/effects.c + helper/instruments.c file-bridge poll for one
-- HandleTimer tick. Called alongside run_pending_jobs, never from
-- HandleMIDICC/HandleMIDISysex (same rule as the FX-chain bridge above).
function mpc_adapter:poll_effects_files()
    local did_work = false
    if self:poll_instrument_path_job() then
        did_work = true
    end
    if self:poll_instrument_sample_job() then
        did_work = true
    end
    if self:poll_pad_insert_nav() then
        did_work = true
    end
    return did_work
end

-- ---------------------------------------------------------------------------
-- Sequences file bridge (helper/sequences.c): SEQUENCES round trip.
-- sequences.c has no mpc.* access; it scrapes the MPC's Next Sequence and
-- Song screens and writes sequences.lua under EFFECTS_FOLDER for the script
-- to turn into the real MSG_STATE_SONG push that build_song_payload above
-- cannot produce on its own (mpc.song has only mutators, no getter for step
-- data -- see its own comment). Polled once per HandleTimer tick, same
-- dofile-safe/dedup-by-last-value rules as the Effects/Instruments bridge
-- above. Also advances the sequence-tools job (see the "Sequence tools RPC"
-- section above) with each tick's freshly read screen.
--
-- MSG_STATE_SEQUENCE is deliberately NOT fed from here: app_feed_sequence
-- rejects a USED sequence with no name (app_feed.c), and sequences.c can
-- only tell two sequence names apart by comparing their pixels -- it never
-- recovers the text itself (helper/sequences.c sequences_name's `struct
-- name_picture` is a raster, not a string) -- so this bridge could never
-- satisfy that check. Names reach the S61's own screens already, through
-- helper/levels.c's separate sink_emit_name/EFFECTS_SEQUENCES path.
-- ---------------------------------------------------------------------------
local SEQUENCES_LUA_PATH = "/tmp/s61fx/sequences.lua" -- helper/sequences.c sequences_write

-- sequences.lua's `rows`/`pads` are flat arrays (5 and 4 numbers per row/pad;
-- see sequences_write), not arrays of tables: group them back into records.
local function grouped(flat, width)
    local rows = {}
    if type(flat) ~= "table" then
        return rows
    end
    for i = 1, #flat - width + 1, width do
        local row = {}
        for k = 1, width do
            row[k] = flat[i + k - 1]
        end
        rows[#rows + 1] = row
    end
    return rows
end

-- The Song screen's rows are song steps: number (the step, from 1), sequence
-- (1-based), repeats (0 = HOLD, which MSG_STATE_SONG cannot represent -- see
-- below). Only safe to send when the whole song is in view from step 1
-- (view.finish is the row after the last step, per sequences.h) with no gap:
-- the screen shows 8 rows at a time, scrolled to wherever the MPC marks, so
-- a partial window could be any steps at all.
local function song_steps_from_view(view)
    if not is_obj(view) or view.screen ~= "song" or type(view.finish) ~= "number"
        or view.finish < 2 or view.finish > mpc_adapter.SONG_STEPS_MAX + 1
    then
        return nil
    end
    local steps = {}
    for _, row in ipairs(grouped(view.rows, 5)) do
        local number, sequence, repeats = row[1], row[2], row[3]
        if type(number) == "number" and number >= 1 and number < view.finish then
            if type(repeats) ~= "number" or repeats < mpc_adapter.SONG_REPEAT_MIN
                or repeats > mpc_adapter.SONG_REPEAT_MAX or type(sequence) ~= "number"
                or sequence < 1 or sequence - 1 > mpc_adapter.SONG_SEQUENCE_MAX
            then
                return nil -- a HOLD step, or a field the screen could not read: skip the whole send
            end
            steps[number] = { sequence_index = sequence - 1, repeat_count = repeats }
        end
    end
    for number = 1, view.finish - 1 do
        if steps[number] == nil then
            return nil -- the window does not actually start at step 1, or has a gap
        end
    end
    return steps, view.finish - 1
end

-- MSG_STATE_SONG: step_count, then that many (sequence_index, repeat_count) records.
function mpc_adapter:build_sequences_song_payload(view)
    local steps, step_count = song_steps_from_view(view)
    if steps == nil then
        return nil
    end
    local parts = { string_char(step_count) }
    for number = 1, step_count do
        local step = steps[number]
        parts[#parts + 1] = string_char(clamp_int(step.sequence_index, 0, 255))
            .. string_char(clamp_int(step.repeat_count, 0, 255))
    end
    return table.concat(parts)
end

-- Reads sequences.lua once per tick, pushes MSG_STATE_SONG when the Song
-- screen gives a complete, unambiguous view of it, and advances any
-- in-progress sequence-tools job (RPC_OP_SEQUENCE_TRANSPOSE) with this
-- tick's screen -- the job still needs to be driven even on a tick where
-- sequences.lua is missing or mid-rename, so it is passed nil rather than
-- skipped.
function mpc_adapter:poll_sequences_file()
    local view = dofile_table(SEQUENCES_LUA_PATH)
    local did_work = advance_sequence_tool_job(self, view)
    if advance_sequence_action_job(self) then
        did_work = true
    end
    local payload = self:build_sequences_song_payload(view)
    if payload ~= nil and payload ~= self.last_sequences_song_payload then
        if self.transport:send(protocol.MSG_STATE_SONG, payload) then
            self.last_sequences_song_payload = payload
            did_work = true
        end
    end
    return did_work
end

-- ---------------------------------------------------------------------------
-- Notes/Play file bridge (helper/notes.c): TRACK_FILE/NOTES_FILE/PLAY_FILE
-- round trip. notes.c has no mpc.* access; it reads the file the MPC saves a
-- track to (mpc.project.SaveTrack) and writes NOTES_FILE/PLAY_FILE as Lua
-- source for the script, the same split as the FX-chain and Effects/
-- Instruments bridges above. helper/effects.h's single-letter command queue
-- that asks notes.c for this ('W a b', see effects_command) has no caller
-- anywhere in helper/ yet (app_backend_request_effects_slot/app_backend_nav
-- are unused, same gap the Effects/Instruments bridge documents for its own
-- commands) -- see this agent's report. Until that is wired, NOTES_FILE is
-- never produced on real hardware; poll_notes_track_snapshot below keeps
-- TRACK_FILE fresh regardless, so the read succeeds the moment it is.
--
-- MSG_STATE_NOTE (app_pages_arrange_set_note) holds exactly one note -- the
-- one at the Notes page's own cursor, not a stream of a clip's whole note
-- list -- and nothing in protocol/layouts.toml yet tells this script which
-- note that is. So this does not invent a note-selection RPC; it exposes
-- the decoded clip/track data as readers, the same as read_sound_state/
-- read_pages_state/read_strips_state above, for whatever adds that signal.
-- ---------------------------------------------------------------------------
local NOTES_TRACK_PATH = "/tmp/s61fx/track"     -- helper/notes.h TRACK_FILE
local NOTES_LUA_PATH = "/tmp/s61fx/notes.lua"   -- helper/notes.h NOTES_FILE
local PLAY_LUA_PATH = "/tmp/s61fx/play.lua"     -- helper/notes.h PLAY_FILE

-- Keeps TRACK_FILE a fresh snapshot of the current track, so a 'W' command
-- (once one exists) always finds one. Re-saves only when the track itself
-- changed, not every tick: SaveTrack is real I/O on the MPC's own engine.
function mpc_adapter:poll_notes_track_snapshot()
    local track_name = resolve_current_track_name(self.mpc)
    if track_name == nil or track_name == self.last_notes_track_name then
        return false
    end
    if not save_current_track_to(self.mpc, "SaveTrack", NOTES_TRACK_PATH) then
        return false
    end
    self.last_notes_track_name = track_name
    return true
end

-- notes.lua: { type, pads = { ... }, names = { index, text, ... },
-- clips = { { key, from, to, loopFrom, loopTo, beats, beat,
-- notes = { time, note, velocity, length, probability, ratchet, modifiers,
-- ... }, automation = { ... }, others }, ... } } (helper/notes.c
-- notes_put_program/put_clip). See the section comment above for why this is
-- a reader, not yet a push: reused once a note-selection signal exists.
function mpc_adapter:read_notes_state()
    return dofile_table(NOTES_LUA_PATH)
end

-- play.lua: { drum, clips = { { row, sequence, from, to, loopFrom, loopTo,
-- count, notes = { time, note, length, ... } }, ... } } (helper/notes.c
-- notes_play/put_played): every clip of the current track, for whatever
-- follows the playhead to light up keys as notes sound. That scheduling
-- (matching notes to the playhead's position in real time) is UI logic this
-- adapter does not hold -- see the file's own header -- so this, too, is a
-- reader rather than a reimplementation of baseline's keyLights engine.
-- Note: PLAY_FILE is actually produced by effects.c's own instrument-read
-- path (its "track.xty" snapshot, read_track/tell_pages), not by
-- poll_notes_track_snapshot's TRACK_FILE; it needs the Effects/Instruments
-- bridge's 'V' command wired, not a 'W' one.
function mpc_adapter:read_play_state()
    return dofile_table(PLAY_LUA_PATH)
end

-- Runs every helper/notes.c file-bridge poll for one HandleTimer tick.
-- Called alongside poll_effects_files/poll_sequences_file, never from
-- HandleMIDICC/HandleMIDISysex (same rule as the bridges above).
function mpc_adapter:poll_notes_files()
    return self:poll_notes_track_snapshot()
end

function mpc_adapter:send_swallow_state(active)
    return self.transport:send(protocol.MSG_STATE_SWALLOW_KEYS, string_char(active and 1 or 0))
end

-- Starts swallowing keys once no key is currently held, so a key already in
-- flight is not cut off mid-note. Call every tick while self.swallow_pending.
function mpc_adapter:apply_pending_swallow()
    if not self.swallow_pending then
        return false
    end
    local key_swallow = self.key_swallow
    if not is_obj(key_swallow) then
        return false
    end
    local held_fn = safe_field(key_swallow, "HeldKeyCount")
    local held_count = 0
    if is_callable(held_fn) then
        local ok, val = pcall(held_fn)
        if ok and type(val) == "number" then
            held_count = val
        end
    end
    if held_count > 0 then
        return false
    end
    local swallow_fn = safe_field(key_swallow, "SwallowKeys")
    if not is_callable(swallow_fn) then
        return false
    end
    pcall(swallow_fn, true)
    self.swallow_pending = false
    self:send_swallow_state(true)
    return true
end

function mpc_adapter:run_pending_jobs()
    local did_work = false
    if self.swallow_pending then
        did_work = self:apply_pending_swallow()
    end
    local job = self.pending_project_job
    if job == nil then
        return did_work
    end
    self.pending_project_job = nil
    local job_ran = execute_effects_rpc(self.mpc, job.op, job.arg_a, job.arg_b)
    return did_work or job_ran
end

function mpc_adapter.new(transport_inst, mpc_api, clip_aperture, key_swallow)
    assert(type(transport_inst) == "table", "transport_inst must be a table")
    assert(type(transport_inst.send) == "function", "transport_inst.send required")
    assert(type(transport_inst.on_message) == "function", "transport_inst.on_message required")
    assert(is_obj(mpc_api), "mpc_api must be a table or userdata")

    local instance = setmetatable({
        transport = transport_inst,
        mpc = mpc_api,
        clip_aperture = clip_aperture,
        key_swallow = key_swallow,
        swallow_pending = false,
        mixer_first_track = 0,
        options = {},
        shift_held = false,
        arp_enabled = false,
        cached_scale = nil,
        scale_loaded = false,
        strip_roll_active = false,
        strip_fader = { armed = false, picked_up = false, target_u7 = nil, last_raw = nil },
        last_touched_param = nil,
        defer_project_rpc = false,
        pending_project_job = nil,
        last_effects_rpc = nil,
        last_transport_payload = nil,
        last_track_payload = nil,
        last_track_meta_payload = nil,
        last_mixer_payload = nil,
        last_qlink_payloads = {},
        last_timeline_payload = nil,
        last_sequence_payload = nil,
        last_song_payload = nil,
        last_sound_knob_payloads = {},
        last_clip_payloads = {},
        last_key_lights_payload = nil,
        last_engine_mode_payload = nil,
        last_popup_buttons_payload = nil,
        last_popup_button_names = nil,
        last_path_job = nil,
        last_sample_job = nil,
        pad_window_nav = nil,
        pad_mixer_target_keygroup = nil,
        sequence_tool_job = nil,
        sequence_action_job = nil,
        song_step_pending = nil,
        pending_tap = nil,
        last_sequences_song_payload = nil,
        last_notes_track_name = nil,
        last_notes_source = nil,
        last_play_source = nil,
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
    local seq = safe_field(self.mpc, "sequencer")
    if not is_obj(seq) then
        return nil, "missing_sequencer"
    end

    local flags = 0
    if read_value(safe_field(seq, "Playing"), false) then
        flags = flags | mpc_adapter.FLAG_PLAYING
    end
    if read_value(safe_field(seq, "RecordState"), 0) ~= 0 then
        flags = flags | mpc_adapter.FLAG_RECORDING
    end
    if read_value(safe_field(seq, "OverdubState"), 0) ~= 0 then
        flags = flags | mpc_adapter.FLAG_OVERDUB
    end
    if read_value(safe_field(seq, "Loop"), false) then
        flags = flags | mpc_adapter.FLAG_LOOP
    end
    if read_value(safe_field(seq, "MetronomeEnabled"), false) then
        flags = flags | mpc_adapter.FLAG_METRONOME
    end

    local bpm = 120.0
    local get_bpm = safe_field(seq, "GetBPM")
    if is_callable(get_bpm) then
        local ok_bpm, val_bpm = pcall(get_bpm)
        if ok_bpm and type(val_bpm) == "number" then
            bpm = val_bpm
        end
    end
    local bpm_x100 = clamp_int(math.floor(bpm * 100 + 0.5), 0, mpc_adapter.BPM_X100_MAX)
    local ticks = 0
    local get_pos = safe_field(seq, "PlayheadPosition")
    if is_callable(get_pos) then
        local ok_pos, val_pos = pcall(get_pos)
        if ok_pos and type(val_pos) == "number" then
            ticks = val_pos
        end
    end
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
    local tracks = safe_field(self.mpc, "tracks")
    local current = safe_field(tracks, "currentTrack")
    if not is_obj(current) then
        return nil, "missing_current_track"
    end
    local track_index = clamp_int(read_value(safe_field(current, "Index"), 0), 0, 255)
    local resolved = resolve_track(self.mpc, track_index)
    local source = is_obj(resolved) and resolved or current
    local flags = read_track_flags(source)
    local vol_u8 = norm_float_to_u7(read_value(safe_field(source, "Volume"), 0.0), 0.0)
    local pan_u8 = norm_float_to_u7(read_value(safe_field(source, "Pan"), 0.5), 0.5)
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
    local tracks = safe_field(self.mpc, "tracks")
    if not is_obj(tracks) then
        return nil, "missing_tracks"
    end
    local base_track = clamp_int(
        first_track ~= nil and first_track or self.mixer_first_track, 0, 255
    )
    local records = {}
    local track_count = 0

    for offset = 0, mpc_adapter.MIXER_TRACKS_MAX - 1 do
        local track = resolve_track(self.mpc, base_track + offset)
        if not is_obj(track) then
            break
        end
        local flags = read_track_flags(track)
        local vol_u8 = norm_float_to_u7(read_value(safe_field(track, "Volume"), 0.0), 0.0)
        local pan_u8 = norm_float_to_u7(read_value(safe_field(track, "Pan"), 0.5), 0.5)
        local monitor_u8 = read_track_monitor_u8(self.mpc, track)
        local send1_u8 = read_track_send_u7(track, 1) or 0
        local send2_u8 = read_track_send_u7(track, 2) or 0
        local send3_u8 = read_track_send_u7(track, 3) or 0
        local send4_u8 = read_track_send_u7(track, 4) or 0
        track_count = track_count + 1
        records[track_count] = string_char(
            flags, vol_u8, pan_u8, monitor_u8, send1_u8, send2_u8, send3_u8, send4_u8
        )
    end

    if track_count == 0 then
        local total_tracks = count_available_tracks(tracks)
        if total_tracks == 0 and is_obj(safe_field(tracks, "normalTracks")) then
            return string_char(0, 0), nil
        end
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
    local surface = safe_field(self.mpc, "controlSurface")
    local qlinks = safe_field(surface, "qlinks")
    if not is_obj(qlinks) then
        return nil, "missing_qlinks"
    end
    local qlink = safe_field(qlinks, idx)
    if not is_obj(qlink) then
        return nil, "missing_qlink"
    end

    local raw_val, has_val = read_number_field(qlink, { "value", "Value" }, 0)
    local get_val = safe_field(qlink, "GetValue")
    if not has_val and is_callable(get_val) then
        local ok_val, fetched = pcall(get_val)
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
    local qval_node = safe_field(qlink, "Value")
    local qval_inner = read_value(qval_node, nil)
    if type(safe_field(qlink, "value")) ~= "number"
        and is_obj(qval_node)
        and type(qval_inner) == "number"
        and math.type(qval_inner) == "float"
        and qval_inner >= 0.0
        and qval_inner <= 1.0
    then
        value_u8 = norm_float_to_u7(qval_inner, 0.0)
    else
        value_u8 = clamp_int(math.floor(raw_val + 0.5), 0, 127)
    end

    local payload = string_char(idx, value_u8, #name) .. name
    return payload, nil
end

local function read_qlink_bar(mpc_api, target_name)
    local surface = safe_field(mpc_api, "controlSurface")
    local qlinks = safe_field(surface, "qlinks")
    if not is_obj(qlinks) then
        return nil
    end
    for idx = 0, mpc_adapter.QLINK_INDEX_MAX do
        local ql = safe_field(qlinks, idx)
        if is_obj(ql) then
            local name = read_string_field(ql, { "TargetName", "Name", "name" }, 64)
            if name == target_name then
                local txt = read_string_field(ql, { "DisplayValue", "ValueText" }, 32)
                local parsed = tonumber(string.match(txt, "^(%d+)"))
                if parsed ~= nil then
                    return parsed
                end
                local num, has_num = read_number_field(ql, { "Value", "value" }, 0)
                if has_num then
                    return num
                end
            end
        end
    end
    return nil
end

-- Only song length has a real bar-granularity source (GetEndOrLoop, in pulses).
-- Playhead, loop, and punch bars have no real mpc.* read at all: the MPC SDK's
-- qlink display text is not a documented member either, so it can never back
-- them. That display data comes from a framebuffer scrape, not Lua. Those four
-- pairs therefore stay at clamp defaults (never jump, never invented).
function mpc_adapter:build_timeline_payload()
    local seq = safe_field(self.mpc, "sequencer")
    if not is_obj(seq) then
        return nil, "missing_sequencer"
    end

    local song_len_raw, has_len = read_number_field(
        seq, { "SongLengthBars", "SongLength", "LengthBars", "BarCount" }, 1
    )
    if not has_len then
        local ql_len = read_qlink_bar(self.mpc, "SEQUENCE LENGTH")
        if ql_len ~= nil then
            song_len_raw, has_len = ql_len, true
        else
            local end_fn = safe_field(seq, "GetEndOrLoop")
            if is_callable(end_fn) then
                local ok_e, pulses = pcall(end_fn)
                if ok_e and type(pulses) == "number" and pulses > 0 then
                    song_len_raw = math.max(1, math.floor(pulses / 3840 + 0.5))
                    has_len = true
                end
            end
        end
    end
    if not has_len then
        return nil, "missing_timeline"
    end

    local flags = 0
    if read_bool_field(seq, { "Loop" }, false) then
        flags = flags | mpc_adapter.TIMELINE_FLAG_LOOP
    end
    local song_len = clamp_int(song_len_raw, 1, 0xFFFF)
    local playhead = 1
    local loop_start = 1
    local loop_end = song_len
    local punch_in = 1
    local punch_out = song_len
    return string_char(flags)
        .. encode_u16_le(song_len) .. encode_u16_le(playhead)
        .. encode_u16_le(loop_start) .. encode_u16_le(loop_end)
        .. encode_u16_le(punch_in) .. encode_u16_le(punch_out), nil
end

-- Sets the sequence's punch points through the real write-only API
-- (mpc.sequencer.recorderProperties has no getter at all, by design: that
-- display data comes from a framebuffer scrape, not Lua). bar is 1-based;
-- beat and pulse are fixed at the start of the bar.
function mpc_adapter:set_punch_points(punch_in_bar, punch_out_bar, enabled)
    local seq = safe_field(self.mpc, "sequencer")
    local recorder = safe_field(seq, "recorderProperties")
    if not is_obj(recorder) then
        return false
    end
    local set_start = safe_field(recorder, "SetPunchInStartBBP")
    local set_end = safe_field(recorder, "SetPunchInEndBBP")
    local enable_fn = safe_field(recorder, "EnablePunchIn")
    if not (is_callable(set_start) and is_callable(set_end) and is_callable(enable_fn)) then
        return false
    end
    pcall(set_start, clamp_int(punch_in_bar, 1, 0xFFFF), 0, 0)
    pcall(set_end, clamp_int(punch_out_bar, 1, 0xFFFF), 0, 0)
    pcall(enable_fn, enabled and true or false)
    return true
end

-- mpc.currentSequence (top-level, not mpc.sequencer.currentSequence and not
-- mpc.sequences -- neither exists) only exposes GetBPM/SetBPM/SetCurrentSequence
-- /events: no Index/Name/BarCount/Used/Active. That display data comes from a
-- framebuffer scrape, not Lua.
local function resolve_active_sequence(mpc_api)
    local cur_seq = safe_field(mpc_api, "currentSequence")
    if is_obj(cur_seq) then
        return cur_seq
    end
    return nil
end

function mpc_adapter:build_sequence_payload()
    local current_seq = resolve_active_sequence(self.mpc)
    if not is_obj(current_seq) then
        return nil, "missing_sequence"
    end

    local seq_index, has_index = read_number_field(current_seq, { "Index", "index" }, 0)
    local bar_count, has_bar_count = read_number_field(
        current_seq, { "BarCount", "Bars", "Length", "bar_count" }, 0
    )
    local name, has_name = read_string_field(
        current_seq, { "Name", "name" }, mpc_adapter.SEQUENCE_NAME_BYTES_MAX
    )
    local used, has_used = read_bool_field(current_seq, { "Used", "used" }, false)
    local active, has_active = read_bool_field(current_seq, { "Active", "active" }, false)
    if not (has_index or has_bar_count or has_name or has_used or has_active) then
        return nil, "missing_sequence_meta"
    end

    local flags = 0
    if used then
        flags = flags | mpc_adapter.SEQUENCE_FLAG_USED
    end
    if active then
        flags = flags | mpc_adapter.SEQUENCE_FLAG_ACTIVE
    end

    local payload = string_char(clamp_int(seq_index, 0, 255), flags)
        .. encode_u16_le(clamp_int(bar_count, 0, 0xFFFF))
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

-- bank_kind / bank_index for MSG_STATE_TRACK_META: normal tracks (index <
-- normalTracks.Count) are NORMAL, at their own position; master-section tracks are
-- classified by their real Type (TRACK_BANK_KIND_BY_TYPE above) and numbered by
-- rank among same-type master tracks (e.g. the second "Send" track is bank_index
-- 1), matching how docs/controls.md, "Mixer" numbers "Returns 1-4" -- there is no
-- real mpc.* field that reports this grouping directly.
local function track_bank_info(tracks, idx)
    local normal_count = clamp_int(
        read_value(safe_field(safe_field(tracks, "normalTracks"), "Count"), 0), 0, 255
    )
    if idx < normal_count then
        return layouts.track_bank_kind.NORMAL, idx
    end

    local masters = safe_field(tracks, "masterTracks")
    local master_index = idx - normal_count
    local master_type = read_string_field(safe_field(masters, master_index), { "Type" }, 32)
    local kind = TRACK_BANK_KIND_BY_TYPE[master_type]
    if kind == nil then
        return layouts.track_bank_kind.NORMAL, master_index
    end

    local rank = 0
    for i = 0, master_index - 1 do
        if read_string_field(safe_field(masters, i), { "Type" }, 32) == master_type then
            rank = rank + 1
        end
    end
    return kind, rank
end

function mpc_adapter:build_track_meta_payload(track_index)
    local tracks = safe_field(self.mpc, "tracks")
    if not is_obj(tracks) then
        return nil, "missing_tracks"
    end
    local cur = safe_field(tracks, "currentTrack")
    local idx = track_index
    if idx == nil then
        if not is_obj(cur) then
            return nil, "missing_current_track"
        end
        idx = clamp_int(read_value(safe_field(cur, "Index"), 0), 0, 255)
    elseif type(idx) ~= "number" or idx < 0 or idx > 255 then
        return nil, "bad_track_index"
    else
        idx = math.floor(idx)
    end

    local resolved = resolve_track(self.mpc, idx)
    local source = is_obj(resolved) and resolved or cur
    if not is_obj(source) then
        return nil, "missing_track"
    end

    local color_val, has_color = read_number_field(source, { "Colour", "Color" }, 0)
    local max_len = mpc_adapter.TRACK_META_PSTRING_MAX
    local type_name, has_type = read_string_field(source, { "Type" }, max_len)
    if not has_type then
        local type_num, has_type_num = read_number_field(source, { "Type" }, 0)
        if has_type_num then
            type_name = string.sub(tostring(type_num), 1, max_len)
            has_type = true
        end
    end
    local preset_name, has_preset = read_string_field(
        source, { "PluginPresetName", "PresetName", "Preset" }, max_len
    )
    if not (has_color or has_type or has_preset) then
        return nil, "missing_track_meta"
    end

    local bank_kind, bank_index = track_bank_info(tracks, idx)
    local total_track_count = clamp_int(count_available_tracks(tracks), 0, 255)

    local color_r, color_g, color_b = decode_rgb24(color_val)
    local payload = string_char(
            idx, color_r, color_g, color_b, bank_kind, bank_index, total_track_count, #type_name
        )
        .. type_name
        .. string_char(#preset_name)
        .. preset_name
    return payload, nil
end

function mpc_adapter:build_clip_payload(col, row)
    if type(col) ~= "number" or type(row) ~= "number" then
        return nil, "bad_clip_coord"
    end
    local col_i = math.floor(col)
    local row_i = math.floor(row)
    if col_i < 0 or col_i >= mpc_adapter.CLIP_COLS_MAX
        or row_i < 0 or row_i >= mpc_adapter.CLIP_ROWS_MAX
    then
        return nil, "bad_clip_coord"
    end
    local aperture = self.clip_aperture
    local props = safe_field(aperture, "clipProperties")
    if not is_obj(props) then
        return nil, "missing_clip_properties"
    end
    local col_tbl = safe_field(props, col_i)
    if not is_obj(col_tbl) then
        return nil, "missing_clip"
    end
    local clip = safe_field(col_tbl, row_i)
    if not is_obj(clip) then
        return nil, "missing_clip"
    end

    local state_str, has_state_str = read_string_field(clip, { "State", "state", "PlayState" }, 1)
    local state_char = 0
    local has_state = false
    if has_state_str and #state_str > 0 then
        state_char = string_byte(state_str, 1)
        has_state = true
    else
        local state_num, has_state_num = read_number_field(
            clip, { "State", "state", "PlayState" }, 0
        )
        if has_state_num then
            state_char = clamp_int(state_num, 0, 255)
            has_state = true
        end
    end
    local color_val, has_color = read_number_field(
        clip, { "Colour", "Color", "colour", "color" }, 0
    )
    local name, has_name = read_string_field(
        clip, { "Name", "name" }, mpc_adapter.CLIP_NAME_BYTES_MAX
    )
    if not (has_state or has_color or has_name) then
        return nil, "missing_clip_state"
    end

    local color_r, color_g, color_b = decode_rgb24(color_val)
    local payload = string_char(col_i, row_i, state_char, color_r, color_g, color_b, #name)
        .. name
    return payload, nil
end

local NI_BUTTON_COLORS = {
    { 255, 0, 0 }, { 255, 60, 0 }, { 255, 120, 0 }, { 255, 180, 0 },
    { 255, 255, 0 }, { 128, 255, 0 }, { 0, 255, 0 }, { 0, 255, 128 },
    { 0, 255, 255 }, { 0, 160, 255 }, { 0, 0, 255 }, { 96, 0, 255 },
    { 150, 0, 255 }, { 200, 0, 255 }, { 255, 0, 255 }, { 255, 0, 128 },
}

local function clip_matrix_rows(matrix)
    local get_rows = safe_field(matrix, "GetRows")
    if is_callable(get_rows) then
        local ok, n = pcall(get_rows)
        if ok and type(n) == "number" and n > 0 then
            return math.floor(n)
        end
    end
    return nil
end

local function clip_matrix_columns(matrix)
    local get_cols = safe_field(matrix, "GetColumns")
    if is_callable(get_cols) then
        local ok, n = pcall(get_cols)
        if ok and type(n) == "number" and n > 0 then
            return math.floor(n)
        end
    end
    return nil
end

-- docs/controls.md, "Clip tools": "Duplicate clip: copy it to the next empty slot
-- of the track." Search forward from the source row, wrapping once, for the first
-- row in the same track with no clip (mpc.clipMatrix.HasClip).
local function find_next_empty_clip_row(matrix, track_index, source_row, rows_count)
    local has_clip = safe_field(matrix, "HasClip")
    if not is_callable(has_clip) then
        return nil
    end
    for step = 1, rows_count do
        local row = (source_row + step) % rows_count
        local ok, occupied = pcall(has_clip, track_index, row)
        if ok and not occupied then
            return row
        end
    end
    return nil
end

-- docs/controls.md, "Clip tools": "Duplicate row: copy all clips of the row to the
-- next empty row." A row is empty when no track has a clip in it.
local function find_next_empty_row(matrix, source_row, rows_count, cols_count)
    local has_clip = safe_field(matrix, "HasClip")
    if not is_callable(has_clip) then
        return nil
    end
    for step = 1, rows_count do
        local row = (source_row + step) % rows_count
        local any_clip = false
        for col = 0, cols_count - 1 do
            local ok, occupied = pcall(has_clip, col, row)
            if ok and occupied then
                any_clip = true
                break
            end
        end
        if not any_clip then
            return row
        end
    end
    return nil
end

-- MSG_CMD_CLIP_TOOL (0x36): docs/controls.md, "Clips", "Clip tools". Every op maps
-- to a real mpc.clipMatrix / mpc.engineMode function confirmed in the mpc-sdk
-- skill's api-reference.md; RENAME_ROW has no real API at all (no SetRowName or
-- equivalent exists anywhere in that reference -- rows only carry a colour) and is
-- left a flagged no-op rather than guessing one.
local function clip_tool_duplicate_clip(matrix, track_index, row_index)
    local copy_fn = safe_field(matrix, "CopyClip")
    local rows = clip_matrix_rows(matrix)
    if not is_callable(copy_fn) or rows == nil then
        return false
    end
    local dest_row = find_next_empty_clip_row(matrix, track_index, row_index, rows)
    if dest_row == nil then
        return false
    end
    pcall(copy_fn, track_index, row_index, track_index, dest_row)
    return true
end

local function clip_tool_duplicate_row(matrix, row_index)
    local copy_row_fn = safe_field(matrix, "CopyRow")
    local rows = clip_matrix_rows(matrix)
    local cols = clip_matrix_columns(matrix)
    if not is_callable(copy_row_fn) or rows == nil or cols == nil then
        return false
    end
    local dest_row = find_next_empty_row(matrix, row_index, rows, cols)
    if dest_row == nil then
        return false
    end
    pcall(copy_row_fn, row_index, dest_row)
    return true
end

local function clip_tool_rename_clip(matrix, track_index, row_index, name)
    local set_name_fn = safe_field(matrix, "SetClipName")
    if not is_callable(set_name_fn) then
        return false
    end
    pcall(set_name_fn, track_index, row_index, name)
    return true
end

-- No-op: docs/controls.md lists "Name" for rows too, but api-reference.md's
-- mpc.clipMatrix has no row-name setter or getter anywhere -- rows only carry a
-- colour (SetRowColour). Flagged rather than guessing a nonexistent API.
local function clip_tool_rename_row()
    return false
end

local function clip_tool_loop_length(matrix, track_index, row_index, arg_a)
    local set_loop_fn = safe_field(matrix, "SetClipLoopEnd")
    if not is_callable(set_loop_fn) then
        return false
    end
    pcall(set_loop_fn, track_index, row_index, arg_a)
    return true
end

-- "Clip Settings" is a real popup name (api-reference.md, "Mode and popup names");
-- select the clip first so the popup opens for the right one.
local function clip_tool_clip_settings(mpc_api, matrix, track_index, row_index)
    local engine_mode = safe_field(mpc_api, "engineMode")
    local req_fn = safe_field(engine_mode, "RequestModeChange")
    if not is_callable(req_fn) then
        return false
    end
    local select_fn = safe_field(matrix, "SelectClip")
    if is_callable(select_fn) then
        pcall(select_fn, track_index, row_index)
    end
    pcall(req_fn, "Clip Settings")
    return true
end

local function clip_tool_delete_clip(matrix, track_index, row_index)
    local delete_fn = safe_field(matrix, "DeleteClip")
    if not is_callable(delete_fn) then
        return false
    end
    pcall(delete_fn, track_index, row_index)
    return true
end

local function clip_tool_delete_row(matrix, row_index)
    local delete_row_fn = safe_field(matrix, "DeleteRow")
    if not is_callable(delete_row_fn) then
        return false
    end
    pcall(delete_row_fn, row_index)
    return true
end

local function clip_tool_new_row_from_playing(matrix, row_index)
    local insert_fn = safe_field(matrix, "InsertRowAndCapture")
    if not is_callable(insert_fn) then
        return false
    end
    pcall(insert_fn, row_index)
    return true
end

-- TriggerArrangeTrack takes a track index, not a row: select the row first so it
-- is the one whose per-track clips get triggered into arrangement.
local function clip_tool_row_into_arrangement(matrix, row_index)
    local trigger_fn = safe_field(matrix, "TriggerArrangeTrack")
    local cols = clip_matrix_columns(matrix)
    if not is_callable(trigger_fn) or cols == nil then
        return false
    end
    local select_row_fn = safe_field(matrix, "SelectRow")
    if is_callable(select_row_fn) then
        pcall(select_row_fn, row_index)
    end
    for col = 0, cols - 1 do
        pcall(trigger_fn, col)
    end
    return true
end

-- arg_a indexes the same 16-colour NI_BUTTON_COLORS palette already used for
-- pad/key lighting; SetRowColour wants an argb integer, not an index.
local function clip_tool_row_color(matrix, row_index, arg_a)
    local set_colour_fn = safe_field(matrix, "SetRowColour")
    if not is_callable(set_colour_fn) then
        return false
    end
    local entry = NI_BUTTON_COLORS[clamp_int(arg_a, 0, 15) + 1]
    if entry == nil then
        return false
    end
    local argb = (0xFF << 24) | (entry[1] << 16) | (entry[2] << 8) | entry[3]
    pcall(set_colour_fn, row_index, argb)
    return true
end

local function dispatch_clip_tool(self, payload_bytes)
    local hdr = layouts.CMD_CLIP_TOOL.header_bytes
    if #payload_bytes < hdr then
        return false
    end
    local op = string_byte(payload_bytes, 1)
    local track_index = string_byte(payload_bytes, 2)
    local row_index = string_byte(payload_bytes, 3)
    local arg_a = string_byte(payload_bytes, 4)
    -- byte 5 (arg_b) is reserved and unused by every op below.
    local name_len = string_byte(payload_bytes, hdr)
    local name = ""
    if name_len > 0 then
        name = string.sub(payload_bytes, hdr + 1, hdr + name_len)
    end

    local matrix = safe_field(self.mpc, "clipMatrix")
    if not is_obj(matrix) then
        return false
    end

    if op == mpc_adapter.CLIP_TOOL_DUPLICATE_CLIP then
        return clip_tool_duplicate_clip(matrix, track_index, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_DUPLICATE_ROW then
        return clip_tool_duplicate_row(matrix, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_RENAME_CLIP then
        return clip_tool_rename_clip(matrix, track_index, row_index, name)
    elseif op == mpc_adapter.CLIP_TOOL_RENAME_ROW then
        return clip_tool_rename_row()
    elseif op == mpc_adapter.CLIP_TOOL_LOOP_LENGTH then
        return clip_tool_loop_length(matrix, track_index, row_index, arg_a)
    elseif op == mpc_adapter.CLIP_TOOL_CLIP_SETTINGS then
        return clip_tool_clip_settings(self.mpc, matrix, track_index, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_DELETE_CLIP then
        return clip_tool_delete_clip(matrix, track_index, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_DELETE_ROW then
        return clip_tool_delete_row(matrix, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_NEW_ROW_FROM_PLAYING then
        return clip_tool_new_row_from_playing(matrix, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_ROW_INTO_ARRANGEMENT then
        return clip_tool_row_into_arrangement(matrix, row_index)
    elseif op == mpc_adapter.CLIP_TOOL_ROW_COLOR then
        return clip_tool_row_color(matrix, row_index, arg_a)
    end
    return false
end

local SCALE_PATTERNS = {
    ["Chromatic"] = "xxxxxxxxxxxx",
    ["Major"] = "x.x.xx.x.x.x",
    ["Natural Minor"] = "x.xx.x.xx.x.",
    ["Harmonic Minor"] = "x.xx.x.xx..x",
    ["Pentatonic Major"] = "x.x.x..x.x..",
    ["Pentatonic Minor"] = "x..x.x.x..x.",
    ["Dorian"] = "x.xx.x.x.xx.",
    ["Phrygian"] = "xx.x.x.xx.x.",
    ["Lydian"] = "x.x.x.xx.x.x",
    ["Mixolydian"] = "x.x.xx.x.xx.",
    ["Aeolian"] = "x.xx.x.xx.x.",
    ["Locrian"] = "xx.x.xx.x.x.",
    ["Blues"] = "x..x.xxx..x.",
}

local SCALE_LETTERS = { C = 0, D = 2, E = 4, F = 5, G = 7, A = 9, B = 11 }
local NI_PALETTE_WHITE = 17
local NI_KEY_OFF = 1
local NI_KEY_ROOT = 1 * 4 + 1
local NI_KEY_SCALE = 5 * 4 + 1

local function rgb_to_ni_drum_byte(color_val)
    local rgb = clamp_int(color_val, 0, 0xFFFFFF) & 0xFFFFFF
    if rgb == 0 then
        return NI_KEY_OFF
    end
    local r, g, b = (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF
    local high = math.max(r, g, b)
    local low = math.min(r, g, b)
    local best = NI_PALETTE_WHITE
    if high - low > high / 4 then
        local span = high - low
        local fr = (r - low) * 255 / span
        local fg = (g - low) * 255 / span
        local fb = (b - low) * 255 / span
        local best_dist = math.huge
        for idx = 1, #NI_BUTTON_COLORS do
            local c = NI_BUTTON_COLORS[idx]
            local dr, dg, db = c[1] - fr, c[2] - fg, c[3] - fb
            local dist = dr * dr + dg * dg + db * db
            if dist < best_dist then
                best_dist = dist
                best = idx
            end
        end
    end
    return 72 + (best - 1) * 3 + 1
end

-- "return { letter, scale_name }" (scale.lua/scalenow.lua), decoded to a
-- semitone root (0-11) and one of SCALE_PATTERNS, or nil on an unknown letter
-- or scale name (helper/instruments.c tell_scale's own "no scale" case writes
-- "", "").
local function decode_scale_entry(told)
    local letter, sign = string.match(told[1] or "", "^([A-G])([b#]?)$")
    local pattern = SCALE_PATTERNS[told[2] or ""]
    if letter == nil or pattern == nil then
        return nil
    end
    local delta = (sign == "b") and -1 or ((sign == "#") and 1 or 0)
    return { root = (SCALE_LETTERS[letter] + delta) % 12, pattern = pattern }
end

local function load_scale_spec(self)
    -- Pad Perform is a popup (mpc-sdk api-reference.md's Popups list), open
    -- over whatever mode was showing (docs/controls.md, "Key lights": "Pad
    -- Perform opens on both screens: tilt the encoder to pick the root or
    -- the scale, and turn it to change it. The keys follow at once."): while
    -- it is open, scalenow.lua (helper/effects.c SCALE_NOW_FILE, written
    -- live off the MPC's own screen) overrides the project's own scale.lua,
    -- and is read fresh every call rather than cached, since the user can
    -- keep changing it while the popup stays open.
    local popup = read_value(safe_field(safe_field(self.mpc, "engineMode"), "CurrentPopup"), "")
    if popup == "Pad Perform" then
        local ok, told = sandboxed_dofile("/tmp/s61fx/scalenow.lua")
        local live = (ok and type(told) == "table") and decode_scale_entry(told) or nil
        if live ~= nil then
            return live.root, live.pattern
        end
    end
    if not self.scale_loaded then
        self.scale_loaded = true
        local ok, told = sandboxed_dofile("/tmp/s61fx/scale.lua")
        if ok and type(told) == "table" then
            self.cached_scale = decode_scale_entry(told)
        end
    end
    if self.cached_scale ~= nil then
        return self.cached_scale.root, self.cached_scale.pattern
    end
    return 0, SCALE_PATTERNS["Major"]
end

local function build_drum_key_lights(mpc_api)
    local surface = safe_field(mpc_api, "controlSurface")
    local pads_root = safe_field(surface, "pads")
    if not is_obj(pads_root) then
        return nil, "missing_pads"
    end
    local virtual = safe_field(pads_root, "virtual")
    local pads = is_obj(virtual) and virtual or pads_root

    local pad_bytes = {}
    local any_pad = false
    for pad_idx = 0, mpc_adapter.KEY_LIGHTS_PADS_COUNT - 1 do
        local pad = safe_field(pads, pad_idx)
        local color_val = 0
        if is_obj(pad) then
            any_pad = true
            color_val = read_number_field(pad, { "Colour", "Color" }, 0)
        end
        pad_bytes[pad_idx + 1] = string_char(rgb_to_ni_drum_byte(color_val))
    end
    if not any_pad then
        return nil, "missing_pads"
    end
    return string_char(
        mpc_adapter.KEY_LIGHTS_DRUM_FIRST_NOTE,
        mpc_adapter.KEY_LIGHTS_MODE_DRUM,
        mpc_adapter.KEY_LIGHTS_PADS_COUNT
    ) .. table.concat(pad_bytes), nil
end

local function build_scale_key_lights(self)
    local root, pattern = load_scale_spec(self)
    local first_note = mpc_adapter.KEY_LIGHTS_DRUM_FIRST_NOTE
    local count = mpc_adapter.KEY_LIGHTS_SCALE_COUNT
    local bytes = {}
    for offset = 0, count - 1 do
        local semi = ((first_note + offset) - root) % 12
        if semi == 0 then
            bytes[offset + 1] = string_char(NI_KEY_ROOT)
        elseif string.sub(pattern, semi + 1, semi + 1) == "x" then
            bytes[offset + 1] = string_char(NI_KEY_SCALE)
        else
            bytes[offset + 1] = string_char(NI_KEY_OFF)
        end
    end
    return string_char(
        first_note,
        mpc_adapter.KEY_LIGHTS_MODE_SCALE,
        count
    ) .. table.concat(bytes), nil
end

function mpc_adapter:build_key_lights_payload()
    local tracks = safe_field(self.mpc, "tracks")
    local cur = safe_field(tracks, "currentTrack")
    if not is_obj(cur) then
        return nil, "missing_current_track"
    end
    local idx = clamp_int(read_value(safe_field(cur, "Index"), 0), 0, 255)
    local resolved = resolve_track(self.mpc, idx)
    local source = is_obj(resolved) and resolved or cur
    local track_type, has_type = read_string_field(source, { "Type" }, 32)
    if not has_type or #track_type == 0 then
        return nil, "missing_track_type"
    end
    if string.find(string.lower(track_type), "drum", 1, true) ~= nil then
        return build_drum_key_lights(self.mpc)
    end
    return build_scale_key_lights(self)
end

-- mpc.song only exposes mutation functions (PushStep/InsertStep/DeleteStep/
-- ModifySequence/ModifyRepeats/Clear/...): no getter for step data exists
-- anywhere in the real API. The step display comes from a framebuffer scrape,
-- not Lua, so this always fails closed instead of reading garbage.
function mpc_adapter:build_song_payload()
    return nil, "missing_song"
end

-- mpc.sound does not exist in the real API; the real "Sound" Q-Link screen
-- data is mpc.controlSurface.qlinks[], already read by build_qlink_payload.
-- Sound-knob state is a distinct concept this adapter cannot source at all,
-- so this fails closed instead of reading a field that is not there.
function mpc_adapter:build_sound_knob_payload(knob_index)
    if type(knob_index) ~= "number" or knob_index < 0
        or knob_index > mpc_adapter.SOUND_KNOB_INDEX_MAX
    then
        return nil, "bad_sound_knob_index"
    end
    return nil, "missing_sound_knobs"
end

local function poll_sound_knob_deltas(self)
    local sent_count = 0
    for knob_index = 0, mpc_adapter.SOUND_KNOB_INDEX_MAX do
        local payload = self:build_sound_knob_payload(knob_index)
        if payload ~= nil and payload ~= self.last_sound_knob_payloads[knob_index] then
            if self.transport:send(protocol.MSG_STATE_SOUND_KNOB, payload) then
                self.last_sound_knob_payloads[knob_index] = payload
                sent_count = sent_count + 1
            end
        end
    end
    return sent_count
end

function mpc_adapter:build_engine_mode_payload()
    local engine_mode = safe_field(self.mpc, "engineMode")
    if not is_obj(engine_mode) then
        return nil, "missing_engine_mode"
    end
    local max_len = layouts.STATE_ENGINE_MODE.pstring_bytes_max
    local mode_name, has_mode = read_string_field(engine_mode, { "CurrentMode" }, max_len)
    local popup_name, has_popup = read_string_field(engine_mode, { "CurrentPopup" }, max_len)
    if not (has_mode and has_popup) then
        return nil, "missing_engine_mode"
    end
    return string_char(#mode_name) .. mode_name .. string_char(#popup_name) .. popup_name, nil
end

-- mpc.ui.popups.GetButtons() only makes sense while a popup is actually open.
function mpc_adapter:build_popup_buttons_payload()
    local engine_mode = safe_field(self.mpc, "engineMode")
    local popup_name = read_value(safe_field(engine_mode, "CurrentPopup"), "No Popup")
    if popup_name == "No Popup" or popup_name == "" then
        return nil, "no_popup_active"
    end
    local ui = safe_field(self.mpc, "ui")
    local popups = safe_field(ui, "popups")
    local get_buttons = safe_field(popups, "GetButtons")
    if not is_callable(get_buttons) then
        return nil, "missing_popups"
    end
    local ok, buttons = pcall(get_buttons)
    if not ok or type(buttons) ~= "table" then
        return nil, "missing_popup_buttons"
    end

    local max_count = layouts.STATE_POPUP_BUTTONS.pstring_count_max
    local max_len = layouts.STATE_POPUP_BUTTONS.pstring_bytes_max
    local count = math.min(#buttons, max_count)
    local names = {}
    local parts = { string_char(count) }
    local part_count = 1
    for index = 1, count do
        local name = buttons[index]
        if type(name) ~= "string" then
            name = ""
        elseif #name > max_len then
            name = string.sub(name, 1, max_len)
        end
        names[index] = name
        part_count = part_count + 1
        parts[part_count] = string_char(#name) .. name
    end
    -- Remembered so CMD_POPUP_BUTTON can resolve its index against the exact
    -- list last presented, even on a poll tick that suppressed the resend.
    self.last_popup_button_names = names
    return table.concat(parts, "", 1, part_count), nil
end

local function dispatch_popup_button(self, payload_bytes)
    if #payload_bytes < layouts.CMD_POPUP_BUTTON.header_bytes then
        return false
    end
    local button_index = string_byte(payload_bytes, 1)
    local names = self.last_popup_button_names
    if type(names) ~= "table" then
        return false
    end
    local name = names[button_index + 1]
    if type(name) ~= "string" or #name == 0 then
        return false
    end
    local ui = safe_field(self.mpc, "ui")
    local popups = safe_field(ui, "popups")
    local push_fn = safe_field(popups, "PushButton")
    if not is_callable(push_fn) then
        return false
    end
    pcall(push_fn, name)
    return true
end

local function dispatch_swallow_keys(self, payload_bytes)
    if #payload_bytes < layouts.CMD_SWALLOW_KEYS.header_bytes then
        return false
    end
    local on = string_byte(payload_bytes, 1) ~= 0
    local key_swallow = self.key_swallow
    if not is_obj(key_swallow) then
        return false
    end
    if not on then
        self.swallow_pending = false
        local swallow_fn = safe_field(key_swallow, "SwallowKeys")
        if is_callable(swallow_fn) then
            pcall(swallow_fn, false)
        end
        return self:send_swallow_state(false)
    end
    self.swallow_pending = true
    self:apply_pending_swallow()
    return true
end

local function poll_clip_deltas(self)
    if not is_obj(safe_field(self.clip_aperture, "clipProperties")) then
        return 0
    end
    local sent_count = 0
    for col = 0, mpc_adapter.CLIP_COLS_MAX - 1 do
        for row = 0, mpc_adapter.CLIP_ROWS_MAX - 1 do
            local key = col * mpc_adapter.CLIP_ROWS_MAX + row
            local payload = self:build_clip_payload(col, row)
            if payload ~= nil and payload ~= self.last_clip_payloads[key] then
                if self.transport:send(protocol.MSG_STATE_CLIP, payload) then
                    self.last_clip_payloads[key] = payload
                    sent_count = sent_count + 1
                end
            end
        end
    end
    return sent_count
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
        self, protocol.MSG_STATE_TRACK_META, self:build_track_meta_payload(),
        "last_track_meta_payload"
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
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_SONG, self:build_song_payload(),
        "last_song_payload"
    )
    sent_count = sent_count + poll_sound_knob_deltas(self)
    sent_count = sent_count + poll_clip_deltas(self)
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_KEY_LIGHTS, self:build_key_lights_payload(),
        "last_key_lights_payload"
    )
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_ENGINE_MODE, self:build_engine_mode_payload(),
        "last_engine_mode_payload"
    )
    sent_count = sent_count + poll_single_delta(
        self, protocol.MSG_STATE_POPUP_BUTTONS, self:build_popup_buttons_payload(),
        "last_popup_buttons_payload"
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
        return dispatch_press_button(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_LAUNCH_CLIP then
        return dispatch_launch_clip(self.mpc, self.clip_aperture, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_TRACK_PARAM then
        return dispatch_track_param(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_ROTATE_QLINK then
        return dispatch_rotate_qlink(self.mpc, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_SELECT_TRACK then
        return dispatch_select_track(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_STRIP_ACTION then
        return dispatch_strip_action(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_WINDOW_ACTION then
        return dispatch_window_action(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_EFFECTS_RPC then
        return dispatch_effects_rpc(self, payload_bytes)
    elseif msg_type == protocol.MSG_SETUP_OPTION_SET then
        return dispatch_setup_option_set(self.options, payload_bytes)
    elseif msg_type == protocol.MSG_SETUP_OPTIONS_SYNC then
        return dispatch_setup_options_sync(self.options, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_NAV_DIAL then
        return dispatch_nav_dial(self.mpc, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_NAV_BUTTON then
        return dispatch_nav_button(self.mpc, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_POPUP_BUTTON then
        return dispatch_popup_button(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_SWALLOW_KEYS then
        return dispatch_swallow_keys(self, payload_bytes)
    elseif msg_type == protocol.MSG_CMD_CLIP_TOOL then
        return dispatch_clip_tool(self, payload_bytes)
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
    local midi_out = (is_obj(ctrl) and safe_field(ctrl, "midiOut")) or globals.midiOut
    local timer = (is_obj(ctrl) and safe_field(ctrl, "timer")) or globals.timer
    local aperture = (is_obj(ctrl) and safe_field(ctrl, "clipMatrixAperture"))
        or globals.clipMatrixAperture
    return globals.mpc, midi_out, timer, aperture
end

local function stop_timer_if_present(timer)
    local stop_fn = safe_field(timer, "Stop")
    if is_callable(stop_fn) then
        stop_fn()
    end
end

local function start_timer_if_present(timer, interval_ms)
    local start_fn = safe_field(timer, "Start")
    if is_callable(start_fn) then
        start_fn(interval_ms)
    end
end

local function noop_midi_handler()
end

local function register_cc_mappings(globals)
    local ctrl = globals.kompleteKontrolS61Controls
    local mappings = safe_field(ctrl, "mappings")
    local script_map = safe_field(mappings, "script")
    local add_cc = safe_field(script_map, "AddCCToScript")
    if is_callable(add_cc) then
        pcall(add_cc, 0, protocol.CC_FRAME_START)
        pcall(add_cc, 0, protocol.CC_FRAME_DATA)
        pcall(add_cc, 0, protocol.CC_FRAME_END)
    end
    local set_sysex = safe_field(script_map, "SetHandleSysex")
    if is_callable(set_sysex) then
        pcall(set_sysex, true)
    end
end

local function unregister_cc_mappings(globals)
    local ctrl = globals.kompleteKontrolS61Controls
    local mappings = safe_field(ctrl, "mappings")
    local script_map = safe_field(mappings, "script")
    local remove_cc = safe_field(script_map, "RemoveCCToScript")
    if is_callable(remove_cc) then
        pcall(remove_cc, 0, protocol.CC_FRAME_START)
        pcall(remove_cc, 0, protocol.CC_FRAME_DATA)
        pcall(remove_cc, 0, protocol.CC_FRAME_END)
    end
    local set_sysex = safe_field(script_map, "SetHandleSysex")
    if is_callable(set_sysex) then
        pcall(set_sysex, false)
    end
end

local function configure_aperture(aperture)
    if not is_obj(aperture) then
        return
    end
    local set_tui = safe_field(aperture, "SetFollowsTUI")
    if is_callable(set_tui) then
        pcall(set_tui, false)
    end
    local set_active = safe_field(aperture, "SetFollowsTUIActiveMatrix")
    if is_callable(set_active) then
        pcall(set_active, false)
    end
    local set_cols = safe_field(aperture, "SetColumns")
    if is_callable(set_cols) then
        pcall(set_cols, mpc_adapter.CLIP_COLS_MAX)
    end
    local set_rows = safe_field(aperture, "SetRows")
    if is_callable(set_rows) then
        pcall(set_rows, mpc_adapter.CLIP_ROWS_MAX)
    end
    local set_label = safe_field(aperture, "SetLabel")
    if is_callable(set_label) then
        pcall(set_label, "S61")
    end
end

local function notify_helper_connected(globals)
    local main_script = globals.kompleteKontrolS61
    local connected_fn = safe_field(main_script, "HelperConnected")
    if is_callable(connected_fn) then
        pcall(connected_fn)
    end
end

local function create_on_load_handler(globals, state)
    return function()
        local mpc_api, midi_out, timer, aperture = resolve_mpc_context(globals)
        if not is_obj(mpc_api)
            or not is_obj(midi_out)
            or not is_callable(safe_field(midi_out, "SendMIDISysex"))
        then
            return false, "missing_mpc_runtime"
        end
        configure_aperture(aperture)
        register_cc_mappings(globals)
        local sender = transport_midi.mpc_sysex_sender(midi_out, mpc_adapter.HELPER_PORT_INDEX)
        local tr = transport_midi.new(sender)
        local adapter = mpc_adapter.new(tr, mpc_api, aperture, globals.kompleteKontrolS61)
        adapter.defer_project_rpc = true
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
        notify_helper_connected(globals)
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
        if is_obj(arg1) then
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
        local has_job = state.adapter.pending_project_job ~= nil
            or state.adapter.swallow_pending == true
            or state.adapter.sequence_tool_job ~= nil
            or state.adapter.sequence_action_job ~= nil
        if not has_job and not state.helper_seen
            and (tick % mpc_adapter.IDLE_POLL_DIVISOR) ~= 0
        then
            return 0
        end
        state.in_timer = true
        pcall(state.adapter.run_pending_jobs, state.adapter)
        pcall(state.adapter.poll_effects_files, state.adapter)
        pcall(state.adapter.poll_sequences_file, state.adapter)
        pcall(state.adapter.poll_notes_files, state.adapter)
        local ok, sent = pcall(state.adapter.poll_state_deltas, state.adapter)
        state.in_timer = false
        return ok and sent or 0
    end
end

local function bind_lifecycle_hooks(ctrl, hooks)
    ctrl.OnLoad = hooks.on_load
    ctrl.OnUnload = hooks.on_unload
    ctrl.HandleMIDISysex = hooks.handle_midi_sysex
    ctrl.HandleMIDICC = hooks.handle_midi_cc
    ctrl.HandleTimer = hooks.handle_timer
    ctrl.HandleMIDINoteOn = noop_midi_handler
    ctrl.HandleMIDINoteOff = noop_midi_handler
end

function mpc_adapter.attach_mpc_hooks(globals, version_str)
    assert(type(globals) == "table", "globals must be a table")
    assert(type(version_str) == "string" and #version_str > 0, "version_str must be non-empty")

    if type(globals.kompleteKontrolS61Controls) ~= "table" then
        globals.kompleteKontrolS61Controls = {}
    end
    local ctrl = globals.kompleteKontrolS61Controls
    ctrl.version = version_str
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
            local _, _, timer, aperture = resolve_mpc_context(globals)
            unregister_cc_mappings(globals)
            stop_timer_if_present(timer)
            if is_obj(aperture) then
                local hide_fn = safe_field(aperture, "Hide")
                if is_callable(hide_fn) then
                    pcall(hide_fn)
                end
            end
            -- Never leave keys swallowed behind a helper that is going away.
            local key_swallow = globals.kompleteKontrolS61
            if is_obj(key_swallow) then
                local swallow_fn = safe_field(key_swallow, "SwallowKeys")
                if is_callable(swallow_fn) then
                    pcall(swallow_fn, false)
                end
            end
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

    bind_lifecycle_hooks(ctrl, hooks)
    return state
end

return mpc_adapter
end
-- END MODULE: mpc_adapter

local protocol = require("protocol")
local layouts = require("layouts")
local transport_midi = require("transport_midi")
local mpc_adapter = require("mpc_adapter")

mpc_adapter.attach_mpc_hooks(_G, BUNDLE_VERSION)

return {
    protocol = protocol,
    layouts = layouts,
    transport_midi = transport_midi,
    mpc_adapter = mpc_adapter,
}
