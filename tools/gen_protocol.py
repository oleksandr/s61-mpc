#!/usr/bin/env python3
"""Generate payload layout constants for C and Lua from protocol/layouts.toml.

Outputs:
    helper/protocol_layouts.h   C enum constants (offsets, sizes, flag bits).
    lua/layouts.lua             The same numbers as a Lua table.

Modes:
    (default)  write both files.
    --check    write nothing; exit 1 when a file is stale or an id disagrees with
               helper/protocol.h or lua/protocol.lua.

Exit codes: 0 = success, 1 = stale or inconsistent, 2 = invalid layout file.
"""

from __future__ import annotations

import argparse
import re
import sys
import tomllib
from collections.abc import Sequence
from pathlib import Path
from typing import Any, Final

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
LAYOUTS_PATH: Final[Path] = REPO_ROOT / "protocol" / "layouts.toml"
C_OUT_PATH: Final[Path] = REPO_ROOT / "helper" / "protocol_layouts.h"
LUA_OUT_PATH: Final[Path] = REPO_ROOT / "lua" / "layouts.lua"
C_PROTOCOL_PATH: Final[Path] = REPO_ROOT / "helper" / "protocol.h"
LUA_PROTOCOL_PATH: Final[Path] = REPO_ROOT / "lua" / "protocol.lua"

PAYLOAD_BYTES_MAX: Final[int] = 512
TYPE_SIZES: Final[dict[str, int]] = {"u8": 1, "i8": 1, "u16le": 2, "u32le": 4}
TAIL_KINDS: Final[tuple[str, ...]] = ("opaque", "text", "records", "pstrings")
INPUT_BYTES_MAX: Final[int] = 256 * 1024


class LayoutError(ValueError):
    """Raised when layouts.toml is malformed."""


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="verify, write nothing")
    args = parser.parse_args(argv)

    try:
        layouts = load_layouts(LAYOUTS_PATH)
        c_text = render_c(layouts)
        lua_text = render_lua(layouts)
    except (LayoutError, OSError, tomllib.TOMLDecodeError) as error:
        print(f"FAIL layouts: {error}", file=sys.stderr)
        return 2

    if not args.check:
        C_OUT_PATH.write_text(c_text, encoding="utf-8", newline="\n")
        LUA_OUT_PATH.write_text(lua_text, encoding="utf-8", newline="\n")
        print(f"OK   wrote {C_OUT_PATH.name} and {LUA_OUT_PATH.name}")
        return 0

    problems = check_outputs(layouts=layouts, c_text=c_text, lua_text=lua_text)
    for problem in problems:
        print(f"FAIL {problem}", file=sys.stderr)
    if problems:
        return 1
    print(f"OK   layouts: {len(layouts['messages'])} messages in sync")
    return 0


def load_layouts(path: Path) -> dict[str, Any]:
    """Read and validate the layout file. Operational errors raise LayoutError."""
    if path.stat().st_size > INPUT_BYTES_MAX:
        raise LayoutError(f"{path.name} is too large")
    layouts = tomllib.loads(path.read_text(encoding="utf-8"))
    messages = layouts.get("messages", {})
    if not messages:
        raise LayoutError("no messages defined")

    seen_ids: dict[int, str] = {}
    for name, message in messages.items():
        message_id = message.get("id")
        if not isinstance(message_id, int) or not 0 <= message_id <= 0x7F:
            raise LayoutError(f"{name}: id must be 0..0x7F")
        if message_id in seen_ids:
            raise LayoutError(f"{name}: id duplicates {seen_ids[message_id]}")
        seen_ids[message_id] = name
        validate_message(name, message)
    return layouts


def validate_message(name: str, message: dict[str, Any]) -> None:
    for field in message.get("fields", []):
        if field["type"] not in TYPE_SIZES:
            raise LayoutError(f"{name}.{field['name']}: unknown type {field['type']}")
    tail = message.get("tail")
    if tail is not None:
        if tail["kind"] not in TAIL_KINDS:
            raise LayoutError(f"{name}: unknown tail kind {tail['kind']}")
        count_field = tail.get("length_field") or tail.get("count_field")
        names = [field["name"] for field in message.get("fields", [])]
        if count_field is not None and count_field not in names:
            raise LayoutError(f"{name}: tail refers to missing field {count_field}")
    if bytes_max(message) > PAYLOAD_BYTES_MAX:
        raise LayoutError(f"{name}: payload exceeds {PAYLOAD_BYTES_MAX} bytes")


def field_offsets(fields: Sequence[dict[str, Any]]) -> list[tuple[str, str, int]]:
    offset = 0
    result = []
    for field in fields:
        result.append((field["name"], field["type"], offset))
        offset += TYPE_SIZES[field["type"]]
    return result


def header_bytes(message: dict[str, Any]) -> int:
    return sum(TYPE_SIZES[field["type"]] for field in message.get("fields", []))


def record_bytes(tail: dict[str, Any]) -> int:
    return sum(TYPE_SIZES[field["type"]] for field in tail["fields"])


def tail_bytes_max(tail: dict[str, Any] | None) -> int:
    if tail is None:
        return 0
    kind = tail["kind"]
    if kind in ("opaque", "text"):
        return int(tail["max"])
    if kind == "records":
        return int(tail["max"]) * record_bytes(tail)
    count_max = int(tail.get("count", tail.get("count_max", 0)))
    return count_max * (1 + int(tail["max"]))


def bytes_max(message: dict[str, Any]) -> int:
    return header_bytes(message) + tail_bytes_max(message.get("tail"))


def constants_for_message(name: str, message: dict[str, Any]) -> list[tuple[str, int]]:
    """Return (suffix, value) pairs in a stable order; prefix is LAYOUT_<name>_."""
    pairs: list[tuple[str, int]] = [("ID", message["id"])]
    for field_name, _, offset in field_offsets(message.get("fields", [])):
        pairs.append((f"{field_name.upper()}_OFFSET", offset))
    pairs.append(("HEADER_BYTES", header_bytes(message)))

    tail = message.get("tail")
    if tail is not None:
        pairs.extend(tail_constants(tail))
    pairs.append(("BYTES_MAX", bytes_max(message)))
    return pairs


def tail_constants(tail: dict[str, Any]) -> list[tuple[str, int]]:
    kind = tail["kind"]
    if kind == "opaque":
        return [("OPAQUE_BYTES_MAX", int(tail["max"]))]
    if kind == "text":
        return [("TEXT_BYTES_MAX", int(tail["max"]))]
    if kind == "records":
        pairs = [("RECORD_BYTES", record_bytes(tail)), ("RECORD_COUNT_MAX", int(tail["max"]))]
        for field_name, _, offset in field_offsets(tail["fields"]):
            pairs.append((f"RECORD_{field_name.upper()}_OFFSET", offset))
        return pairs
    count_max = int(tail.get("count", tail.get("count_max", 0)))
    return [("PSTRING_COUNT_MAX", count_max), ("PSTRING_BYTES_MAX", int(tail["max"]))]


def render_c(layouts: dict[str, Any]) -> str:
    lines = [
        "/* Generated by tools/gen_protocol.py from protocol/layouts.toml. Do not edit. */",
        "#ifndef S61_PROTOCOL_LAYOUTS_H",
        "#define S61_PROTOCOL_LAYOUTS_H",
        "",
        "enum {",
    ]
    for enum_name, members in layouts.get("enums", {}).items():
        for member, value in members.items():
            lines.append(f"    LAYOUT_{enum_name.upper()}_{member} = {value}u,")
    for name, message in layouts["messages"].items():
        for suffix, value in constants_for_message(name, message):
            lines.append(f"    LAYOUT_{name}_{suffix} = {value}u,")
    lines[-1] = lines[-1].rstrip(",")
    lines.extend(["};", "", "#endif /* S61_PROTOCOL_LAYOUTS_H */", ""])
    return "\n".join(lines)


def render_lua(layouts: dict[str, Any]) -> str:
    lines = [
        "-- Generated by tools/gen_protocol.py from protocol/layouts.toml. Do not edit.",
        "local layouts = {}",
        "",
    ]
    for enum_name, members in layouts.get("enums", {}).items():
        lines.append(f"layouts.{enum_name} = {{")
        for member, value in members.items():
            lines.append(f"    {member} = {value},")
        lines.extend(["}", ""])
    for name, message in layouts["messages"].items():
        lines.append(f"layouts.{name} = {{")
        for suffix, value in constants_for_message(name, message):
            lines.append(f"    {suffix.lower()} = {value},")
        lines.extend(["}", ""])
    lines.append("return layouts")
    lines.append("")
    return "\n".join(lines)


def check_outputs(*, layouts: dict[str, Any], c_text: str, lua_text: str) -> list[str]:
    problems: list[str] = []
    for path, expected in ((C_OUT_PATH, c_text), (LUA_OUT_PATH, lua_text)):
        actual = path.read_text(encoding="utf-8") if path.exists() else None
        if actual != expected:
            problems.append(f"{path.relative_to(REPO_ROOT)} is stale; run tools/gen_protocol.py")

    c_ids = parse_ids(C_PROTOCOL_PATH, r"\bMSG_([A-Z0-9_]+)\s*=\s*0x([0-9A-Fa-f]+)u?")
    lua_ids = parse_ids(LUA_PROTOCOL_PATH, r"protocol\.MSG_([A-Z0-9_]+)\s*=\s*0x([0-9A-Fa-f]+)")
    for name, message in layouts["messages"].items():
        for label, ids in (("protocol.h", c_ids), ("protocol.lua", lua_ids)):
            if ids.get(name) != message["id"]:
                problems.append(f"MSG_{name} id differs in {label} ({ids.get(name)})")
    layout_names = set(layouts["messages"])
    for label, ids in (("protocol.h", c_ids), ("protocol.lua", lua_ids)):
        for name in ids:
            if name not in layout_names:
                problems.append(f"MSG_{name} in {label} has no layout")
    return problems


def parse_ids(path: Path, pattern: str) -> dict[str, int]:
    text = path.read_text(encoding="utf-8")
    ids = {match.group(1): int(match.group(2), 16) for match in re.finditer(pattern, text)}
    ids.pop("TYPE_MAX", None)  # A bound, not a message type.
    return ids


if __name__ == "__main__":
    sys.exit(main())
