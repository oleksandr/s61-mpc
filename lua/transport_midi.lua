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
