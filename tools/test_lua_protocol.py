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
assert(not adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(99, mpc_adapter.PARAM_VOLUME, 64)))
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
mpc_adapter.attach_mpc_hooks(mock_globals, "0.9.2")
assert(mock_globals.setup.version == "0.9.2", "hook setup.version mismatch")
local ok_not_loaded, err_not_loaded = mock_globals.HandleMIDISysex(0, "abc")
assert(not ok_not_loaded and err_not_loaded == "not_loaded", "expected not_loaded before OnLoad")

local ok_hook_load, err_hook_load = mock_globals.OnLoad()
assert(ok_hook_load and err_hook_load == nil, "hook OnLoad failed")
assert(hook_timer_ms == 40, "hook timer interval mismatch")
assert(#hook_sent == 1 and hook_sent[1].port == 0, "hook MSG_HELLO mismatch")

assert(mock_globals.HandleTimer() == 2 and #hook_sent == 3, "hook first timer tick mismatch")
assert(mock_globals.HandleTimer() == 0 and #hook_sent == 3, "hook unchanged timer tick mismatch")
mock_track0.Mute.value = false
assert(mock_globals.HandleTimer() == 1 and #hook_sent == 4, "hook track delta mismatch")

local stripped_ping = string.sub(ping_frame, 2, #ping_frame - 1)
assert(mock_globals.HandleMIDISysex(stripped_ping), "1-arg stripped HandleMIDISysex failed")
assert(#hook_sent == 5, "expected pong for 1-arg stripped sysex")
assert(mock_globals.HandleMIDISysex(0, ping_frame), "2-arg framed HandleMIDISysex failed")
assert(#hook_sent == 6, "expected pong for 2-arg framed sysex")

mock_globals.OnUnload()
assert(hook_timer_stopped == true, "hook OnUnload did not stop timer")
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
        encoded_vectors.append(
            {
                "msg_type": msg_type,
                "payload_hex": payload.hex(),
                "frame_hex": expected_frame.hex(),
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
        rows.append(
            f'{{ msg_type = {msg_type}, payload_hex = "{payload_hex}", frame_hex = "{frame_hex}" }}'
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
