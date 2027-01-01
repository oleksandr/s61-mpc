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

-- Creates a send_sysex_fn compatible with MPC OS 3.11 midiOut.SendMIDISysex,
-- which automatically wraps the provided body with leading 0xF0 and trailing 0xF7.
function transport.mpc_sysex_sender(midi_out, port_index)
    assert(type(midi_out) == "table", "midi_out must be a table")
    assert(type(midi_out.SendMIDISysex) == "function", "midi_out.SendMIDISysex required")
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

    self.frames_recv_count = self.frames_recv_count + 1
    local count = self.handler_count
    assert(count <= transport.HANDLERS_COUNT_MAX, "handler count exceeds bound")
    for index = 1, count do
        local callback = self.handlers[index]
        if type(callback) == "function" then
            callback(msg_type, payload_bytes)
        end
    end
    return true, nil
end

return transport
