#!/usr/bin/env python3
"""Self-contained Lua 5.4 module bundler for s61-mpc.

Bundles lua/protocol.lua, lua/transport_midi.lua, and lua/mpc_adapter.lua into a
single Lua 5.4 file using package.preload[...] entries so MPC OS 3.11 can load
all modules even when require() cannot search relative directories.

Exit codes:
    0 = success
    1 = bundle or verification error
    2 = invalid CLI arguments
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Final


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


class BundleError(RuntimeError):
    """Raised on operational I/O, formatting, or Lua verification errors."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
DEFAULT_LUA_DIR: Final[Path] = REPO_ROOT / "lua"
DEFAULT_VERSION_HEADER: Final[Path] = REPO_ROOT / "helper" / "version.h"
SOURCE_BYTES_MAX: Final[int] = 256 * 1024
VERSION_HEADER_BYTES_MAX: Final[int] = 4096
BUNDLE_BYTES_MAX: Final[int] = 1024 * 1024
LUA_CHECK_TIMEOUT_SECONDS: Final[int] = 15
MODULE_NAME_RE: Final[re.Pattern[str]] = re.compile(r"^[a-z][a-z0-9_]*$")
VERSION_HEADER_RE: Final[re.Pattern[str]] = re.compile(
    r'^#define\s+VERSION\s+"([^"]+)"\s*$',
    re.MULTILINE,
)
VERSION_VALUE_RE: Final[re.Pattern[str]] = re.compile(r"^[0-9]+(?:\.[0-9]+){1,3}$")

BUNDLE_MODULES: Final[tuple[tuple[str, str], ...]] = (
    ("protocol", "protocol.lua"),
    ("layouts", "layouts.lua"),
    ("transport_midi", "transport_midi.lua"),
    ("mpc_adapter", "mpc_adapter.lua"),
)

LUA_VERIFY_SCRIPT: Final[str] = """
package.path = ""
package.cpath = ""
assert(type(arg[1]) == "string" and #arg[1] > 0, "missing bundle path argument")

local sent_sysex = {}
local timer_started_ms = nil
local timer_stopped = false

midiOut = {
    SendMIDISysex = function(body, port)
        sent_sysex[#sent_sysex + 1] = { body = body, port = port }
    end,
}
timer = {
    Start = function(ms) timer_started_ms = ms end,
    Stop = function() timer_stopped = true end,
}
mpc = {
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
        currentTrack = {
            Index = { value = 0 },
            Name = { value = "Track 1" },
            Volume = { value = 0.8 },
            Pan = { value = 0.5 },
            Mute = { value = false },
            Solo = { value = false },
            Armed = { value = false },
        },
        normalTracks = { Count = { value = 1 } },
        masterTracks = { Count = { value = 0 } },
    },
}

local chunk, load_err = loadfile(arg[1])
assert(chunk ~= nil, "loadfile failed: " .. tostring(load_err))
local bundle = chunk()
assert(type(bundle) == "table", "bundle must return a table")
local ctrl = kompleteKontrolS61Controls
assert(type(ctrl) == "table" and type(ctrl.version) == "string" and #ctrl.version > 0,
    "missing kompleteKontrolS61Controls.version")
assert(type(bundle.protocol) == "table", "missing bundle.protocol")
assert(type(bundle.layouts) == "table", "missing bundle.layouts")
assert(type(bundle.transport_midi) == "table", "missing bundle.transport_midi")
assert(type(bundle.mpc_adapter) == "table", "missing bundle.mpc_adapter")
assert(require("protocol") == bundle.protocol, "preload protocol mismatch")
assert(require("layouts") == bundle.layouts, "preload layouts mismatch")
assert(require("transport_midi") == bundle.transport_midi, "preload transport_midi mismatch")
assert(require("mpc_adapter") == bundle.mpc_adapter, "preload mpc_adapter mismatch")
assert(type(ctrl.OnLoad) == "function", "missing OnLoad hook")

local ok_load, load_hook_err = ctrl.OnLoad()
assert(ok_load and load_hook_err == nil, "OnLoad failed: " .. tostring(load_hook_err))
assert(timer_started_ms == 40, "expected 40 ms timer start")
assert(#sent_sysex == 1 and sent_sysex[1].port == 0, "expected MSG_HELLO on port 0")

local first_sent = ctrl.HandleTimer()
assert(first_sent == 2 and #sent_sysex == 3, "expected transport + track delta on first tick")
local idle_throttled = ctrl.HandleTimer()
assert(idle_throttled == 0 and #sent_sysex == 3, "expected idle throttling before helper_seen")

-- Send a CC-framed MSG_PING (empty payload) to wake helper_seen and verify CC downlink.
assert(ctrl.HandleMIDICC(0, bundle.protocol.CC_FRAME_START, bundle.protocol.MSG_PING))
local ping_csum = bundle.protocol.cc_checksum(bundle.protocol.MSG_PING, "")
assert(ctrl.HandleMIDICC(0, bundle.protocol.CC_FRAME_END, ping_csum))
assert(#sent_sysex == 4, "expected MSG_PONG for CC-framed ping")

mpc.sequencer.Playing.value = true
local third_sent = ctrl.HandleTimer()
assert(third_sent == 1 and #sent_sysex == 5, "expected transport delta when Playing changed")

local ping_frame, enc_err = bundle.protocol.sysex_encode(bundle.protocol.MSG_PING, "s61")
assert(enc_err == nil and type(ping_frame) == "string", "sysex_encode failed")
local stripped_ping = string.sub(ping_frame, 2, #ping_frame - 1)
assert(ctrl.HandleMIDISysex(0, stripped_ping), "HandleMIDISysex stripped failed")
assert(#sent_sysex == 6, "expected MSG_PONG for stripped ping")
assert(ctrl.HandleMIDISysex(0, ping_frame), "HandleMIDISysex framed failed")
assert(#sent_sysex == 7, "expected MSG_PONG for framed ping")

local pong_raw = string.char(bundle.protocol.SYSEX_START)
    .. sent_sysex[7].body
    .. string.char(bundle.protocol.SYSEX_END)
local dec_type, dec_payload, dec_err = bundle.protocol.sysex_decode(pong_raw)
assert(dec_err == nil and dec_type == bundle.protocol.MSG_PONG and dec_payload == "s61",
    "decoded MSG_PONG mismatch")

ctrl.OnUnload()
assert(timer_stopped == true, "expected timer.Stop on OnUnload")
print("BUNDLE_LUA_CHECK_OK")
""".strip()

invariant(SOURCE_BYTES_MAX > 0, "SOURCE_BYTES_MAX must be positive")
invariant(BUNDLE_BYTES_MAX >= SOURCE_BYTES_MAX, "BUNDLE_BYTES_MAX too small")
invariant(LUA_CHECK_TIMEOUT_SECONDS > 0, "LUA_CHECK_TIMEOUT_SECONDS must be positive")
invariant(len(BUNDLE_MODULES) == 4, "BUNDLE_MODULES must contain 4 modules")


@dataclass(frozen=True, slots=True)
class BundleConfig:
    """Parsed CLI options for tools/bundle_lua.py."""

    lua_dir: Path
    out_path: Path | None
    check: bool
    lua_bin: str | None
    timeout_seconds: int
    verbose: bool


def main(argv: Sequence[str] | None = None) -> int:
    """CLI entrypoint for bundling and verifying s61-mpc Lua modules."""
    config = parse_cli_args(argv)
    try:
        bundled_text = bundle_lua_directory(lua_dir=config.lua_dir)
        if config.out_path is not None:
            write_bundle_file(out_path=config.out_path, bundle_text=bundled_text)
            print(f"OK   wrote Lua bundle: {config.out_path} ({len(bundled_text)} bytes)")

        if config.check:
            lua_path = verify_bundle_with_lua(
                bundle_text=bundled_text,
                lua_bin_override=config.lua_bin,
                timeout_seconds=config.timeout_seconds,
                verbose=config.verbose,
            )
            if lua_path is None:
                print("SKIP lua check: /usr/bin/lua not found on system")
            else:
                print(f"OK   Lua bundle verified with {lua_path}")
        elif config.out_path is None:
            sys.stdout.write(bundled_text)
    except BundleError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


def parse_cli_args(argv: Sequence[str] | None = None) -> BundleConfig:
    """Parse and validate command-line options."""
    parser = argparse.ArgumentParser(
        prog="tools/bundle_lua.py",
        description="Bundle s61-mpc Lua 5.4 modules into a single self-contained file.",
    )
    parser.add_argument(
        "--lua-dir",
        type=Path,
        default=DEFAULT_LUA_DIR,
        help="Directory containing protocol.lua, transport_midi.lua, and mpc_adapter.lua.",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="Output path for the bundled Lua file.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify the bundled output compiles and loads cleanly under Lua.",
    )
    parser.add_argument(
        "--lua-bin",
        type=str,
        default=None,
        help="Optional explicit Lua interpreter path for --check.",
    )
    parser.add_argument(
        "--timeout-seconds",
        type=int,
        default=LUA_CHECK_TIMEOUT_SECONDS,
        help="Subprocess timeout in seconds for --check (default: 15).",
    )
    parser.add_argument(
        "--verbose",
        action="store_true",
        help="Print executed verification command and diagnostics.",
    )
    parsed = parser.parse_args(argv)
    if parsed.timeout_seconds <= 0:
        parser.error("--timeout-seconds must be positive")
    return BundleConfig(
        lua_dir=parsed.lua_dir,
        out_path=parsed.out,
        check=parsed.check,
        lua_bin=parsed.lua_bin,
        timeout_seconds=parsed.timeout_seconds,
        verbose=parsed.verbose,
    )


def format_preload_entry(*, module_name: str, source_text: str) -> str:
    """Wrap one Lua module source inside a package.preload[name] loader function."""
    invariant(
        bool(MODULE_NAME_RE.match(module_name)),
        f"invalid Lua module name: {module_name!r}",
    )
    invariant(len(source_text) > 0, f"Lua source for {module_name} must be non-empty")
    normalized = source_text.replace("\r\n", "\n").rstrip("\n")
    entry = (
        f"-- BEGIN MODULE: {module_name}\n"
        f'package.preload["{module_name}"] = function(...)\n'
        f"{normalized}\n"
        f"end\n"
        f"-- END MODULE: {module_name}\n"
    )
    invariant(
        f'package.preload["{module_name}"] = function(...)' in entry,
        "preload wrapper missing header",
    )
    return entry


def read_version_header(*, version_header: Path = DEFAULT_VERSION_HEADER) -> str:
    """Read and validate the VERSION macro from helper/version.h."""
    invariant(isinstance(version_header, Path), "version_header must be a Path")
    if not version_header.is_file():
        raise BundleError(f"missing version header: {version_header}")
    try:
        size_bytes = version_header.stat().st_size
    except OSError as exc:
        raise BundleError(f"cannot stat {version_header}: {exc}") from exc
    if size_bytes == 0 or size_bytes > VERSION_HEADER_BYTES_MAX:
        raise BundleError(f"version header size out of bounds: {version_header}")
    try:
        text = version_header.read_text(encoding="utf-8")
    except OSError as exc:
        raise BundleError(f"cannot read {version_header}: {exc}") from exc
    match = VERSION_HEADER_RE.search(text)
    if match is None:
        raise BundleError(f"VERSION macro not found in {version_header}")
    version = match.group(1)
    if not VERSION_VALUE_RE.match(version):
        raise BundleError(f"invalid VERSION format in {version_header}: {version!r}")
    return version


def bundle_lua_modules(
    module_sources: Sequence[tuple[str, str]],
    *,
    version: str = "0.0.0",
) -> str:
    """Assemble ordered (module_name, source_text) pairs into one Lua 5.4 bundle."""
    invariant(len(module_sources) > 0, "module_sources must be non-empty")
    invariant(bool(VERSION_VALUE_RE.match(version)), f"invalid version: {version!r}")
    parts: list[str] = [
        "-- Auto-generated self-contained Lua 5.4 bundle for s61-mpc.\n",
        "-- Do not edit manually; regenerate via tools/bundle_lua.py.\n\n",
        f'local BUNDLE_VERSION = "{version}"\n\n',
    ]
    seen_names: set[str] = set()
    require_lines: list[str] = []
    return_lines: list[str] = []

    for module_name, source_text in module_sources:
        invariant(module_name not in seen_names, f"duplicate module name: {module_name}")
        seen_names.add(module_name)
        parts.append(format_preload_entry(module_name=module_name, source_text=source_text))
        parts.append("\n")
        require_lines.append(f'local {module_name} = require("{module_name}")')
        return_lines.append(f"    {module_name} = {module_name},")

    parts.append("\n".join(require_lines))
    parts.append("\n")
    if "mpc_adapter" in seen_names:
        parts.append("\nmpc_adapter.attach_mpc_hooks(_G, BUNDLE_VERSION)\n")
    parts.append("\nreturn {\n")
    parts.append("\n".join(return_lines))
    parts.append("\n}\n")

    bundled = "".join(parts)
    invariant(len(bundled) <= BUNDLE_BYTES_MAX, "bundled Lua exceeds BUNDLE_BYTES_MAX")
    return bundled


def bundle_lua_directory(
    *,
    lua_dir: Path,
    version_header: Path = DEFAULT_VERSION_HEADER,
) -> str:
    """Read all required Lua modules from lua_dir and build the bundle string."""
    invariant(isinstance(lua_dir, Path), "lua_dir must be a Path")
    if not lua_dir.is_dir():
        raise BundleError(f"Lua source directory not found: {lua_dir}")

    version = read_version_header(version_header=version_header)
    module_sources: list[tuple[str, str]] = []
    for module_name, filename in BUNDLE_MODULES:
        source_path = lua_dir / filename
        source_text = read_module_source(source_path=source_path)
        module_sources.append((module_name, source_text))

    invariant(len(module_sources) == len(BUNDLE_MODULES), "module source count mismatch")
    return bundle_lua_modules(module_sources, version=version)


def read_module_source(*, source_path: Path) -> str:
    """Read and validate one Lua module source file with an explicit size bound."""
    invariant(isinstance(source_path, Path), "source_path must be a Path")
    if not source_path.is_file():
        raise BundleError(f"missing Lua module source: {source_path}")
    try:
        size_bytes = source_path.stat().st_size
    except OSError as exc:
        raise BundleError(f"cannot stat {source_path}: {exc}") from exc
    if size_bytes == 0:
        raise BundleError(f"Lua module source is empty: {source_path}")
    if size_bytes > SOURCE_BYTES_MAX:
        raise BundleError(f"Lua module exceeds {SOURCE_BYTES_MAX} bytes: {source_path}")
    try:
        text = source_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise BundleError(f"cannot read {source_path}: {exc}") from exc
    return text


def write_bundle_file(*, out_path: Path, bundle_text: str) -> None:
    """Write bundled Lua text to out_path, creating parent directories as needed."""
    invariant(isinstance(out_path, Path), "out_path must be a Path")
    invariant(len(bundle_text) > 0, "bundle_text must be non-empty")
    try:
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(bundle_text, encoding="utf-8")
    except OSError as exc:
        raise BundleError(f"cannot write bundle to {out_path}: {exc}") from exc


def find_lua_binary(*, lua_bin_override: str | None = None) -> str | None:
    """Locate a Lua interpreter, preferring explicit override, /usr/bin/lua, or PATH."""
    if lua_bin_override is not None:
        resolved = shutil.which(lua_bin_override)
        if resolved is None and not Path(lua_bin_override).is_file():
            raise BundleError(f"configured Lua interpreter not found: {lua_bin_override}")
        return resolved or lua_bin_override

    system_lua = Path("/usr/bin/lua")
    if system_lua.is_file():
        return str(system_lua)
    for candidate in ("lua5.4", "lua"):
        found = shutil.which(candidate)
        if found is not None:
            return found
    return None


def verify_bundle_with_lua(
    *,
    bundle_text: str,
    lua_bin_override: str | None = None,
    timeout_seconds: int = LUA_CHECK_TIMEOUT_SECONDS,
    verbose: bool = False,
) -> str | None:
    """Verify bundled Lua loads and passes smoke checks with package.path cleared."""
    invariant(len(bundle_text) > 0, "bundle_text must be non-empty")
    invariant(timeout_seconds > 0, "timeout_seconds must be positive")

    lua_bin = find_lua_binary(lua_bin_override=lua_bin_override)
    if lua_bin is None:
        return None

    with tempfile.TemporaryDirectory(prefix="s61-lua-bundle-") as temp_name:
        temp_dir = Path(temp_name)
        bundle_path = temp_dir / "s61_bundle.lua"
        verify_path = temp_dir / "verify_bundle.lua"
        bundle_path.write_text(bundle_text, encoding="utf-8")
        verify_path.write_text(LUA_VERIFY_SCRIPT + "\n", encoding="utf-8")
        cmd = [lua_bin, str(verify_path), str(bundle_path)]
        if verbose:
            print(f"  $ {' '.join(cmd)}")
        try:
            completed = subprocess.run(
                cmd,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                timeout=timeout_seconds,
                check=False,
            )
        except subprocess.TimeoutExpired as exc:
            raise BundleError(f"Lua verification timed out after {timeout_seconds}s") from exc
        except OSError as exc:
            raise BundleError(f"failed to launch {lua_bin}: {exc}") from exc

    output = completed.stdout.decode("utf-8", errors="replace") if completed.stdout else ""
    if completed.returncode != 0 or "BUNDLE_LUA_CHECK_OK" not in output:
        raise BundleError(
            f"Lua bundle verification failed (exit {completed.returncode}):\n{output}"
        )
    return lua_bin


if __name__ == "__main__":
    raise SystemExit(main())
