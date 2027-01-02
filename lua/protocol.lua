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
