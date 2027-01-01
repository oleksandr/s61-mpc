"""Verification suite for Lua Phase 1 protocol, transport, and MPC adapter.

Cross-checks Lua 5.4 wire output byte-for-byte against an independent Python
reference implementation, checks C header enum alignment with helper/protocol.h,
runs positive and negative-space Lua runtime tests, and enforces TigerStyle /
MPC OS 3.11 static constraints.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Final

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
LUA_DIR: Final[Path] = REPO_ROOT / "lua"
C_PROTOCOL_HEADER: Final[Path] = REPO_ROOT / "helper" / "protocol.h"
LUA_FILES: Final[tuple[Path, ...]] = (
    LUA_DIR / "protocol.lua",
    LUA_DIR / "layouts.lua",
    LUA_DIR / "transport_midi.lua",
    LUA_DIR / "mpc_adapter.lua",
    REPO_ROOT / "kompleteKontrolS61.lua",
)

SYSEX_START: Final[int] = 0xF0
SYSEX_END: Final[int] = 0xF7
HEADER_PREFIX: Final[bytes] = bytes((0xF0, 0x7D, 0x53, 0x36, 0x31))
PROTOCOL_VERSION: Final[int] = 0x01
PAYLOAD_BYTES_MAX: Final[int] = 512
PACKED_BYTES_MAX: Final[int] = 586
SYSEX_BYTES_MIN: Final[int] = 8
SYSEX_BYTES_MAX: Final[int] = 594
CC_FRAME_START: Final[int] = 114
CC_FRAME_DATA: Final[int] = 115
CC_FRAME_END: Final[int] = 116
CC_CHANNEL: Final[int] = 0
LINE_COLS_MAX: Final[int] = 100
FUNCTION_LINES_MAX: Final[int] = 70
SUBPROCESS_TIMEOUT_SECONDS: Final[int] = 15

MSG_TYPES: Final[dict[str, int]] = {
    "MSG_HELLO": 0x10,
    "MSG_PING": 0x11,
    "MSG_PONG": 0x12,
    "MSG_STATE_TRACK": 0x13,
    "MSG_STATE_TRANSPORT": 0x14,
    "MSG_STATE_MIXER": 0x15,
    "MSG_STATE_QLINK": 0x16,
    "MSG_CMD_TRACK_PARAM": 0x17,
    "MSG_CMD_LAUNCH_CLIP": 0x18,
    "MSG_CMD_PRESS_BUTTON": 0x19,
    "MSG_CMD_ROTATE_QLINK": 0x1A,
    "MSG_SETUP_OPTION_SET": 0x1B,
    "MSG_SETUP_OPTIONS_SYNC": 0x1C,
    "MSG_STATE_FX_SLOT": 0x20,
    "MSG_STATE_FX_PRESETS": 0x21,
    "MSG_STATE_LIST": 0x22,
    "MSG_STATE_SOUND_KNOB": 0x23,
    "MSG_STATE_TIMELINE": 0x24,
    "MSG_STATE_NOTE": 0x25,
    "MSG_STATE_SEQUENCE": 0x26,
    "MSG_STATE_SONG": 0x27,
    "MSG_STATE_CLIP": 0x28,
    "MSG_STATE_KEY_LIGHTS": 0x29,
    "MSG_CMD_STRIP_ACTION": 0x2A,
    "MSG_CMD_EFFECTS_RPC": 0x2B,
    "MSG_CMD_WINDOW_ACTION": 0x2C,
    "MSG_CMD_SELECT_TRACK": 0x2D,
    "MSG_STATE_TRACK_META": 0x2E,
}

LUA_TEST_HELPERS: Final[str] = """
local function from_hex(hex_str)
    return (hex_str:gsub("..", function(cc)
        return string.char(tonumber(cc, 16))
    end))
end

local function to_hex(raw)
    local out = {}
    for i = 1, #raw do
        out[i] = string.format("%02x", string.byte(raw, i))
    end
    return table.concat(out)
end
"""

LUA_TEST_PROTOCOL_BODY: Final[str] = """
for idx, vec in ipairs(vectors) do
    local payload = from_hex(vec.payload_hex)
    local expected_frame = from_hex(vec.frame_hex)
    local frame, err = protocol.sysex_encode(vec.msg_type, payload)
    assert(err == nil, "encode failed at vector " .. idx .. ": " .. tostring(err))
    assert(
        frame == expected_frame,
        "wire mismatch at vector " .. idx .. ": got " .. to_hex(frame)
    )
    local dec_type, dec_payload, dec_err = protocol.sysex_decode(frame)
    assert(dec_err == nil, "decode failed at vector " .. idx .. ": " .. tostring(dec_err))
    assert(dec_type == vec.msg_type, "msg_type mismatch at vector " .. idx)
    assert(dec_payload == payload, "payload mismatch at vector " .. idx)
end

local f, e = protocol.sysex_encode(protocol.MSG_HELLO, string.rep("A", 513))
assert(f == nil and e == protocol.ERR_PAYLOAD_TOO_LARGE, "expected payload_too_large")

for _, bad_type in ipairs({-1, 0x80, 255, "x", 1.5}) do
    local rf, re = protocol.sysex_encode(bad_type, "")
    assert(rf == nil and re == protocol.ERR_BAD_MSG_TYPE, "expected bad_msg_type")
end

local rf2, re2 = protocol.sysex_encode(protocol.MSG_HELLO, 123)
assert(rf2 == nil and re2 == protocol.ERR_BAD_TYPE, "expected bad_type")

for short_len = 0, 7 do
    local mt, pl, de = protocol.sysex_decode(string.rep("\\x00", short_len))
    assert(mt == nil and pl == nil and de == protocol.ERR_FRAME_TOO_SHORT, "expected short")
end

local mt_big, pl_big, de_big = protocol.sysex_decode(string.rep("\\x00", 595))
assert(mt_big == nil and pl_big == nil and de_big == protocol.ERR_FRAME_TOO_LARGE, "expected big")

local valid_empty = assert(protocol.sysex_encode(protocol.MSG_HELLO, ""))
local bad_hdr = "\\xF0\\x7D\\x53\\x36\\x32\\x01\\x10\\xF7"
local _, _, e_hdr = protocol.sysex_decode(bad_hdr)
assert(e_hdr == protocol.ERR_BAD_HEADER, "expected bad_header")

local bad_ver = "\\xF0\\x7D\\x53\\x36\\x31\\x02\\x10\\xF7"
local _, _, e_ver = protocol.sysex_decode(bad_ver)
assert(e_ver == protocol.ERR_BAD_VERSION, "expected bad_version")

local bad_end = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\xF6"
local _, _, e_end = protocol.sysex_decode(bad_end)
assert(e_end == protocol.ERR_BAD_FOOTER, "expected bad_footer")

local high_msg = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x80\\xF7"
local _, _, e_hm = protocol.sysex_decode(high_msg)
assert(e_hm == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on msg_type")

local high_data = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x00\\x80\\xF7"
local _, _, e_hd = protocol.sysex_decode(high_data)
assert(e_hd == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on data")

local high_flags = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x80\\x00\\xF7"
local _, _, e_hf = protocol.sysex_decode(high_flags)
assert(e_hf == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on flags")

local trunc_grp = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x00\\xF7"
local _, _, e_tg = protocol.sysex_decode(trunc_grp)
assert(e_tg == protocol.ERR_TRUNCATED_GROUP, "expected truncated_group")

local unused_flag = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x02\\x00\\xF7"
local _, _, e_uf = protocol.sysex_decode(unused_flag)
assert(e_uf == protocol.ERR_UNUSED_FLAG_BIT, "expected unused_flag_bit")
"""

LUA_TEST_TRANSPORT_BODY: Final[str] = """
local sent_frames = {}
local tr = transport.new(function(raw)
    sent_frames[#sent_frames + 1] = raw
end)
local received = {}
local ok_reg, err_reg = tr:on_message(function(mtype, pl)
    received[#received + 1] = { mtype = mtype, payload = pl }
end)
assert(ok_reg and err_reg == nil, "handler registration failed")

local ok_send, err_send = tr:send(protocol.MSG_PING, "\\x01\\xFF\\x7F")
assert(ok_send and err_send == nil and #sent_frames == 1, "transport send failed")
assert(tr.frames_sent_count == 1, "frames_sent_count mismatch")

local ok_rx, err_rx = tr:handle_sysex(sent_frames[1])
assert(ok_rx and err_rx == nil and #received == 1, "transport handle_sysex failed")
assert(received[1].mtype == protocol.MSG_PING, "received msg_type mismatch")
assert(received[1].payload == "\\x01\\xFF\\x7F", "received payload mismatch")

local ok_bad, err_bad = tr:handle_sysex(bad_hdr)
assert(not ok_bad and err_bad == protocol.ERR_BAD_HEADER, "expected transport decode error")
assert(tr.decode_error_count == 1, "decode_error_count mismatch")

local mpc_sent_body = nil
local mpc_sent_port = nil
local mock_midi_out = {
    SendMIDISysex = function(body, port)
        mpc_sent_body = body
        mpc_sent_port = port
    end
}
local mpc_sender = transport.mpc_sysex_sender(mock_midi_out, 3)
mpc_sender(valid_empty)
assert(mpc_sent_port == 3, "mpc_sender port mismatch")
assert(mpc_sent_body == string.sub(valid_empty, 2, #valid_empty - 1), "mpc_sender strip mismatch")

for _ = 2, transport.HANDLERS_COUNT_MAX do
    local ok_fill = tr:on_message(function() end)
    assert(ok_fill, "expected handler slot available")
end
local ok_full, err_full = tr:on_message(function() end)
assert(not ok_full and err_full == transport.ERR_HANDLERS_FULL, "expected handlers_full")
"""

LUA_TEST_ADAPTER_BODY: Final[str] = """
local calls = {}
local mock_track0 = {
    Index = { value = 0 },
    Name = { value = string.rep("X", 40) },
    Volume = { value = 0.5 },
    Pan = { value = 0.25 },
    Mute = { value = false },
    Solo = { value = true },
    Armed = { value = true },
}
local mock_mpc = {
    sequencer = {
        Playing = { value = true },
        RecordState = { value = 0 },
        OverdubState = { value = 1 },
        Loop = { value = true },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 123.45 end,
        PlayheadPosition = function() return 9600 end,
        Play = function() calls[#calls + 1] = "Play" end,
        Stop = function() calls[#calls + 1] = "Stop" end,
        Record = function() calls[#calls + 1] = "Record" end,
        Overdub = function() calls[#calls + 1] = "Overdub" end,
    },
    commandManager = {
        Undo = function() calls[#calls + 1] = "Undo" end,
        Redo = function() calls[#calls + 1] = "Redo" end,
    },
    tracks = {
        currentTrack = mock_track0,
        normalTracks = { Count = { value = 1 }, [0] = mock_track0 },
        masterTracks = { Count = { value = 0 } },
    },
    clipMatrix = {
        TriggerArrangeTrack = function(col) calls[#calls + 1] = "Arrange:" .. col end,
    },
    controlSurface = {
        qlinks = {
            [2] = {
                Twist = function(delta, fine)
                    calls[#calls + 1] = string.format("QLink2:%d:%s", delta, tostring(fine))
                end,
            },
        },
    },
}
local mock_aperture = {
    TriggerClip = function(col, row) calls[#calls + 1] = "Clip:" .. col .. ":" .. row end,
}

local wire_out = {}
local tr2 = transport.new(function(raw) wire_out[#wire_out + 1] = raw end)
local adapter = mpc_adapter.new(tr2, mock_mpc, mock_aperture)

assert(adapter:send_hello(1, 0), "send_hello failed")
local t1, p1 = protocol.sysex_decode(wire_out[1])
assert(t1 == protocol.MSG_HELLO and p1 == "\\x01\\x01\\x00", "MSG_HELLO payload mismatch")

assert(adapter:send_transport_state(), "send_transport_state failed")
local t2, p2 = protocol.sysex_decode(wire_out[2])
assert(t2 == protocol.MSG_STATE_TRANSPORT and #p2 == 7, "MSG_STATE_TRANSPORT len mismatch")
assert(string.byte(p2, 1) == (0x01 | 0x04 | 0x08), "transport flags mismatch")

assert(adapter:send_track_state(), "send_track_state failed")
local t3, p3 = protocol.sysex_decode(wire_out[3])
assert(t3 == protocol.MSG_STATE_TRACK, "MSG_STATE_TRACK type mismatch")
assert(string.byte(p3, 5) == 32 and #p3 == 37, "track name truncation mismatch")

local ping_frame = assert(protocol.sysex_encode(protocol.MSG_PING, "hi"))
assert(tr2:handle_sysex(ping_frame), "ping handle failed")
local t4, p4 = protocol.sysex_decode(wire_out[4])
assert(t4 == protocol.MSG_PONG and p4 == "hi", "pong echo mismatch")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY, 1)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_UNDO, 1)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_LOOP, 1)
))))
assert(mock_mpc.sequencer.Loop.value == false, "loop toggle failed")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_LAUNCH_CLIP, string.char(1, 0)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_LAUNCH_CLIP, string.char(2, 3)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MUTE, 1)
))))
assert(mock_track0.Mute.value == true, "track mute set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_VOLUME, 127)
))))
assert(math.abs(mock_track0.Volume.value - 1.0) < 0.001, "track volume set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_PAN, 0)
))))
assert(math.abs(mock_track0.Pan.value - 0.0) < 0.001, "track pan set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_SOLO, 1)
))))
assert(mock_track0.Solo.value == true, "track solo set failed")
-- Negative space: button release is ignored, out-of-range track/qlink returns false.
assert(adapter:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY, 0)))
assert(not adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(99, mpc_adapter.PARAM_VOLUME, 64)
))
assert(not adapter:handle_message(protocol.MSG_CMD_ROTATE_QLINK, string.char(16, 1, 0)))
assert(not adapter:handle_message(0x7F, ""))

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_ROTATE_QLINK, string.char(2, 253, 1)
))))

assert(calls[1] == "Play", "expected Play")
assert(calls[2] == "Undo", "expected Undo")
assert(calls[3] == "Arrange:1", "expected Arrange:1")
assert(calls[4] == "Clip:2:3", "expected Clip:2:3")
assert(calls[5] == "QLink2:-3:true", "expected QLink2:-3:true")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(protocol.MSG_CMD_ROTATE_QLINK, "\\x02"))))

-- Lifecycle hooks (attach_mpc_hooks) positive and negative space.
local hook_sent = {}
local hook_timer_ms = nil
local hook_timer_stopped = false
local mock_globals = {
    mpc = mock_mpc,
    midiOut = {
        SendMIDISysex = function(body, port)
            hook_sent[#hook_sent + 1] = { body = body, port = port }
        end,
    },
    timer = {
        Start = function(ms) hook_timer_ms = ms end,
        Stop = function() hook_timer_stopped = true end,
    },
}
local hook_state = mpc_adapter.attach_mpc_hooks(mock_globals, "0.9.3")
assert(mock_globals.setup.version == "0.9.3", "hook setup.version mismatch")
local ok_not_loaded, err_not_loaded = mock_globals.HandleMIDISysex(0, "abc")
assert(not ok_not_loaded and err_not_loaded == "not_loaded", "expected not_loaded before OnLoad")
local ok_cc_nl, err_cc_nl = mock_globals.HandleMIDICC(0, 114, protocol.MSG_PING)
assert(not ok_cc_nl and err_cc_nl == "not_loaded", "expected not_loaded for CC before OnLoad")

local ok_hook_load, err_hook_load = mock_globals.OnLoad()
assert(ok_hook_load and err_hook_load == nil, "hook OnLoad failed")
assert(hook_timer_ms == 40, "hook timer interval mismatch")
assert(#hook_sent == 1 and hook_sent[1].port == 0, "hook MSG_HELLO mismatch")
assert(hook_state.helper_seen == false and hook_state.tick_count == 0, "initial idle state")

-- Tick 0 polls immediately, ticks 1..9 are throttled while helper_seen == false.
assert(mock_globals.HandleTimer() == 3 and #hook_sent == 4, "hook tick 0 poll mismatch")
mock_track0.Mute.value = false
for idle_tick = 1, 9 do
    assert(mock_globals.HandleTimer() == 0, "expected throttled idle tick " .. idle_tick)
end
assert(#hook_sent == 4, "no frames should be sent during throttled idle ticks")
-- Tick 10 polls and picks up the pending track+mixer mutation.
assert(mock_globals.HandleTimer() == 2 and #hook_sent == 6, "hook tick 10 poll mismatch")

-- First inbound SysEx sets helper_seen = true and disables 1-in-10 throttling immediately.
local stripped_ping = string.sub(ping_frame, 2, #ping_frame - 1)
assert(mock_globals.HandleMIDISysex(stripped_ping), "1-arg stripped HandleMIDISysex failed")
assert(hook_state.helper_seen == true, "expected helper_seen after inbound sysex")
assert(#hook_sent == 7, "expected pong for 1-arg stripped sysex")
assert(mock_globals.HandleMIDISysex(0, ping_frame), "2-arg framed HandleMIDISysex failed")
assert(#hook_sent == 8, "expected pong for 2-arg framed sysex")

-- With helper_seen == true, every consecutive tick polls immediately.
mock_track0.Mute.value = true
assert(mock_globals.HandleTimer() == 2 and #hook_sent == 10, "expected unthrottled tick 1")
mock_track0.Mute.value = false
assert(mock_globals.HandleTimer() == 2 and #hook_sent == 12, "expected unthrottled tick 2")

mock_globals.OnUnload()
assert(hook_timer_stopped == true, "hook OnUnload did not stop timer")
assert(hook_state.helper_seen == false and hook_state.tick_count == 0, "unload reset mismatch")
"""

LUA_TEST_CC_FRAME_BODY: Final[str] = """
-- Cross-check protocol.cc_checksum, protocol.unpack_7bit, and transport:handle_cc
-- against Python reference vectors (empty, small, high-bit, max 512-byte payloads).
assert(protocol.CC_FRAME_START == 114, "CC_FRAME_START mismatch")
assert(protocol.CC_FRAME_DATA == 115, "CC_FRAME_DATA mismatch")
assert(protocol.CC_FRAME_END == 116, "CC_FRAME_END mismatch")
assert(protocol.CC_CHANNEL == 0, "CC_CHANNEL mismatch")

local cc_received = {}
local cc_tr = transport.new(function() end)
assert(cc_tr:on_message(function(mtype, pl)
    cc_received[#cc_received + 1] = { mtype = mtype, payload = pl }
end))

for idx, vec in ipairs(vectors) do
    local payload = from_hex(vec.payload_hex)
    local packed = from_hex(vec.packed_hex)
    local cksum = protocol.cc_checksum(vec.msg_type, packed)
    assert(cksum == vec.cc_checksum, "cc_checksum mismatch at vector " .. idx)

    local unpacked, up_err = protocol.unpack_7bit(packed)
    assert(up_err == nil and unpacked == payload, "unpack_7bit mismatch at vector " .. idx)

    local before_count = #cc_received
    local ok_s, err_s = cc_tr:handle_cc(protocol.CC_CHANNEL, protocol.CC_FRAME_START, vec.msg_type)
    assert(ok_s and err_s == nil, "CC_FRAME_START failed at vector " .. idx)
    for b_idx = 1, #packed do
        local ok_d, err_d = cc_tr:handle_cc(
            protocol.CC_CHANNEL, protocol.CC_FRAME_DATA, string.byte(packed, b_idx)
        )
        assert(ok_d and err_d == nil, "CC_FRAME_DATA failed at vector " .. idx)
    end
    local ok_e, err_e = cc_tr:handle_cc(protocol.CC_CHANNEL, protocol.CC_FRAME_END, cksum)
    assert(ok_e and err_e == nil, "CC_FRAME_END failed at vector " .. idx)
    assert(#cc_received == before_count + 1, "CC dispatch missing at vector " .. idx)
    assert(cc_received[#cc_received].mtype == vec.msg_type, "CC msg_type mismatch")
    assert(cc_received[#cc_received].payload == payload, "CC payload mismatch")
end
assert(cc_tr.frames_recv_count == #vectors, "CC frames_recv_count mismatch")
assert(cc_tr.decode_error_count == 0, "unexpected CC decode errors on valid vectors")

-- Unrelated CCs return false, nil without error and do not corrupt an active CC frame.
local ok_ign, err_ign = cc_tr:handle_cc(0, 7, 64)
assert(not ok_ign and err_ign == nil, "unrelated CC 7 should be ignored")
assert(cc_tr.decode_error_count == 0, "unrelated CC must not count as decode error")

assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
local ok_mid_ign, err_mid_ign = cc_tr:handle_cc(0, 113, 99)
assert(not ok_mid_ign and err_mid_ign == nil, "CC 113 mid-frame must be ignored")
local ok_mid_ign2, err_mid_ign2 = cc_tr:handle_cc(0, 117, 12)
assert(not ok_mid_ign2 and err_mid_ign2 == nil, "CC 117 mid-frame must be ignored")
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_END, protocol.MSG_PING))
assert(cc_received[#cc_received].mtype == protocol.MSG_PING, "mid-frame unrelated CC broke frame")
assert(cc_received[#cc_received].payload == "", "expected empty payload after ignored CCs")

-- Negative space: stray DATA and stray END when inactive.
local errs = cc_tr.decode_error_count
local ok_sd, err_sd = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x05)
assert(not ok_sd and err_sd == protocol.ERR_TOO_SHORT, "expected ERR_TOO_SHORT on stray DATA")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after stray DATA")

local ok_se, err_se = cc_tr:handle_cc(0, protocol.CC_FRAME_END, 0x05)
assert(not ok_se and err_se == protocol.ERR_TOO_SHORT, "expected ERR_TOO_SHORT on stray END")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after stray END")

-- Negative space: bad checksum rejection.
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x41))
local bad_ck = (protocol.MSG_PING ~ 0x00 ~ 0x41 ~ 0x01) & 0x7F
local ok_ck, err_ck = cc_tr:handle_cc(0, protocol.CC_FRAME_END, bad_ck)
assert(not ok_ck and err_ck == protocol.ERR_BAD_DATA_BYTE, "expected ERR_BAD_DATA_BYTE on checksum")
assert(cc_tr.cc_active == false, "cc_active must reset after bad checksum")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after bad checksum")

-- Negative space: invalid byte value on START / DATA / END.
local ok_bs, err_bs = cc_tr:handle_cc(0, protocol.CC_FRAME_START, 128)
assert(not ok_bs and err_bs == protocol.ERR_BAD_MSG_TYPE, "expected ERR_BAD_MSG_TYPE on 128")
errs = errs + 1
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
local ok_bd, err_bd = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, -1)
assert(not ok_bd and err_bd == protocol.ERR_BAD_DATA_BYTE, "expected ERR_BAD_DATA_BYTE on -1")
assert(cc_tr.cc_active == false, "cc_active must reset after bad data byte")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after bad data")

-- Negative space: overflow beyond PACKED_BYTES_MAX (586 bytes).
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_STATE_SONG))
for _ = 1, protocol.PACKED_BYTES_MAX do
    assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0))
end
local ok_ov, err_ov = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0)
assert(not ok_ov and err_ov == protocol.ERR_FRAME_TOO_LARGE, "expected ERR_FRAME_TOO_LARGE")
assert(cc_tr.cc_active == false, "cc_active must reset on overflow")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after overflow")

-- Negative space: truncated 7-bit group (single packed byte) with valid checksum.
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
local ok_tr, err_tr = cc_tr:handle_cc(0, protocol.CC_FRAME_END, protocol.MSG_PING)
assert(not ok_tr and err_tr == protocol.ERR_TRUNCATED_GROUP, "expected ERR_TRUNCATED_GROUP")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after truncated group")

-- Positive space: mid-frame restart on new CC 114 cleanly replaces abandoned frame.
local recv_before_restart = #cc_received
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_STATE_TRACK))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x55))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PONG))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x42))
local restart_ck = protocol.cc_checksum(protocol.MSG_PONG, "\\x00\\x42")
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_END, restart_ck))
assert(#cc_received == recv_before_restart + 1, "restarted frame should dispatch once")
assert(cc_received[#cc_received].mtype == protocol.MSG_PONG, "restarted msg_type mismatch")
assert(cc_received[#cc_received].payload == "B", "restarted payload mismatch")
assert(cc_tr.decode_error_count == errs, "mid-frame restart must not count as error")

-- End-to-end HandleMIDICC dispatch to mpc.controlSurface.play.Hold()/Release()
-- covering both (channel, cc, value) and (self, channel, cc, value) call shapes,
-- plus helper_seen wake-up from idle 1-in-10 throttling.
local surface_events = {}
local cc_mock_mpc = {
    sequencer = {
        Playing = { value = false },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = false },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
    },
    tracks = {
        currentTrack = mock_track0,
        normalTracks = { Count = { value = 1 }, [0] = mock_track0 },
        masterTracks = { Count = { value = 0 } },
    },
    controlSurface = {
        play = {
            Hold = function() surface_events[#surface_events + 1] = "play.Hold" end,
            Release = function() surface_events[#surface_events + 1] = "play.Release" end,
        },
    },
}
local cc_hook_sent = {}
local cc_globals = {
    mpc = cc_mock_mpc,
    midiOut = {
        SendMIDISysex = function(body, port)
            cc_hook_sent[#cc_hook_sent + 1] = { body = body, port = port }
        end,
    },
    timer = { Start = function() end, Stop = function() end },
}
local cc_state = mpc_adapter.attach_mpc_hooks(cc_globals, "0.9.3")
assert(cc_globals.OnLoad(), "cc_globals OnLoad failed")
assert(cc_globals.HandleTimer() == 3, "cc_globals tick 0 poll failed")
cc_mock_mpc.sequencer.Playing.value = true
assert(cc_globals.HandleTimer() == 0, "cc_globals tick 1 should be throttled before helper_seen")

local function send_cc_frame(call_fn, msg_type, payload)
    local frame = assert(protocol.sysex_encode(msg_type, payload))
    local packed = string.sub(frame, protocol.HEADER_BYTES + 1, #frame - protocol.FOOTER_BYTES)
    local ck = protocol.cc_checksum(msg_type, packed)
    assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_START, msg_type))
    for i = 1, #packed do
        assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_DATA, string.byte(packed, i)))
    end
    assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_END, ck))
end

-- 3-arg call shape: HandleMIDICC(channel, cc, value) -> play.Hold()
send_cc_frame(
    cc_globals.HandleMIDICC,
    protocol.MSG_CMD_PRESS_BUTTON,
    string.char(mpc_adapter.BTN_PLAY, 1)
)
assert(cc_state.helper_seen == true, "HandleMIDICC must set helper_seen = true")
assert(surface_events[1] == "play.Hold", "expected controlSurface.play.Hold()")

-- Immediate unthrottled timer tick right after HandleMIDICC wake-up.
assert(cc_globals.HandleTimer() == 1, "expected immediate unthrottled poll after HandleMIDICC")

-- 4-arg method call shape: ctrl:HandleMIDICC(channel, cc, value) -> play.Release()
send_cc_frame(
    function(ch, cc, val)
        return cc_globals.kompleteKontrolS61Controls:HandleMIDICC(ch, cc, val)
    end,
    protocol.MSG_CMD_PRESS_BUTTON,
    string.char(mpc_adapter.BTN_PLAY, 0)
)
assert(surface_events[2] == "play.Release", "expected controlSurface.play.Release()")
cc_globals.OnUnload()
"""

LUA_TEST_TIER2C_BODY: Final[str] = """
local function read_u16_le(raw, pos)
    local lo, hi = string.byte(raw, pos, pos + 1)
    return lo + (hi << 8)
end

-- 1. Track param: MONITOR (MonitorMode & Monitor fallback) and SEND_1..4.
local track_a = {
    Index = { value = 0 },
    Name = { value = "Drums" },
    Volume = { value = 0.5 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    Armed = { value = true },
    MonitorMode = { value = 0 },
    Sends = {
        [1] = { value = 0.0 },
        [2] = { value = 0.0 },
        [3] = { value = 0.0 },
        [4] = { value = 0.0 },
    },
}
local track_b = {
    Index = { value = 1 },
    Name = { value = "Bass" },
    Volume = { value = 1.0 },
    Pan = { value = 0.0 },
    Mute = { value = true },
    Solo = { value = false },
    Armed = { value = false },
    Monitor = { value = 0 },
    Send1 = { value = 0.0 },
    Send2 = { value = 0.0 },
    Send3 = { value = 0.0 },
    Send4 = { value = 0.0 },
}
local master_0 = {
    Index = { value = 2 },
    Name = { value = "Master" },
    Volume = { value = 0.75 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = true },
    Armed = { value = false },
}

local tier2c_mpc = {
    sequencer = {
        Playing = { value = true },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = true },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
        SongLengthBars = { value = 32 },
        PlayheadBar = { value = 8 },
        LoopStartBar = { value = 4 },
        LoopEndBar = { value = 12 },
        PunchEnabled = { value = true },
        PunchInBar = { value = 2 },
        PunchOutBar = { value = 10 },
        currentSequence = {
            Index = { value = 3 },
            Name = { value = string.rep("S", 40) },
            BarCount = { value = 16 },
            Used = { value = true },
            Active = { value = true },
        },
    },
    tracks = {
        currentTrack = track_a,
        normalTracks = { Count = { value = 2 }, [0] = track_a, [1] = track_b },
        masterTracks = { Count = { value = 1 }, [0] = master_0 },
    },
    controlSurface = {
        qlinks = {
            [0] = { value = 99, name = string.rep("Q", 40) },
            [15] = { Value = { value = 0.5 }, Name = { value = "Cutoff" } },
        },
    },
}

local t2_out = {}
local t2_tr = transport.new(function(raw) t2_out[#t2_out + 1] = raw end)
local t2_adapter = mpc_adapter.new(t2_tr, tier2c_mpc, nil)

assert(t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MONITOR, 9)
))
assert(track_a.MonitorMode.value == 3, "MonitorMode clamp failed")
assert(t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(1, mpc_adapter.PARAM_MONITOR, 2)
))
assert(track_b.Monitor.value == 2, "Monitor fallback failed")

for s = 1, 4 do
    local pid = mpc_adapter.PARAM_SEND_1 + (s - 1)
    assert(t2_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(0, pid, 127)))
    assert(math.abs(track_a.Sends[s].value - 1.0) < 0.001, "Sends[" .. s .. "] failed")
    assert(t2_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(1, pid, 64)))
    assert(math.abs(track_b["Send" .. s].value - (64 / 127.0)) < 0.001, "Send" .. s .. " failed")
end
assert(not t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(2, mpc_adapter.PARAM_SEND_1, 64)
))
assert(not t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(2, mpc_adapter.PARAM_MONITOR, 1)
))

-- 2. Mixer bank payload (normalTracks + masterTracks).
local mx_pl, mx_err = t2_adapter:build_mixer_payload(0)
assert(mx_err == nil and #mx_pl == 2 + 3 * 3, "mixer payload len mismatch")
assert(string.byte(mx_pl, 1) == 0 and string.byte(mx_pl, 2) == 3, "mixer header mismatch")
assert(string.byte(mx_pl, 3) == mpc_adapter.TRACK_FLAG_ARMED, "mixer track0 flags mismatch")
assert(string.byte(mx_pl, 6) == mpc_adapter.TRACK_FLAG_MUTE, "mixer track1 flags mismatch")
assert(string.byte(mx_pl, 7) == 127 and string.byte(mx_pl, 8) == 0, "mixer track1 vol/pan")
assert(string.byte(mx_pl, 9) == mpc_adapter.TRACK_FLAG_SOLO, "mixer master0 flags mismatch")

local ok_mx = t2_adapter:send_mixer_state(1)
assert(ok_mx, "send_mixer_state failed")
local mx_mt, mx_dec = protocol.sysex_decode(t2_out[#t2_out])
assert(mx_mt == protocol.MSG_STATE_MIXER, "MSG_STATE_MIXER type mismatch")
assert(string.byte(mx_dec, 1) == 1 and string.byte(mx_dec, 2) == 2, "mixer offset=1 mismatch")

-- 3. Q-Link payload encoding & truncation.
local ql0, ql0_err = t2_adapter:build_qlink_payload(0)
assert(ql0_err == nil and #ql0 == 3 + 32, "qlink0 len mismatch")
assert(string.byte(ql0, 1) == 0 and string.byte(ql0, 2) == 99 and string.byte(ql0, 3) == 32)
local ql15, ql15_err = t2_adapter:build_qlink_payload(15)
assert(ql15_err == nil and string.byte(ql15, 1) == 15 and string.byte(ql15, 2) == 64)
assert(string.byte(ql15, 3) == 6 and string.sub(ql15, 4) == "Cutoff")
local ql_bad, ql_bad_err = t2_adapter:build_qlink_payload(16)
assert(ql_bad == nil and ql_bad_err == "bad_qlink_index")

-- 4. Timeline payload encoding & clamping.
local tl_pl, tl_err = t2_adapter:build_timeline_payload()
assert(tl_err == nil and #tl_pl == 13, "timeline payload len mismatch")
assert(string.byte(tl_pl, 1) == (mpc_adapter.TIMELINE_FLAG_LOOP | mpc_adapter.TIMELINE_FLAG_PUNCH))
assert(read_u16_le(tl_pl, 2) == 32, "song_length_bars mismatch")
assert(read_u16_le(tl_pl, 4) == 8, "playhead_bar mismatch")
assert(read_u16_le(tl_pl, 6) == 4 and read_u16_le(tl_pl, 8) == 12, "loop bars mismatch")
assert(read_u16_le(tl_pl, 10) == 2 and read_u16_le(tl_pl, 12) == 10, "punch bars mismatch")

-- 5. Sequence payload encoding & fallback.
local sq_pl, sq_err = t2_adapter:build_sequence_payload()
assert(sq_err == nil and #sq_pl == 5 + 32, "sequence payload len mismatch")
assert(string.byte(sq_pl, 1) == 3, "sequence_index mismatch")
assert(
    string.byte(sq_pl, 2) == (mpc_adapter.SEQUENCE_FLAG_USED | mpc_adapter.SEQUENCE_FLAG_ACTIVE)
)
assert(read_u16_le(sq_pl, 3) == 16 and string.byte(sq_pl, 5) == 32, "sequence bars/len mismatch")

-- 6. Poll state deltas across all state types + delta suppression.
local t2_poll_out = {}
local t2_poll_tr = transport.new(function(raw) t2_poll_out[#t2_poll_out + 1] = raw end)
local t2_poll = mpc_adapter.new(t2_poll_tr, tier2c_mpc, nil)
-- transport + track + mixer + 2 qlinks + timeline + sequence = 7
assert(t2_poll:poll_state_deltas() == 7 and #t2_poll_out == 7, "initial full poll count mismatch")
assert(t2_poll:poll_state_deltas() == 0 and #t2_poll_out == 7, "delta suppression failed")

tier2c_mpc.controlSurface.qlinks[0].value = 100
tier2c_mpc.sequencer.PlayheadBar.value = 9
tier2c_mpc.sequencer.currentSequence.BarCount.value = 24
assert(t2_poll:poll_state_deltas() == 3 and #t2_poll_out == 10, "incremental delta count mismatch")
assert(t2_poll:poll_state_deltas() == 0 and #t2_poll_out == 10, "post-delta suppression failed")

-- 7. Setup option sync handling & send_setup_option.
assert(t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(6, 2)))
assert(t2_poll.options[6] == 2, "MSG_SETUP_OPTION_SET store failed")
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(20, 1)))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(0)))

local sync_payload = string.char(1, 3, 2, 5, 1)
assert(t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, sync_payload))
assert(t2_poll.options[0] == 2 and t2_poll.options[1] == 5 and t2_poll.options[2] == 1)
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(2, 1, 0)))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(1, 0)))
local too_many_opts = string.char(1, 21) .. string.rep("\\x00", 21)
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, too_many_opts))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(1, 3, 0, 1)))

local ok_opt, err_opt = t2_poll:send_setup_option(4, 7)
assert(ok_opt and err_opt == nil and t2_poll.options[4] == 7, "send_setup_option failed")
local opt_mt, opt_dec = protocol.sysex_decode(t2_poll_out[#t2_poll_out])
assert(opt_mt == protocol.MSG_SETUP_OPTION_SET and opt_dec == string.char(4, 7))
local bad_opt, bad_opt_err = t2_poll:send_setup_option(20, 1)
assert(not bad_opt and bad_opt_err == "bad_option_index")

-- 8. Negative-space safety with empty / partial mpc.* tables.
local empty_out = {}
local empty_tr = transport.new(function(raw) empty_out[#empty_out + 1] = raw end)
local empty_adapter = mpc_adapter.new(empty_tr, {}, nil)
assert(empty_adapter:poll_state_deltas() == 0 and #empty_out == 0, "empty mpc poll must be 0")
assert(not empty_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(0, 1, 64)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(1, 1)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_LAUNCH_CLIP, string.char(0, 0)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_ROTATE_QLINK, string.char(0, 1, 0)))

-- Fallback sequences table lookup + active-without-used normalization.
local seq_fallback_adapter = mpc_adapter.new(empty_tr, {
    sequences = {
        ActiveIndex = { value = 1 },
        [1] = { Index = 1, Name = "Chorus", BarCount = 8, Used = false, Active = true },
    },
}, nil)
local fb_pl, fb_err = seq_fallback_adapter:build_sequence_payload()
assert(fb_err == nil and string.byte(fb_pl, 1) == 1 and string.byte(fb_pl, 2) == 0)
"""

LUA_TEST_MILESTONE2E_BODY: Final[str] = """
-- Milestone 2E: Full-Parity MPC OS 3.11 Bridge tests.
;(function()
local m2e_events = {}
local function make_btn(name)
    return {
        Hold = function() m2e_events[#m2e_events + 1] = name .. ":H" end,
        Release = function() m2e_events[#m2e_events + 1] = name .. ":R" end,
    }
end

local expected_surface_buttons = {
    { mpc_adapter.BTN_TEMPO, "tapTempo" },
    { mpc_adapter.BTN_SCALE, "padPerform" },
    { mpc_adapter.BTN_SHIFT, "shift" },
    { mpc_adapter.BTN_BROWSER, "browser" },
    { mpc_adapter.BTN_PROGRAM_EDIT, "programEdit" },
    { mpc_adapter.BTN_MAIN, "main" },
    { mpc_adapter.BTN_ERASE, "erase" },
}

local m2e_surface = { pads = {} }
for _, pair in ipairs(expected_surface_buttons) do
    m2e_surface[pair[2]] = make_btn(pair[2])
end
for pad_i = 0, 15 do
    m2e_surface.pads[pad_i] = { Colour = { value = (pad_i * 0x10000) + (pad_i * 0x100) + pad_i } }
end
m2e_surface.pads[0].Colour.value = 0xFF8040

local m2e_track0 = {
    Index = { value = 0 },
    Name = { value = "Kit 808" },
    Volume = { value = 0.5 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    Armed = { value = false },
    Colour = { value = 0x12ABEF },
    Type = { value = "Drum" },
    PresetName = { value = string.rep("P", 40) },
}
local m2e_track1 = {
    Index = { value = 1 },
    Name = { value = "Synth" },
    Volume = { value = 0.7 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    Armed = { value = false },
    Colour = { value = 0x334455 },
    Type = { value = "Plugin" },
    Preset = { value = "Juno Pad" },
}

local arp_enabled = nil
local last_time_div = nil
local last_jump_pulse = nil
local rpc_calls = {}

local m2e_mpc = {
    controlSurface = m2e_surface,
    engineMode = { CurrentMode = { value = "Main Mode" } },
    effects = {
        Dispatch = function(op, a, b)
            rpc_calls[#rpc_calls + 1] = string.format("%d:%d:%d", op, a, b)
        end,
    },
    sequencer = {
        Playing = { value = false },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = false },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
        GetEndOrLoop = function() return 3840 end,
        JumpToPulse = function(pulse) last_jump_pulse = pulse end,
        arpeggiator = {
            SetEnabled = function(en) arp_enabled = en end,
        },
        quantiser = {
            SetTimeDivision = function(div) last_time_div = div end,
        },
    },
    tracks = {
        currentTrack = m2e_track0,
        normalTracks = { Count = { value = 2 }, [0] = m2e_track0, [1] = m2e_track1 },
        masterTracks = { Count = { value = 1 }, [0] = master_0 },
    },
}

local m2e_aperture = {
    clipProperties = {
        [0] = {
            [0] = {
                State = { value = "P" },
                Colour = { value = 0x00FF22 },
                Name = { value = string.rep("C", 40) },
            },
            [2] = {
                State = { value = 81 }, -- 'Q'
                Colour = { value = 0xAABBCC },
                Name = { value = "Intro" },
            },
        },
        [5] = {
            [7] = {
                State = { value = "S" },
                Colour = { value = 0x112233 },
                Name = { value = "Outro" },
            },
        },
    },
}

local m2e_out = {}
local m2e_tr = transport.new(function(raw) m2e_out[#m2e_out + 1] = raw end)
local m2e = mpc_adapter.new(m2e_tr, m2e_mpc, m2e_aperture)

-- 1. All 17 new SURFACE_BUTTON_MAP buttons (Hold + Release).
for _, pair in ipairs(expected_surface_buttons) do
    local btn_id, btn_name = pair[1], pair[2]
    local before = #m2e_events
    assert(m2e:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(btn_id, 1)))
    assert(m2e:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(btn_id, 0)))
    assert(m2e_events[before + 1] == btn_name .. ":H", "Hold mismatch for " .. btn_name)
    assert(m2e_events[before + 2] == btn_name .. ":R", "Release mismatch for " .. btn_name)
end

-- 2. CMD_SELECT_TRACK (0x2D) + clamping.
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(1)))
assert(m2e_track0.Index.value == 1, "CMD_SELECT_TRACK index=1 failed")
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(99)))
assert(m2e_track0.Index.value == 2, "CMD_SELECT_TRACK clamp to total_tracks-1 failed")
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(0)))
assert(m2e_track0.Index.value == 0, "CMD_SELECT_TRACK reset to 0 failed")
assert(not m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, ""))

-- 3. CMD_STRIP_ACTION (0x2A): ROLL, OFF, FADER, SCRUB + invalid.
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 127, 1)
))
assert(arp_enabled == true and last_time_div == 7, "STRIP_MODE_ROLL press failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_OFF, 0, 0)
))
assert(arp_enabled == false, "STRIP_MODE_OFF must disable active roll arpeggiator")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 0, 0)
))
assert(arp_enabled == false and last_time_div == 0, "STRIP_MODE_ROLL release failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_FADER, 64, 1)
))
assert(math.abs(m2e_track0.Volume.value - (64 / 127.0)) < 0.001, "STRIP_MODE_FADER failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 127, 1)
))
assert(last_jump_pulse == 3840, "STRIP_MODE_SCRUB full end failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 0, 1)
))
assert(last_jump_pulse == 0, "STRIP_MODE_SCRUB zero failed")
assert(not m2e:handle_message(protocol.MSG_CMD_STRIP_ACTION, string.char(9, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_STRIP_ACTION, string.char(1, 0)))

-- 4. CMD_WINDOW_ACTION (0x2C): all 10 modes + malformed.
local expected_modes = {
    "Browser", "Sampler", "Sample Edit", "List Edit", "Looper",
    "Track Mixer", "Main Mode", "Grid View", "Next Sequence", "Song",
}
for action_id, mode_name in ipairs(expected_modes) do
    local payload = string.char(action_id, 0, 0, 0, 0)
    assert(m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, payload))
    assert(m2e_mpc.engineMode.CurrentMode.value == mode_name, "window mode mismatch: " .. mode_name)
end
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(0, 0, 0, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(11, 0, 0, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(1, 0, 0)))

-- 5. CMD_EFFECTS_RPC (0x2B): valid op range + malformed.
assert(m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 2, 3)))
assert(rpc_calls[1] == "1:2:3", "CMD_EFFECTS_RPC dispatch failed")
assert(m2e.last_effects_rpc.op == 1 and m2e.last_effects_rpc.arg_b == 3)
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(0, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(17, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 2)))

-- 6. build_track_meta_payload (0x2E) + pstring truncation + Preset fallback.
local tm0, tm0_err = m2e:build_track_meta_payload(0)
assert(tm0_err == nil, "build_track_meta_payload(0) failed")
assert(string.byte(tm0, 1) == 0 and string.byte(tm0, 2) == 0x12)
assert(string.byte(tm0, 3) == 0xAB and string.byte(tm0, 4) == 0xEF)
local tlen0 = string.byte(tm0, 5)
assert(tlen0 == 4 and string.sub(tm0, 6, 9) == "Drum", "track_meta type pstring mismatch")
local plen0 = string.byte(tm0, 10)
assert(plen0 == 32 and #tm0 == 4 + 1 + 4 + 1 + 32, "track_meta preset truncation mismatch")

local tm1, tm1_err = m2e:build_track_meta_payload(1)
assert(tm1_err == nil and string.byte(tm1, 1) == 1 and string.byte(tm1, 2) == 0x33)
assert(string.sub(tm1, 6, 11) == "Plugin" and string.sub(tm1, 13, 20) == "Juno Pad")
local tm_bad, tm_bad_err = m2e:build_track_meta_payload(300)
assert(tm_bad == nil and tm_bad_err == "bad_track_index")

-- 7. build_clip_payload (0x28) + truncation + bounds.
local cl00, cl00_err = m2e:build_clip_payload(0, 0)
assert(cl00_err == nil and #cl00 == 7 + 32, "clip(0,0) len mismatch")
assert(string.byte(cl00, 1) == 0 and string.byte(cl00, 2) == 0)
assert(string.byte(cl00, 3) == string.byte("P") and string.byte(cl00, 5) == 0xFF)
assert(string.byte(cl00, 7) == 32, "clip(0,0) name truncation mismatch")
local cl02, cl02_err = m2e:build_clip_payload(0, 2)
assert(cl02_err == nil and string.byte(cl02, 3) == 81 and string.sub(cl02, 8) == "Intro")
local cl_oob, cl_oob_err = m2e:build_clip_payload(6, 0)
assert(cl_oob == nil and cl_oob_err == "bad_clip_coord")
local cl_oob2, cl_oob2_err = m2e:build_clip_payload(0, 8)
assert(cl_oob2 == nil and cl_oob2_err == "bad_clip_coord")

-- 8. build_key_lights_payload (0x29) on Drum vs non-Drum track (strictly 7-bit NI palette).
local kl, kl_err = m2e:build_key_lights_payload()
assert(kl_err == nil and #kl == 3 + 16, "key_lights drum payload len mismatch")
assert(string.byte(kl, 1) == 36 and string.byte(kl, 2) == 1 and string.byte(kl, 3) == 16)
for i = 4, #kl do
    local b = string.byte(kl, i)
    assert(b >= 0 and b <= 127, "drum key_lights byte out of 7-bit range: " .. b)
end
assert(string.byte(kl, 4) >= 73 and string.byte(kl, 4) <= 121, "pad 0 lit palette range")

m2e_track0.Index.value = 1 -- switches resolved track to m2e_track1 (Plugin)
local kl_scale, kl_sc_err = m2e:build_key_lights_payload()
assert(kl_sc_err == nil and #kl_scale == 3 + 49, "key_lights scale payload len mismatch")
assert(string.byte(kl_scale, 1) == 36 and string.byte(kl_scale, 2) == 0)
assert(string.byte(kl_scale, 3) == 49, "key_lights scale count mismatch")
for i = 4, #kl_scale do
    local b = string.byte(kl_scale, i)
    assert(b >= 0 and b <= 127, "scale key_lights byte out of 7-bit range: " .. b)
end
assert(string.byte(kl_scale, 4) == 5, "C root key must be red (5)")
m2e_track0.Index.value = 0

-- 9. poll_state_deltas() covers track_meta + timeline + 3 clips + key_lights + delta suppression.
-- transport(1) + track(1) + track_meta(1) + mixer(1) + timeline(1) + clips(3) + key_lights(1) = 9
assert(m2e:poll_state_deltas() == 9 and #m2e_out == 9, "m2e initial poll count mismatch")
assert(m2e:poll_state_deltas() == 0 and #m2e_out == 9, "m2e delta suppression failed")

m2e_track0.Colour.value = 0xCAFE01
m2e_aperture.clipProperties[5][7].State.value = "P"
m2e_surface.pads[0].Colour.value = 0x0000FF
assert(m2e:poll_state_deltas() == 3 and #m2e_out == 12, "m2e incremental delta count mismatch")
assert(m2e:poll_state_deltas() == 0 and #m2e_out == 12, "m2e post-delta suppression failed")

-- 10. Negative-space safety on empty/partial mpc.* tables for all new commands & builders.
assert(not empty_adapter:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(0)))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 64, 1)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_FADER, 64, 1)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 64, 1)
))
assert(empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_OFF, 0, 0)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_WINDOW_ACTION, string.char(1, 0, 0, 0, 0)
))
assert(empty_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 0, 0)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(0, 0, 0)))
assert(empty_adapter:build_track_meta_payload(0) == nil)
assert(empty_adapter:build_clip_payload(0, 0) == nil)
assert(empty_adapter:build_key_lights_payload() == nil)
assert(empty_adapter:build_song_payload() == nil)
assert(empty_adapter:build_sound_knob_payload(0) == nil)
end)()
"""

LUA_TEST_MILESTONE3C_BODY: Final[str] = """
-- Milestone 3C: Startup Project Detection, Project RPCs, Song & Sound Knob Polling.
;(function()
-- 1. Select Project detection: normalTracks.Count == 0 emits MSG_STATE_MIXER (0, 0),
--    while empty {} still returns nil, "missing_tracks".
local empty_mx, empty_mx_err = empty_adapter:build_mixer_payload(0)
assert(empty_mx == nil and empty_mx_err == "missing_tracks", "empty {} must fail missing_tracks")

local proj_sel_out = {}
local proj_sel_tr = transport.new(function(raw) proj_sel_out[#proj_sel_out + 1] = raw end)
local proj_sel_mpc = {
    tracks = {
        normalTracks = { Count = { value = 0 } },
        masterTracks = { Count = { value = 0 } },
    },
}
local proj_sel_adapter = mpc_adapter.new(proj_sel_tr, proj_sel_mpc, nil)
local ps_mx, ps_mx_err = proj_sel_adapter:build_mixer_payload(0)
assert(ps_mx_err == nil and ps_mx == string.char(0, 0), "0 tracks must emit (0, 0) mixer payload")
assert(proj_sel_adapter:poll_state_deltas() == 1 and #proj_sel_out == 1, "select project poll")
local ps_mt, ps_dec = protocol.sysex_decode(proj_sel_out[1])
assert(ps_mt == protocol.MSG_STATE_MIXER and ps_dec == string.char(0, 0), "select project wire")
assert(proj_sel_adapter:poll_state_deltas() == 0, "select project delta suppression")

-- Absent masterTracks with normalTracks.Count == 0 also emits (0, 0).
local proj_sel_no_master = mpc_adapter.new(proj_sel_tr, {
    tracks = { normalTracks = { Count = { value = 0 } } },
}, nil)
local ps_nm, ps_nm_err = proj_sel_no_master:build_mixer_payload(0)
assert(ps_nm_err == nil and ps_nm == string.char(0, 0), "absent masterTracks must emit (0, 0)")
end)()

;(function()
-- 2. CMD_EFFECTS_RPC: op 1 (New / OpenEmptyProject / emptyProject.Hold+Release),
--    op 2 (Open), op 3 (Save).
local proj_events = {}
local proj_tr = transport.new(function() end)
local proj_adapter = mpc_adapter.new(proj_tr, {
    project = {
        New = function() proj_events[#proj_events + 1] = "project.New" end,
        Open = function(idx) proj_events[#proj_events + 1] = "project.Open:" .. idx end,
        Save = function() proj_events[#proj_events + 1] = "project.Save" end,
    },
    effects = {
        Dispatch = function(op) proj_events[#proj_events + 1] = "fx:" .. op end,
    },
}, nil)
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0)))
assert(proj_adapter.last_effects_rpc.op == 1, "op 1 last_effects_rpc")
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 5, 0)))
assert(proj_adapter.last_effects_rpc.op == 2 and proj_adapter.last_effects_rpc.arg_a == 5)
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(3, 0, 0)))
assert(proj_adapter.last_effects_rpc.op == 3, "op 3 last_effects_rpc")
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 0, 0)))
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(8, 1, 2)))
assert(proj_events[1] == "project.New", "expected project.New")
assert(proj_events[2] == "project.Open:5", "expected project.Open:5")
assert(proj_events[3] == "fx:3", "op 3 SELECT_ITEM must NOT call project.Save()")
assert(proj_events[4] == "project.Save", "expected project.Save for op 4")
assert(proj_events[5] == "fx:8", "expected effects.Dispatch fallback for op 8")

-- op 1 fallback chain: ui.OpenEmptyProject() then controlSurface.emptyProject.Hold/Release().
local ui_events = {}
local ui_adapter = mpc_adapter.new(proj_tr, {
    ui = {
        OpenEmptyProject = function() ui_events[#ui_events + 1] = "ui.OpenEmptyProject" end,
    },
}, nil)
assert(ui_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0)))
assert(ui_events[1] == "ui.OpenEmptyProject", "expected ui.OpenEmptyProject")

local surf_events = {}
local surf_adapter = mpc_adapter.new(proj_tr, {
    controlSurface = {
        emptyProject = {
            Hold = function() surf_events[#surf_events + 1] = "empty.Hold" end,
            Release = function() surf_events[#surf_events + 1] = "empty.Release" end,
        },
    },
}, nil)
assert(surf_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0)))
assert(surf_events[1] == "empty.Hold" and surf_events[2] == "empty.Release")
end)()

;(function()
-- 3. STATE_SONG (0x27) & STATE_SOUND_KNOB (0x23) encoding + delta suppression.
local s3c_out = {}
local s3c_tr = transport.new(function(raw) s3c_out[#s3c_out + 1] = raw end)
local s3c_mpc = {
    song = {
        steps = {
            Count = { value = 2 },
            [0] = { SequenceIndex = { value = 0 }, RepeatCount = { value = 4 } },
            [1] = { SequenceIndex = { value = 20 }, RepeatCount = { value = 120 } },
        },
    },
    sound = {
        knobs = {
            [0] = {
                Name = { value = string.rep("K", 60) },
                ValueText = { value = "50%" },
                BarPermille = { value = 500 },
                Bipolar = { value = true },
            },
            [7] = {
                Name = { value = "Reso" },
                ValueText = { value = "75%" },
                Value = { value = 0.75 },
            },
        },
    },
}
local s3c = mpc_adapter.new(s3c_tr, s3c_mpc, nil)

local song_pl, song_err = s3c:build_song_payload()
assert(song_err == nil and #song_pl == 1 + 2 * 2, "song payload len mismatch")
assert(string.byte(song_pl, 1) == 2, "song step_count mismatch")
assert(string.byte(song_pl, 2) == 0 and string.byte(song_pl, 3) == 4, "song step 0 mismatch")
assert(string.byte(song_pl, 4) == 15 and string.byte(song_pl, 5) == 99, "song step 1 clamp")

local sk0, sk0_err = s3c:build_sound_knob_payload(0)
assert(sk0_err == nil and string.byte(sk0, 1) == 0, "sound knob 0 index mismatch")
assert(
    string.byte(sk0, 2) == (mpc_adapter.KNOB_FLAG_USED | mpc_adapter.KNOB_FLAG_BIPOLAR),
    "sound knob 0 flags mismatch"
)
assert(read_u16_le(sk0, 3) == 500, "sound knob 0 bar_permille mismatch")
assert(string.byte(sk0, 5) == 47, "sound knob 0 name truncation mismatch")
assert(string.byte(sk0, 5 + 47 + 1) == 3, "sound knob 0 value_text len mismatch")
assert(string.sub(sk0, 5 + 47 + 2) == "50%", "sound knob 0 value_text mismatch")

local sk7, sk7_err = s3c:build_sound_knob_payload(7)
assert(sk7_err == nil and string.byte(sk7, 1) == 7, "sound knob 7 index mismatch")
assert(string.byte(sk7, 2) == mpc_adapter.KNOB_FLAG_USED, "sound knob 7 flags mismatch")
assert(read_u16_le(sk7, 3) == 750, "sound knob 7 float scale mismatch")
local sk_bad, sk_bad_err = s3c:build_sound_knob_payload(8)
assert(sk_bad == nil and sk_bad_err == "bad_sound_knob_index", "expected bad_sound_knob_index")

-- Poll deltas: 1 song + 2 sound knobs = 3 messages, then 0 on repeat.
assert(s3c:poll_state_deltas() == 3 and #s3c_out == 3, "s3c initial poll count mismatch")
assert(s3c:poll_state_deltas() == 0 and #s3c_out == 3, "s3c delta suppression failed")

s3c_mpc.song.steps[0].RepeatCount.value = 8
s3c_mpc.sound.knobs[0].BarPermille.value = 600
assert(s3c:poll_state_deltas() == 2 and #s3c_out == 5, "s3c incremental delta count mismatch")
assert(s3c:poll_state_deltas() == 0 and #s3c_out == 5, "s3c post-delta suppression failed")

-- Fallback sequencer.songSteps (1-indexed).
local seq_song_adapter = mpc_adapter.new(s3c_tr, {
    sequencer = {
        songSteps = {
            { sequenceIndex = 2, repeatCount = 3 },
        },
    },
}, nil)
local seq_song_pl, seq_song_err = seq_song_adapter:build_song_payload()
assert(seq_song_err == nil and #seq_song_pl == 3, "sequencer.songSteps fallback len mismatch")
assert(
    string.byte(seq_song_pl, 1) == 1
        and string.byte(seq_song_pl, 2) == 2
        and string.byte(seq_song_pl, 3) == 3,
    "sequencer.songSteps fallback values mismatch"
)
end)()
"""

LUA_TEST_USERDATA_PROJECT_BODY: Final[str] = """
-- MPC OS 3.11 C++ userdata compatibility + deferred HandleTimer project loading
-- + resolve_project_path across projects / demos / templates.
;(function()
local real_type = type
local real_dofile = dofile
local function ud_obj(tbl)
    return setmetatable(tbl, { __ud = true })
end
local function ud_fn(fn)
    return setmetatable({}, {
        __ud = true,
        __call = function(_, ...) return fn(...) end,
    })
end

local ok_ud, ud_err = pcall(function()
    _G.type = function(v)
        if real_type(v) == "table" then
            local mt = getmetatable(v)
            if mt and mt.__ud then
                return "userdata"
            end
        end
        return real_type(v)
    end
    _G.dofile = function(path)
        if path == "/tmp/s61fx/projects.lua" then
            return {
                { "Song1", "/media/Song1.xpj" },
                demos = { { "Demo1", "/media/Demo1.xpj" } },
                templates = { { "Tpl1", "/media/Tpl1.xpj" } },
                next_version = "/media/Song1_v2.xpj",
            }
        end
        return real_dofile(path)
    end

    local ud_events = {}
    local ud_sent = {}
    local ud_cc_regs = {}
    local ud_aperture_calls = {}
    local ud_timer_ms = nil
    local ud_count_in_enabled = false
    local ud_track0 = ud_obj({
        Index = ud_obj({ value = 0 }),
        Name = ud_obj({ value = "UD Track" }),
        Volume = ud_obj({ value = 0.5 }),
        Pan = ud_obj({ value = 0.5 }),
        Mute = ud_obj({ value = false }),
        Solo = ud_obj({ value = false }),
        Armed = ud_obj({ value = true }),
    })
    local ud_mpc = ud_obj({
        controlSurface = ud_obj({
            playStart = ud_obj({
                Hold = ud_fn(function() ud_events[#ud_events + 1] = "playStart.Hold" end),
                Release = ud_fn(function() ud_events[#ud_events + 1] = "playStart.Release" end),
            }),
        }),
        sequencer = ud_obj({
            Playing = ud_obj({ value = false }),
            RecordState = ud_obj({ value = 0 }),
            OverdubState = ud_obj({ value = 0 }),
            Loop = ud_obj({ value = false }),
            MetronomeEnabled = ud_obj({ value = false }),
            GetBPM = ud_fn(function() return 128.0 end),
            PlayheadPosition = ud_fn(function() return 480 end),
            GetCountInEnable = ud_fn(function() return ud_count_in_enabled end),
            SetCountInEnable = ud_fn(function(en)
                ud_count_in_enabled = en
                ud_events[#ud_events + 1] = "CountIn:" .. tostring(en)
            end),
        }),
        tracks = ud_obj({
            currentTrack = ud_track0,
            normalTracks = ud_obj({ Count = ud_obj({ value = 1 }), [0] = ud_track0 }),
            masterTracks = ud_obj({ Count = ud_obj({ value = 0 }) }),
            SetInsertEnabled = ud_fn(function(tname, slot, en)
                ud_events[#ud_events + 1] = string.format(
                    "SetInsertEnabled:%s:%d:%s", tname, slot, tostring(en)
                )
            end),
            SetGlobalInsertEnabled = ud_fn(function(tname, en)
                ud_events[#ud_events + 1] = string.format(
                    "SetGlobalInsertEnabled:%s:%s", tname, tostring(en)
                )
            end),
        }),
        engineMode = ud_obj({
            CurrentMode = ud_obj({ value = "Startup Wizard" }),
            CurrentPopup = ud_obj({ value = "New Project" }),
            RequestModeChange = ud_fn(function(mode)
                ud_events[#ud_events + 1] = "mode:" .. tostring(mode)
            end),
        }),
        ui = ud_obj({
            popups = ud_obj({
                CloseCurrentPopup = ud_fn(function()
                    ud_events[#ud_events + 1] = "close_popup"
                end),
            }),
        }),
        project = ud_obj({
            New = ud_fn(function(arg)
                ud_events[#ud_events + 1] = "New:" .. tostring(arg)
            end),
            Load = ud_fn(function(path)
                ud_events[#ud_events + 1] = "Load:" .. tostring(path)
            end),
            Save = ud_fn(function(path)
                ud_events[#ud_events + 1] = "Save:" .. tostring(path)
            end),
            SaveTrackFXRack = ud_fn(function(tname, path)
                ud_events[#ud_events + 1] = "SaveRack:" .. tostring(tname) .. ":" .. tostring(path)
            end),
        }),
    })
    local ud_midi_out = ud_obj({
        SendMIDISysex = ud_fn(function(body, port)
            ud_sent[#ud_sent + 1] = { body = body, port = port }
        end),
    })
    local ud_timer = ud_obj({
        Start = ud_fn(function(ms) ud_timer_ms = ms end),
        Stop = ud_fn(function() ud_events[#ud_events + 1] = "timer.Stop" end),
    })
    local ud_aperture = ud_obj({
        SetFollowsTUI = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetFollowsTUI:" .. tostring(v)
        end),
        SetFollowsTUIActiveMatrix = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetFollowsTUIActiveMatrix:" .. tostring(v)
        end),
        SetColumns = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetColumns:" .. tostring(v)
        end),
        SetRows = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetRows:" .. tostring(v)
        end),
        SetLabel = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetLabel:" .. tostring(v)
        end),
        Hide = ud_fn(function()
            ud_events[#ud_events + 1] = "aperture.Hide"
        end),
    })
    local ud_ctrl = {
        midiOut = ud_midi_out,
        timer = ud_timer,
        clipMatrixAperture = ud_aperture,
        mappings = ud_obj({
            script = ud_obj({
                AddCCToScript = ud_fn(function(ch, cc)
                    ud_cc_regs[#ud_cc_regs + 1] = string.format("%d:%d", ch, cc)
                end),
            }),
        }),
    }

    -- Verify transport.mpc_sysex_sender accepts userdata midi_out & SendMIDISysex.
    local ud_sender = transport.mpc_sysex_sender(ud_midi_out, 0)
    ud_sender(assert(protocol.sysex_encode(protocol.MSG_HELLO, "")))
    assert(#ud_sent == 1, "userdata mpc_sysex_sender failed")

    local ud_globals = { mpc = ud_mpc, kompleteKontrolS61Controls = ud_ctrl }
    mpc_adapter.attach_mpc_hooks(ud_globals, "0.9.3")
    local ok_l, err_l = ud_globals.OnLoad()
    assert(ok_l and err_l == nil, "userdata OnLoad failed: " .. tostring(err_l))
    assert(ud_timer_ms == 40, "userdata timer.Start not called")
    -- Verify AddCCToScript(0, 114/115/116) registration.
    assert(#ud_cc_regs == 3, "expected 3 AddCCToScript calls")
    assert(ud_cc_regs[1] == "0:114" and ud_cc_regs[2] == "0:115" and ud_cc_regs[3] == "0:116")
    -- Verify clipMatrixAperture configuration in OnLoad.
    assert(ud_aperture_calls[1] == "SetFollowsTUI:false", "SetFollowsTUI mismatch")
    assert(ud_aperture_calls[2] == "SetFollowsTUIActiveMatrix:false", "SetFollowsTUIActiveMatrix")
    assert(ud_aperture_calls[3] == "SetColumns:6", "SetColumns mismatch")
    assert(ud_aperture_calls[4] == "SetRows:8", "SetRows mismatch")
    assert(ud_aperture_calls[5] == "SetLabel:S61", "SetLabel mismatch")
    assert(ud_globals.HandleTimer() == 3, "userdata initial HandleTimer poll mismatch")

    local function send_ud_cc(msg_type, payload)
        local frame = assert(protocol.sysex_encode(msg_type, payload))
        local packed = string.sub(frame, protocol.HEADER_BYTES + 1, #frame - protocol.FOOTER_BYTES)
        local ck = protocol.cc_checksum(msg_type, packed)
        assert(ud_globals.HandleMIDICC(0, protocol.CC_FRAME_START, msg_type))
        for i = 1, #packed do
            assert(ud_globals.HandleMIDICC(0, protocol.CC_FRAME_DATA, string.byte(packed, i)))
        end
        assert(ud_globals.HandleMIDICC(0, protocol.CC_FRAME_END, ck))
    end

    -- op 1 (New Project): must NOT execute inside HandleMIDICC, MUST run on HandleTimer.
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0))
    assert(#ud_events == 0, "project.New must be deferred until HandleTimer")
    ud_globals.HandleTimer()
    assert(ud_events[1] == "New:true", "expected project.New(true), got " .. tostring(ud_events[1]))
    assert(ud_events[2] == "close_popup", "expected CloseCurrentPopup")
    assert(ud_events[3] == "mode:Main Mode", "expected RequestModeChange('Main Mode')")

    -- op 2 (Load): projects[1], demos[1], templates[1] via resolve_project_path on HandleTimer.
    local expected_paths = {
        { 1, "/media/Song1.xpj" },
        { 2, "/media/Demo1.xpj" },
        { 3, "/media/Tpl1.xpj" },
    }
    for _, case in ipairs(expected_paths) do
        local before = #ud_events
        send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, case[1], 0))
        assert(#ud_events == before, "project.Load must be deferred until HandleTimer")
        ud_globals.HandleTimer()
        assert(
            ud_events[before + 1] == "Load:" .. case[2],
            "expected Load:" .. case[2] .. ", got " .. tostring(ud_events[before + 1])
        )
        assert(ud_events[before + 2] == "close_popup", "expected CloseCurrentPopup after Load")
        assert(ud_events[before + 3] == "mode:Main Mode", "expected Main Mode after Load")
    end

    -- op 4 (SAVE_VERSION): deferred until HandleTimer, uses next_version path.
    local before_sv = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 0, 0))
    assert(#ud_events == before_sv, "SAVE_VERSION must be deferred until HandleTimer")
    ud_globals.HandleTimer()
    assert(
        ud_events[before_sv + 1] == "Save:/media/Song1_v2.xpj",
        "expected Save:/media/Song1_v2.xpj, got " .. tostring(ud_events[before_sv + 1])
    )

    -- op 6 (FX_BYPASS): slot 2 off and global (arg_a == 4) on.
    local before_fx = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(6, 2, 0))
    assert(
        ud_events[before_fx + 1] == "SetInsertEnabled:UD Track:2:false",
        "expected SetInsertEnabled:UD Track:2:false"
    )
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(6, 4, 1))
    assert(
        ud_events[before_fx + 2] == "SetGlobalInsertEnabled:UD Track:true",
        "expected SetGlobalInsertEnabled:UD Track:true"
    )

    -- op 7 (FX_PRESET): calls SaveTrackFXRack safely on userdata.
    local before_pr = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 0, 0))
    assert(
        ud_events[before_pr + 1] == "SaveRack:UD Track:/tmp/s61fx/rack.xtx",
        "expected SaveTrackFXRack call"
    )

    -- PLAY_START (26): controlSurface.playStart.Hold()/Release()
    local before_ps = #ud_events
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 1))
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 0))
    assert(ud_events[before_ps + 1] == "playStart.Hold", "expected playStart.Hold")
    assert(ud_events[before_ps + 2] == "playStart.Release", "expected playStart.Release")

    -- COUNT_IN (27): toggles GetCountInEnable/SetCountInEnable
    local before_ci = #ud_events
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1))
    assert(ud_events[before_ci + 1] == "CountIn:true", "expected CountIn:true")
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1))
    assert(ud_events[before_ci + 2] == "CountIn:false", "expected CountIn:false")

    -- Fallbacks on userdata: PlayFromStart and sequencer.CountIn.value toggle.
    local fb_events = {}
    local fb_mpc = ud_obj({
        sequencer = ud_obj({
            PlayFromStart = ud_fn(function() fb_events[#fb_events + 1] = "PlayFromStart" end),
            CountIn = ud_obj({ value = false }),
        }),
    })
    local fb_tr = transport.new(function() end)
    local fb_adp = mpc_adapter.new(fb_tr, fb_mpc, nil)
    assert(fb_adp:handle_message(
        protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 1)
    ))
    assert(fb_events[1] == "PlayFromStart", "expected sequencer.PlayFromStart fallback")
    assert(fb_adp:handle_message(
        protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1)
    ))
    assert(fb_mpc.sequencer.CountIn.value == true, "expected sequencer.CountIn.value toggle")

    ud_globals.OnUnload()
    assert(ud_events[#ud_events - 1] == "timer.Stop", "expected userdata timer.Stop on OnUnload")
    assert(ud_events[#ud_events] == "aperture.Hide", "expected aperture.Hide on OnUnload")
end)
_G.type = real_type
_G.dofile = real_dofile
assert(ok_ud, tostring(ud_err))
end)()
"""

LUA_TEST_MPC311_PARITY_BODY: Final[str] = """
-- MPC OS 3.11 Exact-Parity Regression Tests (P0 audit fixes).
;(function()
local ev = {}
local real_dofile = dofile
local ok_p, err_p = pcall(function()
    _G.dofile = function(path)
        if path == "/tmp/s61fx/scale.lua" then
            return { "D", "Natural Minor" }
        elseif path == "/tmp/s61fx/projects.lua" then
            return {
                { "Beat", "/media/Beat.xpj", 0, 0, "/media/Beat_v3.xpj" },
            }
        end
        return real_dofile(path)
    end

    local function forbid_hold(name)
        return {
            Hold = function() error("FORBIDDEN Hold() called on " .. name) end,
            Release = function() error("FORBIDDEN Release() called on " .. name) end,
            Press = function() ev[#ev + 1] = name .. ".Press" end,
        }
    end

    local cur_mode = "Main Mode"
    local cur_popup = "No Popup"
    local cur_auto = "Read"
    local arp_state = false
    local drum_track = {
        Index = { value = 0 },
        Name = { value = "Kit 1" },
        Type = { value = "Drum" },
        Colour = { value = 0xFF0000 },
        PluginPresetName = { value = "MPC311 Preset" },
        PresetName = { value = "Legacy Preset" },
        NextPluginPreset = function() ev[#ev + 1] = "NextPluginPreset" end,
        PrevPluginPreset = function() ev[#ev + 1] = "PrevPluginPreset" end,
    }
    local audio_track = {
        Index = { value = 1 },
        Name = { value = "Vocal" },
        Type = { value = "Audio" },
    }
    local plugin_track = {
        Index = { value = 2 },
        Name = { value = "Lead" },
        Type = { value = "Plugin" },
        PluginPresetName = { value = "Saw Lead" },
    }
    local v_pads = {}
    for i = 0, 15 do
        v_pads[i] = { Colour = { value = (i == 0) and 0xFF0000 or 0 } }
    end

    local p_mpc = {
        controlSurface = {
            fullLevel = forbid_hold("fullLevel"),
            tc = forbid_hold("tc"),
            automation = forbid_hold("automation"),
            arp = forbid_hold("arp"),
            scene = forbid_hold("scene"),
            pattern = forbid_hold("pattern"),
            mixer = forbid_hold("mixer"),
            instance = forbid_hold("instance"),
            midi = forbid_hold("midi"),
            menu = forbid_hold("menu"),
            shift = { Hold = function() end, Release = function() end },
            pads = { virtual = v_pads },
            qlinks = {
                [0] = {
                    TargetName = { value = "SEQUENCE LENGTH" },
                    DisplayValue = { value = "8 Bars" },
                },
                [1] = {
                    TargetName = { value = "SEQUENCE LOOP START" },
                    DisplayValue = { value = "2" },
                },
                [2] = {
                    TargetName = { value = "SEQUENCE LOOP END" },
                    DisplayValue = { value = "6" },
                },
            },
        },
        project = {
            GlobalAutomationFilterType = {
                value = "Read",
            },
            Save = function(path) ev[#ev + 1] = "Save:" .. tostring(path) end,
            Load = function(path) ev[#ev + 1] = "Load:" .. tostring(path) end,
        },
        sequencer = {
            arpeggiator = {
                SetEnabled = function(en)
                    arp_state = en
                    ev[#ev + 1] = "arp:" .. tostring(en)
                end,
            },
            Loop = { value = true },
        },
        engineMode = {
            CurrentMode = { value = cur_mode },
            CurrentPopup = { value = cur_popup },
            RequestModeChange = function(m)
                cur_mode = m
                p_mpc_ref.engineMode.CurrentMode.value = m
                ev[#ev + 1] = "mode:" .. m
            end,
        },
        ui = {
            popups = {
                CloseCurrentPopup = function() ev[#ev + 1] = "CloseCurrentPopup" end,
            },
        },
        tracks = {
            currentTrack = drum_track,
            normalTracks = {
                Count = { value = 3 },
                [0] = drum_track,
                [1] = audio_track,
                [2] = plugin_track,
            },
            masterTracks = { Count = { value = 0 } },
            SetTrackMonitorState = function(name, mode)
                ev[#ev + 1] = string.format("SetTrackMonitorState:%s:%d", name, mode)
            end,
        },
    }
    p_mpc_ref = p_mpc
    local p_tr = transport.new(function() end)
    local p_adp = mpc_adapter.new(p_tr, p_mpc, nil)

    local function press_btn(bid, st)
        return p_adp:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(bid, st))
    end

    -- 1. BTN_FIXED_VEL calls Press() on press only (NEVER Hold/Release).
    assert(press_btn(mpc_adapter.BTN_FIXED_VEL, 1))
    assert(press_btn(mpc_adapter.BTN_FIXED_VEL, 0))
    assert(ev[#ev] == "fullLevel.Press", "BTN_FIXED_VEL must call fullLevel.Press()")

    -- 2. BTN_QUANTIZE calls tc.Press() on release only (NEVER Hold on press).
    local n_before_tc = #ev
    assert(press_btn(mpc_adapter.BTN_QUANTIZE, 1))
    assert(#ev == n_before_tc, "BTN_QUANTIZE must do nothing on press")
    assert(press_btn(mpc_adapter.BTN_QUANTIZE, 0))
    assert(ev[#ev] == "tc.Press", "BTN_QUANTIZE must call tc.Press() on release")

    -- 3. BTN_AUTO toggles GlobalAutomationFilterType (NEVER automation.Hold()).
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Write", "BTN_AUTO Read->Write failed")
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Read", "BTN_AUTO Write->Read failed")
    assert(press_btn(mpc_adapter.BTN_SHIFT, 1))
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Off", "Shift+BTN_AUTO -> Off failed")
    assert(press_btn(mpc_adapter.BTN_SHIFT, 0))

    -- 4. BTN_ARP toggles arpeggiator.SetEnabled (NEVER arp.Hold()).
    assert(press_btn(mpc_adapter.BTN_ARP, 1))
    assert(arp_state == true and ev[#ev] == "arp:true", "BTN_ARP enable failed")
    assert(press_btn(mpc_adapter.BTN_ARP, 1))
    assert(arp_state == false and ev[#ev] == "arp:false", "BTN_ARP disable failed")

    -- 5. Mode toggle buttons (Scene/Pattern/Mixer/Instance/MIDI) + Setup no-op + Preset Up/Down.
    local mode_cases = {
        { mpc_adapter.BTN_SCENE, "Clip Matrix" },
        { mpc_adapter.BTN_PATTERN, "Grid View" },
        { mpc_adapter.BTN_MIXER, "Track Mixer" },
        { mpc_adapter.BTN_INSTANCE, "Next Sequence" },
        { mpc_adapter.BTN_MIDI, "Sampler" },
    }
    for _, mc in ipairs(mode_cases) do
        assert(press_btn(mc[1], 1))
        assert(p_mpc.engineMode.CurrentMode.value == mc[2], "mode enter failed: " .. mc[2])
        assert(press_btn(mc[1], 1))
        assert(p_mpc.engineMode.CurrentMode.value == "Main Mode", "mode toggle back failed")
    end
    assert(press_btn(mpc_adapter.BTN_SETUP, 1))
    assert(press_btn(mpc_adapter.BTN_PRESET_UP, 1))
    assert(ev[#ev] == "NextPluginPreset", "BTN_PRESET_UP failed")
    assert(press_btn(mpc_adapter.BTN_PRESET_DOWN, 1))
    assert(ev[#ev] == "PrevPluginPreset", "BTN_PRESET_DOWN failed")

    -- 6. finish_project_open skips RequestModeChange when CurrentPopup == "MPC Question".
    p_mpc.engineMode.CurrentMode.value = "Startup Wizard"
    p_mpc.engineMode.CurrentPopup.value = "MPC Question"
    local before_q = #ev
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 1, 0)))
    assert(ev[before_q + 1] == "Load:/media/Beat.xpj" and #ev == before_q + 1,
        "finish_project_open must NOT switch mode during MPC Question popup")

    -- 7. PARAM_MONITOR calls SetTrackMonitorState and skips Audio tracks.
    local mon_ok = p_adp:handle_message(
        protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MONITOR, 2))
    assert(mon_ok)
    assert(ev[#ev] == "SetTrackMonitorState:Kit 1:2", "PARAM_MONITOR SetTrackMonitorState failed")
    local mon_audio = p_adp:handle_message(
        protocol.MSG_CMD_TRACK_PARAM, string.char(1, mpc_adapter.PARAM_MONITOR, 1))
    assert(not mon_audio)

    -- 8. build_track_meta_payload prefers PluginPresetName over PresetName.
    local tm, tm_err = p_adp:build_track_meta_payload(0)
    assert(tm_err == nil and string.find(tm, "MPC311 Preset", 1, true) ~= nil,
        "build_track_meta_payload must prefer PluginPresetName")

    -- 9. build_timeline_payload reads Q-Links SEQUENCE LENGTH / LOOP START / LOOP END.
    local tl, tl_err = p_adp:build_timeline_payload()
    assert(tl_err == nil and #tl == 13, "Q-Link timeline payload failed")
    assert(read_u16_le(tl, 2) == 8 and read_u16_le(tl, 6) == 2 and read_u16_le(tl, 8) == 6,
        "Q-Link timeline bar values mismatch")

    -- 10. build_key_lights_payload: Drum (pads.virtual) + Scale (/tmp/s61fx/scale.lua), all <= 127.
    local dkl, dkl_err = p_adp:build_key_lights_payload()
    assert(dkl_err == nil and #dkl == 3 + 16, "virtual pads key lights len mismatch")
    assert(string.byte(dkl, 4) == 73 and string.byte(dkl, 5) == 1, "pad 0 red=73, pad 1 off=1")
    drum_track.Index.value = 2 -- plugin_track
    local skl, skl_err = p_adp:build_key_lights_payload()
    assert(skl_err == nil and #skl == 3 + 49, "scale key lights len mismatch")
    -- D Natural Minor: note 36=C (10 semitones from D -> in-scale=21), note 38=D (root=5)
    assert(string.byte(skl, 4) == 21 and string.byte(skl, 6) == 5, "D Natural Minor scale mismatch")

    -- 11. CMD_EFFECTS_RPC op=3 does NOT save; op=4 saves project[5] from projects.lua.
    local before_op3 = #ev
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(3, 1, 0)))
    assert(#ev == before_op3, "CMD_EFFECTS_RPC op=3 must NOT call project.Save()")
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 1, 0)))
    assert(ev[#ev] == "Save:/media/Beat_v3.xpj", "CMD_EFFECTS_RPC op=4 must save project[5]")
end)
_G.dofile = real_dofile
assert(ok_p, tostring(err_p))
end)()

print("LUA_ALL_TESTS_PASSED")
"""


class InvariantError(RuntimeError):
    """Raised on broken internal invariants. Cannot be stripped by python -O."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer or test-contract invariant violations."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


invariant(SYSEX_BYTES_MAX == 7 + PACKED_BYTES_MAX + 1, "SYSEX_BYTES_MAX mismatch")


def reference_sysex_encode(msg_type: int, payload: bytes) -> bytes:
    """Independent reference implementation of the s61-mpc SysEx wire format."""
    invariant(0 <= msg_type <= 0x7F, "msg_type out of 7-bit range")
    invariant(len(payload) <= PAYLOAD_BYTES_MAX, "payload exceeds max")

    out = bytearray(HEADER_PREFIX)
    out.append(PROTOCOL_VERSION)
    out.append(msg_type)

    offset = 0
    total_len = len(payload)
    while offset < total_len:
        group_len = min(7, total_len - offset)
        flags = 0
        group_data = bytearray(group_len)
        for index in range(group_len):
            raw_byte = payload[offset + index]
            if raw_byte & 0x80:
                flags |= 1 << index
            group_data[index] = raw_byte & 0x7F
        out.append(flags)
        out.extend(group_data)
        offset += group_len

    out.append(SYSEX_END)
    result = bytes(out)
    invariant(SYSEX_BYTES_MIN <= len(result) <= SYSEX_BYTES_MAX, "frame size out of bounds")
    return result


def reference_sysex_decode(frame: bytes) -> tuple[int, bytes]:
    """Independent reference decoder matching reference_sysex_encode."""
    invariant(SYSEX_BYTES_MIN <= len(frame) <= SYSEX_BYTES_MAX, "frame size out of bounds")
    invariant(frame[:5] == HEADER_PREFIX, "bad header prefix")
    invariant(frame[5] == PROTOCOL_VERSION, "bad protocol version")
    invariant(frame[-1] == SYSEX_END, "bad footer")

    msg_type = frame[6]
    invariant((msg_type & 0x80) == 0, "high bit set in msg_type")

    packed = frame[7:-1]
    out = bytearray()
    offset = 0
    packed_len = len(packed)
    while offset < packed_len:
        remaining = packed_len - offset
        invariant(remaining >= 2, "truncated 7-bit group")
        group_packed_len = min(8, remaining)
        group_raw_len = group_packed_len - 1
        flags = packed[offset]
        invariant((flags & 0x80) == 0, "high bit set in flags")
        for index in range(group_raw_len):
            data_byte = packed[offset + 1 + index]
            invariant((data_byte & 0x80) == 0, "high bit set in data")
            if flags & (1 << index):
                data_byte |= 0x80
            out.append(data_byte)
        offset += group_packed_len

    return msg_type, bytes(out)


def find_lua_binary() -> str | None:
    """Locate Lua 5.4+ interpreter on the host."""
    for candidate in ("lua5.4", "lua"):
        resolved = shutil.which(candidate)
        if resolved is not None:
            return resolved
    return None


def reference_cc_checksum(msg_type: int, packed: bytes) -> int:
    """Independent reference XOR checksum matching C/Lua CC-frame wire format."""
    invariant(0 <= msg_type <= 0x7F, "msg_type out of 7-bit range")
    checksum = msg_type
    for byte_val in packed:
        invariant((byte_val & 0x80) == 0, "packed byte must be 7-bit")
        checksum ^= byte_val
    return checksum & 0x7F


def build_reference_vectors() -> list[dict[str, object]]:
    """Generate deterministic positive-space test vectors."""
    vectors: list[tuple[int, bytes]] = [
        (MSG_TYPES["MSG_HELLO"], b""),
        (MSG_TYPES["MSG_PING"], b"\x00"),
        (MSG_TYPES["MSG_PONG"], b"\x80"),
        (MSG_TYPES["MSG_STATE_TRACK"], bytes(range(1, 8))),
        (MSG_TYPES["MSG_STATE_TRANSPORT"], bytes(range(1, 9))),
        (MSG_TYPES["MSG_STATE_MIXER"], bytes(range(1, 16))),
        (MSG_TYPES["MSG_STATE_LIST"], bytes(range(256))),
        (MSG_TYPES["MSG_STATE_SONG"], bytes((i * 37) & 0xFF for i in range(PAYLOAD_BYTES_MAX))),
    ]
    for length in range(1, 16):
        payload = bytes(((index * 19) ^ 0xA5) & 0xFF for index in range(length))
        vectors.append((MSG_TYPES["MSG_CMD_TRACK_PARAM"], payload))

    encoded_vectors: list[dict[str, object]] = []
    for msg_type, payload in vectors:
        expected_frame = reference_sysex_encode(msg_type, payload)
        dec_type, dec_payload = reference_sysex_decode(expected_frame)
        invariant(dec_type == msg_type, "python reference msg_type roundtrip failed")
        invariant(dec_payload == payload, "python reference payload roundtrip failed")
        packed = expected_frame[7:-1]
        cc_checksum = reference_cc_checksum(msg_type, packed)
        encoded_vectors.append(
            {
                "msg_type": msg_type,
                "payload_hex": payload.hex(),
                "frame_hex": expected_frame.hex(),
                "packed_hex": packed.hex(),
                "cc_checksum": cc_checksum,
            }
        )
    return encoded_vectors


def check_c_header_alignment() -> bool:
    """Verify MSG_* constants match helper/protocol.h byte-for-byte when present."""
    if not C_PROTOCOL_HEADER.is_file():
        return False
    text = C_PROTOCOL_HEADER.read_text(encoding="utf-8")
    pattern = re.compile(r"\b(MSG_[A-Z0-9_]+)\s*=\s*(0x[0-9A-Fa-f]+|\d+)u?\b")
    c_enums = {name: int(val, 0) for name, val in pattern.findall(text)}
    invariant(len(c_enums) == len(MSG_TYPES), "C/Lua MSG_* count mismatch")
    for name, expected_val in MSG_TYPES.items():
        invariant(name in c_enums, f"missing {name} in helper/protocol.h")
        invariant(
            c_enums[name] == expected_val,
            f"enum mismatch for {name}: C={c_enums[name]:#x} vs Lua={expected_val:#x}",
        )
    return True


def check_lua_tigerstyle_rules() -> None:
    """Enforce <=100 cols, <=70 lines/function, and no io.* in Lua files."""
    fn_start_re = re.compile(r"^\s*(?:local\s+)?function\b")
    fn_end_re = re.compile(r"^end\b")
    io_re = re.compile(r"\bio\.")

    for path in LUA_FILES:
        invariant(path.is_file(), f"missing required Lua file: {path}")
        lines = path.read_text(encoding="utf-8").splitlines()
        fn_start_line: int | None = None

        for line_no, line in enumerate(lines, start=1):
            invariant(
                len(line) <= LINE_COLS_MAX,
                f"{path.name}:{line_no} exceeds {LINE_COLS_MAX} cols ({len(line)})",
            )
            code_part = line.split("--", 1)[0]
            invariant(
                io_re.search(code_part) is None,
                f"{path.name}:{line_no} uses forbidden io.* API",
            )
            if fn_start_line is None and fn_start_re.match(line):
                fn_start_line = line_no
            elif fn_start_line is not None and fn_end_re.match(line):
                fn_lines = line_no - fn_start_line + 1
                invariant(
                    fn_lines <= FUNCTION_LINES_MAX,
                    f"{path.name}:{fn_start_line}-{line_no} exceeds {FUNCTION_LINES_MAX} lines",
                )
                fn_start_line = None


def encode_lua_table(vectors: list[dict[str, object]]) -> str:
    """Serialize vector list as a Lua table literal without external JSON libs."""
    rows: list[str] = []
    for vec in vectors:
        msg_type = vec["msg_type"]
        payload_hex = vec["payload_hex"]
        frame_hex = vec["frame_hex"]
        packed_hex = vec["packed_hex"]
        cc_checksum = vec["cc_checksum"]
        rows.append(
            f'{{ msg_type = {msg_type}, payload_hex = "{payload_hex}", '
            f'frame_hex = "{frame_hex}", packed_hex = "{packed_hex}", '
            f"cc_checksum = {cc_checksum} }}"
        )
    return "{\n" + ",\n".join(rows) + "\n}"


def build_lua_test_script(vectors_lua: str) -> str:
    """Assemble the complete Lua runtime verification script."""
    msg_checks = "\n".join(
        f'assert(protocol.{name} == {val}, "const mismatch: {name}")'
        for name, val in MSG_TYPES.items()
    )
    header = (
        f'package.path = "{LUA_DIR.as_posix()}/?.lua;" .. package.path\n'
        'local protocol = require("protocol")\n'
        'local transport = require("transport_midi")\n'
        'local mpc_adapter = require("mpc_adapter")\n'
        f"{msg_checks}\n"
        f"local vectors = {vectors_lua}\n"
    )
    return (
        header
        + LUA_TEST_HELPERS
        + LUA_TEST_PROTOCOL_BODY
        + LUA_TEST_TRANSPORT_BODY
        + LUA_TEST_ADAPTER_BODY
        + LUA_TEST_CC_FRAME_BODY
        + LUA_TEST_TIER2C_BODY
        + LUA_TEST_MILESTONE2E_BODY
        + LUA_TEST_MILESTONE3C_BODY
        + LUA_TEST_USERDATA_PROJECT_BODY
        + LUA_TEST_MPC311_PARITY_BODY
    )


def check_layouts_alignment() -> None:
    """Verify every constant in helper/protocol_layouts.h matches lua/layouts.lua."""
    c_header = (REPO_ROOT / "helper" / "protocol_layouts.h").read_text(encoding="utf-8")
    c_consts = {
        name: int(val)
        for name, val in re.findall(r"\bLAYOUT_([A-Z0-9_]+)\s*=\s*(\d+)u\b", c_header)
    }
    invariant(len(c_consts) >= 100, "expected >= 100 generated layout constants")
    lua_text = (LUA_DIR / "layouts.lua").read_text(encoding="utf-8")
    lua_consts: dict[str, int] = {}
    current_table: str | None = None
    for line in lua_text.splitlines():
        m_tbl = re.match(r"^layouts\.([A-Za-z0-9_]+)\s*=\s*\{", line)
        if m_tbl:
            current_table = m_tbl.group(1).upper()
            continue
        if line.strip() == "}":
            current_table = None
            continue
        if current_table is not None:
            m_kv = re.match(r"^\s*([A-Za-z0-9_]+)\s*=\s*(\d+),", line)
            if m_kv:
                lua_consts[f"{current_table}_{m_kv.group(1).upper()}"] = int(m_kv.group(2))
    invariant(c_consts == lua_consts, "C protocol_layouts.h and lua/layouts.lua diverged")


def test_tigerstyle_static_audit() -> None:
    """Verify TigerStyle formatting, C enum alignment, and MPC OS 3.11 constraints."""
    check_lua_tigerstyle_rules()
    check_c_header_alignment()
    check_layouts_alignment()


def test_lua_protocol_and_adapter() -> None:
    """Run Python reference cross-check and Lua 5.4 runtime test suite."""
    vectors = build_reference_vectors()
    invariant(len(vectors) >= 20, "expected at least 20 reference vectors")

    lua_bin = find_lua_binary()
    if lua_bin is None:
        print("WARN: lua interpreter not found; Python reference vectors verified only")
        return

    lua_script = build_lua_test_script(encode_lua_table(vectors))
    result = subprocess.run(
        [lua_bin, "-e", lua_script],
        check=False,
        capture_output=True,
        text=True,
        timeout=SUBPROCESS_TIMEOUT_SECONDS,
    )
    if result.returncode != 0:
        raise AssertionError(
            f"Lua test suite failed (rc={result.returncode}):\n"
            f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        )
    invariant("LUA_ALL_TESTS_PASSED" in result.stdout, "missing pass sentinel from Lua")


def main() -> int:
    """Entry point for direct CLI execution."""
    c_aligned = check_c_header_alignment()
    check_layouts_alignment()
    check_lua_tigerstyle_rules()
    test_lua_protocol_and_adapter()
    meta = {
        "status": "ok",
        "lua_binary": find_lua_binary(),
        "c_header_aligned": c_aligned,
        "vector_count": len(build_reference_vectors()),
        "lua_files_audited": len(LUA_FILES),
    }
    print(json.dumps(meta))
    return 0


if __name__ == "__main__":
    sys.exit(main())
