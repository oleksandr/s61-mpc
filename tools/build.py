#!/usr/bin/env python3
"""Cross-platform build and binary hygiene verifier for s61-mpc helper binaries.

Builds s61helper and libs61launch.so for MPC Gen 1 (arm32), MPC Gen 2 (arm64),
and native Linux targets using Zig (default) or GCC cross-compilers, without
requiring libasound.so.2 to be copied from an MPC device.

Exit codes:
    0 = success
    1 = build, verification, or test failure
    2 = invalid CLI arguments
"""

from __future__ import annotations

import argparse
from collections.abc import Sequence
from dataclasses import dataclass
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Final


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


class BuildError(RuntimeError):
    """Raised on operational build, verification, or toolchain errors."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
HELPER_DIR: Final[Path] = REPO_ROOT / "helper"
TOOLS_DIR: Final[Path] = REPO_ROOT / "tools"
EXPORTS_MAP_PATH: Final[Path] = TOOLS_DIR / "exports.map"
DEFAULT_OUT_DIR: Final[Path] = HELPER_DIR / "out"
ALSA_INCLUDE_SYSTEM_DIR: Final[Path] = Path("/usr/include/alsa")

COMMAND_TIMEOUT_SECONDS: Final[int] = 120
TEST_TIMEOUT_SECONDS: Final[int] = 180
TIGER_TEST_TIMEOUT_SECONDS: Final[int] = 60
GLIBC_VERSION_MAX_ZIG: Final[tuple[int, ...]] = (2, 31)
ALSA_STUB_SONAME: Final[str] = "libasound.so.2"
ALSA_STUB_VERSION_NODE: Final[str] = "ALSA_0.9"
TEXT_READ_BYTES_MAX: Final[int] = 4 * 1024 * 1024

TIGER_C_FLAGS: Final[tuple[str, ...]] = (
    "-std=c11",
    "-O2",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-Wpedantic",
    "-Wshadow",
    "-fsanitize=address,undefined",
)
TIGER_LEGACY_OBJ_FLAGS: Final[tuple[str, ...]] = (
    "-O2",
    "-fsanitize=address,undefined",
)

VALID_TARGETS: Final[tuple[str, ...]] = ("native", "arm32", "arm64", "all")
VALID_TOOLCHAINS: Final[tuple[str, ...]] = ("zig", "gcc")

HELPER_SOURCES: Final[tuple[str, ...]] = (
    "s61helper.c",
    "usb.c",
    "display.c",
    "screens.c",
    "levels.c",
    "meters.c",
    "window.c",
    "wave.c",
    "sequences.c",
    "scale.c",
    "effects.c",
    "instruments.c",
    "notes.c",
    "library.c",
)

LAUNCHER_SOURCE: Final[str] = "s61launch.c"

ALSA_STUB_SYMBOLS: Final[tuple[str, ...]] = (
    "snd_seq_client_info_get_client",
    "snd_seq_client_info_get_name",
    "snd_seq_client_info_set_client",
    "snd_seq_client_info_sizeof",
    "snd_seq_connect_from",
    "snd_seq_create_simple_port",
    "snd_seq_event_input",
    "snd_seq_event_output_direct",
    "snd_seq_open",
    "snd_seq_poll_descriptors",
    "snd_seq_poll_descriptors_count",
    "snd_seq_query_next_client",
    "snd_seq_set_client_name",
    "snd_seq_set_client_pool_input",
)

LAUNCHER_HYGIENE_FLAGS: Final[tuple[str, ...]] = (
    "-fvisibility=hidden",
    "-ffunction-sections",
    "-fdata-sections",
    "-Wl,--gc-sections",
    "-Wl,-s",
)

VERSION_HEADER_RE: Final[re.Pattern[str]] = re.compile(
    r'^#define\s+VERSION\s+"([^"]+)"\s*$',
    re.MULTILINE,
)
LUA_VERSION_RE: Final[re.Pattern[str]] = re.compile(
    r'^setup\.version\s*=\s*"([^"]+)"',
    re.MULTILINE,
)
GLIBC_SYM_RE: Final[re.Pattern[str]] = re.compile(r"GLIBC_([0-9]+(?:\.[0-9]+)+)")
NEEDED_RE: Final[re.Pattern[str]] = re.compile(r"\(NEEDED\)\s+Shared library:\s+\[([^\]]+)\]")
ELF_CLASS_RE: Final[re.Pattern[str]] = re.compile(r"^\s*Class:\s+(\S+)\s*$", re.MULTILINE)
ELF_MACHINE_RE: Final[re.Pattern[str]] = re.compile(r"^\s*Machine:\s+(.+?)\s*$", re.MULTILINE)
ALSA_SYMBOL_RE: Final[re.Pattern[str]] = re.compile(r"^snd_[a-z0-9_]+$")

invariant(COMMAND_TIMEOUT_SECONDS > 0, "COMMAND_TIMEOUT_SECONDS must be positive")
invariant(TEST_TIMEOUT_SECONDS >= COMMAND_TIMEOUT_SECONDS, "TEST_TIMEOUT_SECONDS too small")
invariant(TIGER_TEST_TIMEOUT_SECONDS > 0, "TIGER_TEST_TIMEOUT_SECONDS must be positive")
invariant(len(HELPER_SOURCES) == 14, "HELPER_SOURCES count mismatch")
invariant(len(ALSA_STUB_SYMBOLS) == 14, "ALSA_STUB_SYMBOLS count mismatch")


@dataclass(frozen=True, slots=True)
class TigerCTestSpec:
    """Compilation and execution spec for one strict TigerStyle C test suite."""

    name: str
    primary_source: str
    extra_sources: tuple[str, ...]
    extra_cflags: tuple[str, ...]
    link_flags: tuple[str, ...]
    uses_screens_obj: bool
    optional: bool


TIGER_C_TEST_SPECS: Final[tuple[TigerCTestSpec, ...]] = (
    TigerCTestSpec(
        name="test_protocol",
        primary_source="helper/test_protocol.c",
        extra_sources=("helper/protocol.c",),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_transport",
        primary_source="helper/test_transport.c",
        extra_sources=(
            "helper/protocol.c",
            "helper/transport_mem.c",
            "helper/transport_alsa.c",
        ),
        extra_cflags=(),
        link_flags=("-ldl",),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_sim",
        primary_source="helper/test_sim.c",
        extra_sources=("helper/protocol.c", "helper/transport_mem.c"),
        extra_cflags=(),
        link_flags=("-lm",),
        uses_screens_obj=True,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_options",
        primary_source="helper/app/test_app_options.c",
        extra_sources=("helper/app/app_options.c",),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_lights",
        primary_source="helper/app/test_app_lights.c",
        extra_sources=("helper/app/app_lights.c",),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_controller",
        primary_source="helper/app/test_app_controller.c",
        extra_sources=(
            "helper/app/app_controller.c",
            "helper/app/app_options.c",
            "helper/app/app_lights.c",
            "helper/protocol.c",
            "helper/transport_mem.c",
        ),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_pages_sound",
        primary_source="helper/app/test_app_pages_sound.c",
        extra_sources=("helper/app/app_pages_sound.c",),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_pages_arrange",
        primary_source="helper/app/test_app_pages_arrange.c",
        extra_sources=("helper/app/app_pages_arrange.c",),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_app_daemon",
        primary_source="helper/app/test_app_daemon.c",
        extra_sources=(
            "helper/app/app_daemon.c",
            "helper/app/app_controller.c",
            "helper/app/app_options.c",
            "helper/app/app_lights.c",
            "helper/protocol.c",
            "helper/transport_mem.c",
        ),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_properties",
        primary_source="helper/test_properties.c",
        extra_sources=(
            "helper/protocol.c",
            "helper/transport_mem.c",
            "helper/app/app_options.c",
            "helper/app/app_lights.c",
            "helper/app/app_controller.c",
        ),
        extra_cflags=(),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
    TigerCTestSpec(
        name="test_transport_unix",
        primary_source="helper/test_transport_unix.c",
        extra_sources=("helper/protocol.c", "helper/transport_unix.c"),
        extra_cflags=("-D_POSIX_C_SOURCE=200809L",),
        link_flags=(),
        uses_screens_obj=False,
        optional=False,
    ),
)

invariant(len(TIGER_C_TEST_SPECS) == 11, "TIGER_C_TEST_SPECS count mismatch")


@dataclass(frozen=True, slots=True)
class TargetSpec:
    """Compilation and ELF verification specification for one build target."""

    name: str
    helper_name: str
    launcher_name: str
    zig_target: str | None
    zig_cpu: str | None
    gcc_compiler: str
    gcc_arch_flags: tuple[str, ...]
    elf_class: str | None
    elf_machine: str | None
    use_older_glibc: bool


@dataclass(frozen=True, slots=True)
class BuildConfig:
    """Parsed CLI configuration for a build or verification invocation."""

    target: str
    toolchain: str
    out_dir: Path
    gen1_libdir: Path | None
    gen2_libdir: Path | None
    zig_path: str | None
    run_tests: bool
    tiger_tests_only: bool
    verify_only: bool
    verbose: bool


@dataclass(frozen=True, slots=True)
class CommandResult:
    """Subprocess execution outcome."""

    returncode: int
    output: str


@dataclass(frozen=True, slots=True)
class ElfReport:
    """Structured ELF inspection summary for one compiled binary."""

    binary_path: Path
    size_bytes: int
    elf_class: str | None
    elf_machine: str | None
    needed_libs: tuple[str, ...]
    glibc_versions: tuple[str, ...]
    glibc_version_max: str | None
    tool_available: bool


TARGET_SPECS: Final[dict[str, TargetSpec]] = {
    "arm32": TargetSpec(
        name="arm32",
        helper_name="s61helper",
        launcher_name="libs61launch.so",
        zig_target="arm-linux-gnueabihf.2.31",
        zig_cpu="cortex_a17",
        gcc_compiler="arm-linux-gnueabihf-gcc",
        gcc_arch_flags=("-march=armv7-a", "-mfpu=neon-vfpv4", "-mfloat-abi=hard"),
        elf_class="ELF32",
        elf_machine="ARM",
        use_older_glibc=True,
    ),
    "arm64": TargetSpec(
        name="arm64",
        helper_name="s61helper64",
        launcher_name="libs61launch64.so",
        zig_target="aarch64-linux-gnu.2.31",
        zig_cpu="cortex_a55",
        gcc_compiler="aarch64-linux-gnu-gcc",
        gcc_arch_flags=("-march=armv8-a",),
        elf_class="ELF64",
        elf_machine="AArch64",
        use_older_glibc=True,
    ),
    "native": TargetSpec(
        name="native",
        helper_name="s61helper-native",
        launcher_name="libs61launch-native.so",
        zig_target=None,
        zig_cpu=None,
        gcc_compiler="gcc",
        gcc_arch_flags=(),
        elf_class=None,
        elf_machine=None,
        use_older_glibc=False,
    ),
}


def main(argv: Sequence[str] | None = None) -> int:
    """CLI entrypoint for building, verifying, and testing s61-mpc binaries."""
    config = parse_cli_args(argv)
    targets = resolve_targets(config.target)
    try:
        if config.tiger_tests_only:
            run_tiger_tests(repo_root=REPO_ROOT, verbose=config.verbose)
            return 0
        if not config.verify_only:
            build_targets(config=config, repo_root=REPO_ROOT)

        enforce_glibc_max = (not config.verify_only) and (config.toolchain == "zig")
        verify_outputs(
            repo_root=REPO_ROOT,
            out_dir=config.out_dir,
            targets=targets,
            enforce_glibc_max=enforce_glibc_max,
            verbose=config.verbose,
        )
        if config.run_tests:
            run_test_suite(repo_root=REPO_ROOT, verbose=config.verbose)
    except BuildError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


def parse_cli_args(argv: Sequence[str] | None = None) -> BuildConfig:
    """Parse and validate command-line flags."""
    parser = argparse.ArgumentParser(
        prog="tools/build.py",
        description="Build and verify s61-mpc helper and launcher binaries.",
    )
    parser.add_argument("--target", choices=VALID_TARGETS, default="all")
    parser.add_argument("--toolchain", choices=VALID_TOOLCHAINS, default="zig")
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT_DIR)
    parser.add_argument("--gen1-libdir", type=Path, default=None)
    parser.add_argument("--gen2-libdir", type=Path, default=None)
    parser.add_argument("--zig", type=str, default=None)
    parser.add_argument(
        "--test",
        action="store_true",
        help="Run helper/test.sh and all Phase 1-3 TigerStyle test suites.",
    )
    parser.add_argument(
        "--tiger-tests-only",
        action="store_true",
        help="Skip build/verify and run only Phase 1-3 TigerStyle test suites.",
    )
    parser.add_argument(
        "--verify-only",
        action="store_true",
        help="Skip compilation and verify version sync plus existing ELF outputs.",
    )
    parser.add_argument("--verbose", action="store_true")
    parsed = parser.parse_args(argv)
    return BuildConfig(
        target=parsed.target,
        toolchain=parsed.toolchain,
        out_dir=parsed.out_dir,
        gen1_libdir=parsed.gen1_libdir,
        gen2_libdir=parsed.gen2_libdir,
        zig_path=parsed.zig,
        run_tests=parsed.test,
        tiger_tests_only=parsed.tiger_tests_only,
        verify_only=parsed.verify_only,
        verbose=parsed.verbose,
    )


def resolve_targets(target_name: str) -> tuple[str, ...]:
    """Expand a CLI target selector into concrete target names."""
    invariant(target_name in VALID_TARGETS, f"unexpected target selector: {target_name}")
    if target_name == "all":
        return ("arm32", "arm64")
    return (target_name,)


def generate_alsa_stub_source(symbols: tuple[str, ...]) -> str:
    """Generate minimal C stub source defining the required snd_seq_* symbols."""
    invariant(len(symbols) > 0, "ALSA stub symbol list must be non-empty")
    lines = ["/* Auto-generated link-time stub for libasound.so.2. */"]
    for symbol in symbols:
        invariant(
            bool(ALSA_SYMBOL_RE.match(symbol)),
            f"invalid ALSA symbol name: {symbol!r}",
        )
        lines.append(f"int {symbol}(void) {{ return 0; }}")
    result = "\n".join(lines) + "\n"
    invariant(len(lines) == len(symbols) + 1, "stub source line count mismatch")
    return result


def generate_alsa_stub_map(symbols: tuple[str, ...]) -> str:
    """Generate linker version script exporting stub symbols under ALSA_0.9."""
    invariant(len(symbols) > 0, "ALSA stub symbol list must be non-empty")
    exported = []
    for symbol in symbols:
        invariant(
            bool(ALSA_SYMBOL_RE.match(symbol)),
            f"invalid ALSA symbol name: {symbol!r}",
        )
        exported.append(f"        {symbol};")
    body = "\n".join(exported)
    return (
        f"{ALSA_STUB_VERSION_NODE} {{\n"
        f"    global:\n"
        f"{body}\n"
        f"    local:\n"
        f"        *;\n"
        f"}};\n"
    )


def parse_version_header(header_path: Path) -> str:
    """Extract VERSION string from helper/version.h."""
    invariant(isinstance(header_path, Path), "header_path must be a Path")
    try:
        content = header_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise BuildError(f"cannot read version header {header_path}: {exc}") from exc
    match = VERSION_HEADER_RE.search(content)
    if match is None:
        raise BuildError(f"VERSION macro not found in {header_path}")
    version_text = match.group(1).strip()
    if not version_text:
        raise BuildError(f"VERSION macro is empty in {header_path}")
    return version_text


def parse_lua_version(lua_path: Path) -> str:
    """Extract setup.version string from kompleteKontrolS61Controls.lua."""
    invariant(isinstance(lua_path, Path), "lua_path must be a Path")
    try:
        size_bytes = lua_path.stat().st_size
    except OSError as exc:
        raise BuildError(f"cannot stat Lua script {lua_path}: {exc}") from exc
    if size_bytes > TEXT_READ_BYTES_MAX:
        raise BuildError(f"Lua script exceeds {TEXT_READ_BYTES_MAX} bytes: {lua_path}")
    try:
        content = lua_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise BuildError(f"cannot read Lua script {lua_path}: {exc}") from exc
    match = LUA_VERSION_RE.search(content)
    if match is None:
        raise BuildError(f"setup.version assignment not found in {lua_path}")
    version_text = match.group(1).strip()
    if not version_text:
        raise BuildError(f"setup.version is empty in {lua_path}")
    return version_text


def verify_version_sync(repo_root: Path) -> str:
    """Verify helper/version.h and kompleteKontrolS61Controls.lua have identical versions."""
    invariant(isinstance(repo_root, Path), "repo_root must be a Path")
    header_version = parse_version_header(repo_root / "helper" / "version.h")
    lua_version = parse_lua_version(repo_root / "kompleteKontrolS61Controls.lua")
    if header_version != lua_version:
        raise BuildError(
            f"version mismatch: helper/version.h has {header_version!r}, "
            f"kompleteKontrolS61Controls.lua has {lua_version!r}"
        )
    return header_version


def parse_glibc_version_tuple(version_text: str) -> tuple[int, ...]:
    """Convert a dotted numeric version string such as '2.31' into an integer tuple."""
    stripped = version_text.strip()
    if not stripped:
        raise ValueError("empty GLIBC version string")
    parts = stripped.split(".")
    if len(parts) < 2:
        raise ValueError(f"GLIBC version must have at least major.minor: {version_text!r}")
    numbers: list[int] = []
    for part in parts:
        if not part.isdigit():
            raise ValueError(f"non-numeric component in GLIBC version: {version_text!r}")
        numbers.append(int(part))
    result = tuple(numbers)
    invariant(len(result) >= 2, "parsed GLIBC version must have >= 2 components")
    return result


def extract_glibc_versions(objdump_output: str) -> list[str]:
    """Return unique GLIBC version strings found in objdump output, sorted ascending."""
    found = set(GLIBC_SYM_RE.findall(objdump_output))
    return sorted(found, key=parse_glibc_version_tuple)


def max_glibc_version(versions: Sequence[str]) -> str | None:
    """Return the highest GLIBC version string by numeric tuple order, or None."""
    if not versions:
        return None
    return max(versions, key=parse_glibc_version_tuple)


def parse_readelf_header(readelf_output: str) -> tuple[str | None, str | None]:
    """Extract (Class, Machine) from `readelf -h` output."""
    class_match = ELF_CLASS_RE.search(readelf_output)
    machine_match = ELF_MACHINE_RE.search(readelf_output)
    elf_class = class_match.group(1).strip() if class_match else None
    elf_machine = machine_match.group(1).strip() if machine_match else None
    return elf_class, elf_machine


def parse_readelf_needed(readelf_output: str) -> list[str]:
    """Extract NEEDED shared library names from `readelf -d` output."""
    return NEEDED_RE.findall(readelf_output)


def inspect_elf_binary(
    *,
    binary_path: Path,
    timeout_seconds: int = COMMAND_TIMEOUT_SECONDS,
) -> ElfReport:
    """Inspect an ELF binary using readelf and objdump when available on PATH."""
    invariant(timeout_seconds > 0, "timeout_seconds must be positive")
    if not binary_path.is_file():
        raise BuildError(f"expected output binary not found: {binary_path}")

    size_bytes = binary_path.stat().st_size
    readelf_bin = shutil.which("readelf")
    objdump_bin = shutil.which("objdump")
    if readelf_bin is None or objdump_bin is None:
        return ElfReport(
            binary_path=binary_path,
            size_bytes=size_bytes,
            elf_class=None,
            elf_machine=None,
            needed_libs=(),
            glibc_versions=(),
            glibc_version_max=None,
            tool_available=False,
        )

    header_res = _run_command(
        [readelf_bin, "-h", str(binary_path)],
        timeout_seconds=timeout_seconds,
        verbose=False,
    )
    dynamic_res = _run_command(
        [readelf_bin, "-d", str(binary_path)],
        timeout_seconds=timeout_seconds,
        verbose=False,
    )
    dynsym_res = _run_command(
        [objdump_bin, "-T", str(binary_path)],
        timeout_seconds=timeout_seconds,
        verbose=False,
    )
    if header_res.returncode != 0 or dynamic_res.returncode != 0 or dynsym_res.returncode != 0:
        raise BuildError(f"ELF inspection failed for {binary_path}")

    elf_class, elf_machine = parse_readelf_header(header_res.output)
    needed_libs = tuple(parse_readelf_needed(dynamic_res.output))
    glibc_versions = tuple(extract_glibc_versions(dynsym_res.output))
    return ElfReport(
        binary_path=binary_path,
        size_bytes=size_bytes,
        elf_class=elf_class,
        elf_machine=elf_machine,
        needed_libs=needed_libs,
        glibc_versions=glibc_versions,
        glibc_version_max=max_glibc_version(glibc_versions),
        tool_available=True,
    )


def verify_elf_report(
    *,
    report: ElfReport,
    expected_class: str | None,
    expected_machine: str | None,
    required_needed: tuple[str, ...],
    forbidden_needed: tuple[str, ...],
    glibc_version_max_allowed: tuple[int, ...] | None,
) -> list[str]:
    """Validate an ElfReport against architecture, NEEDED, and GLIBC constraints."""
    invariant(report.size_bytes >= 0, "binary size must be non-negative")
    errors: list[str] = []
    if not report.tool_available:
        return errors

    name = report.binary_path.name
    if expected_class is not None and report.elf_class != expected_class:
        errors.append(f"{name}: expected class {expected_class}, got {report.elf_class}")
    if expected_machine is not None and report.elf_machine != expected_machine:
        errors.append(f"{name}: expected machine {expected_machine}, got {report.elf_machine}")

    needed_set = set(report.needed_libs)
    for lib in required_needed:
        if lib not in needed_set:
            errors.append(f"{name}: missing required NEEDED library {lib}")
    for lib in forbidden_needed:
        if lib in needed_set:
            errors.append(f"{name}: forbidden NEEDED library present: {lib}")

    if glibc_version_max_allowed is not None and report.glibc_version_max is not None:
        observed = parse_glibc_version_tuple(report.glibc_version_max)
        if observed > glibc_version_max_allowed:
            limit_str = ".".join(str(x) for x in glibc_version_max_allowed)
            errors.append(
                f"{name}: max GLIBC_{report.glibc_version_max} exceeds GLIBC_{limit_str}"
            )
    return errors


def verify_outputs(
    *,
    repo_root: Path,
    out_dir: Path,
    targets: tuple[str, ...],
    enforce_glibc_max: bool,
    verbose: bool,
) -> list[ElfReport]:
    """Verify version consistency and inspect all expected ELF binaries."""
    invariant(len(targets) > 0, "targets must be non-empty")
    version_text = verify_version_sync(repo_root)
    print(f"OK   version sync: {version_text}")

    glibc_limit = GLIBC_VERSION_MAX_ZIG if enforce_glibc_max else None
    reports: list[ElfReport] = []
    all_errors: list[str] = []

    for target_name in targets:
        spec = TARGET_SPECS[target_name]
        binary_checks = (
            (spec.helper_name, ("libasound.so.2", "libc.so.6", "libm.so.6"), ()),
            (spec.launcher_name, ("libc.so.6",), ("libasound.so.2",)),
        )
        for filename, required_libs, forbidden_libs in binary_checks:
            report = inspect_elf_binary(binary_path=out_dir / filename)
            reports.append(report)
            _print_elf_summary(report=report, verbose=verbose)
            errors = verify_elf_report(
                report=report,
                expected_class=spec.elf_class,
                expected_machine=spec.elf_machine,
                required_needed=required_libs,
                forbidden_needed=forbidden_libs,
                glibc_version_max_allowed=glibc_limit,
            )
            all_errors.extend(errors)

    if all_errors:
        joined = "\n  ".join(all_errors)
        raise BuildError(f"ELF verification failed:\n  {joined}")
    return reports


def build_targets(*, config: BuildConfig, repo_root: Path) -> None:
    """Compile s61helper and libs61launch for all requested targets."""
    invariant(config.toolchain in VALID_TOOLCHAINS, "unsupported toolchain")
    targets = resolve_targets(config.target)
    exports_map = repo_root / "tools" / "exports.map"
    if not exports_map.is_file():
        raise BuildError(f"missing linker exports map: {exports_map}")

    zig_argv = _resolve_zig_argv(config.zig_path) if config.toolchain == "zig" else None
    config.out_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="s61-build-") as temp_name:
        temp_dir = Path(temp_name)
        alsa_include_root = _prepare_alsa_include_dir(temp_dir)
        for target_name in targets:
            spec = TARGET_SPECS[target_name]
            _build_single_target(
                spec=spec,
                config=config,
                repo_root=repo_root,
                exports_map=exports_map,
                alsa_include_root=alsa_include_root,
                temp_dir=temp_dir,
                zig_argv=zig_argv,
            )


def run_test_suite(*, repo_root: Path, verbose: bool) -> None:
    """Execute legacy helper/test.sh and all Phase 1-3 TigerStyle test suites."""
    invariant(isinstance(repo_root, Path), "repo_root must be a Path")
    test_script = repo_root / "helper" / "test.sh"
    if not test_script.is_file():
        raise BuildError(f"missing test script: {test_script}")

    print("RUN  helper/test.sh")
    helper_res = _run_command(
        ["sh", str(test_script)],
        cwd=repo_root,
        timeout_seconds=TEST_TIMEOUT_SECONDS,
        verbose=verbose,
    )
    if helper_res.output.strip():
        print(helper_res.output.rstrip())
    if helper_res.returncode != 0:
        raise BuildError(f"helper/test.sh failed with exit code {helper_res.returncode}")

    run_tiger_tests(repo_root=repo_root, verbose=verbose)


def run_tiger_tests(*, repo_root: Path, verbose: bool) -> None:
    """Compile and run all Phase 1-3 TigerStyle C, Lua, and Python test suites."""
    invariant(isinstance(repo_root, Path), "repo_root must be a Path")
    host_cc = _resolve_host_cc()
    helper_dir = repo_root / "helper"

    with tempfile.TemporaryDirectory(prefix="s61-tiger-tests-") as temp_name:
        temp_dir = Path(temp_name)
        screens_obj = _compile_tiger_screens_object(
            host_cc=host_cc,
            helper_dir=helper_dir,
            temp_dir=temp_dir,
            verbose=verbose,
        )
        for spec in TIGER_C_TEST_SPECS:
            _run_single_tiger_c_test(
                spec=spec,
                host_cc=host_cc,
                repo_root=repo_root,
                helper_dir=helper_dir,
                screens_obj=screens_obj,
                temp_dir=temp_dir,
                verbose=verbose,
            )

    _run_tiger_python_step(
        label="tools/test_lua_protocol.py",
        argv=[sys.executable, str(repo_root / "tools" / "test_lua_protocol.py")],
        repo_root=repo_root,
        verbose=verbose,
    )
    _run_tiger_python_step(
        label="tools/bundle_lua.py --check",
        argv=[sys.executable, str(repo_root / "tools" / "bundle_lua.py"), "--check"],
        repo_root=repo_root,
        verbose=verbose,
    )
    _run_tiger_python_step(
        label="python3 -m unittest discover -s tools -p test_*.py",
        argv=[
            sys.executable,
            "-m",
            "unittest",
            "discover",
            "-s",
            "tools",
            "-p",
            "test_*.py",
        ],
        repo_root=repo_root,
        verbose=verbose,
    )


def _resolve_host_cc() -> str:
    """Locate host C compiler (gcc or cc) for native ASan/UBSan test builds."""
    for candidate in ("gcc", "cc"):
        found = shutil.which(candidate)
        if found is not None:
            return found
    raise BuildError("host C compiler (gcc/cc) not found on PATH")


def _compile_tiger_screens_object(
    *,
    host_cc: str,
    helper_dir: Path,
    temp_dir: Path,
    verbose: bool,
) -> Path:
    """Compile legacy helper/screens.c as a separate object with sanitizers."""
    screens_c = helper_dir / "screens.c"
    if not screens_c.is_file():
        raise BuildError(f"missing required source for test_sim: {screens_c}")
    screens_obj = temp_dir / "screens.o"
    cmd = [
        host_cc,
        *TIGER_LEGACY_OBJ_FLAGS,
        f"-I{helper_dir}",
        "-c",
        str(screens_c),
        "-o",
        str(screens_obj),
    ]
    res = _run_command(cmd, timeout_seconds=TIGER_TEST_TIMEOUT_SECONDS, verbose=verbose)
    if res.returncode != 0 or not screens_obj.is_file():
        raise BuildError(f"failed to compile screens.c:\n{res.output}")
    return screens_obj


def _run_single_tiger_c_test(
    *,
    spec: TigerCTestSpec,
    host_cc: str,
    repo_root: Path,
    helper_dir: Path,
    screens_obj: Path,
    temp_dir: Path,
    verbose: bool,
) -> None:
    """Compile under strict C11+ASan+UBSan flags and execute one C test binary."""
    primary_path = repo_root / spec.primary_source
    if not primary_path.is_file():
        if spec.optional:
            return
        raise BuildError(f"missing required TigerStyle test source: {primary_path}")

    source_paths: list[str] = [str(primary_path)]
    for rel_src in spec.extra_sources:
        src_path = repo_root / rel_src
        if not src_path.is_file():
            raise BuildError(f"missing source {src_path} for {spec.name}")
        source_paths.append(str(src_path))
    if spec.uses_screens_obj:
        source_paths.append(str(screens_obj))

    bin_path = temp_dir / spec.name
    compile_cmd = [
        host_cc,
        *TIGER_C_FLAGS,
        *spec.extra_cflags,
        f"-I{helper_dir}",
        *source_paths,
        *spec.link_flags,
        "-o",
        str(bin_path),
    ]
    print(f"RUN  {spec.name}")
    compile_res = _run_command(
        compile_cmd,
        cwd=repo_root,
        timeout_seconds=TIGER_TEST_TIMEOUT_SECONDS,
        verbose=verbose,
    )
    if compile_res.returncode != 0 or not bin_path.is_file():
        raise BuildError(f"failed to compile {spec.name}:\n{compile_res.output}")

    run_res = _run_command(
        [str(bin_path)],
        cwd=repo_root,
        timeout_seconds=TIGER_TEST_TIMEOUT_SECONDS,
        verbose=verbose,
    )
    if run_res.output.strip():
        print(run_res.output.rstrip())
    if run_res.returncode != 0:
        raise BuildError(f"{spec.name} failed with exit code {run_res.returncode}")


def _run_tiger_python_step(
    *,
    label: str,
    argv: Sequence[str],
    repo_root: Path,
    verbose: bool,
) -> None:
    """Execute one Python verification step inside run_tiger_tests()."""
    invariant(len(argv) > 0, "argv must be non-empty")
    print(f"RUN  {label}")
    res = _run_command(
        argv,
        cwd=repo_root,
        timeout_seconds=TIGER_TEST_TIMEOUT_SECONDS,
        verbose=verbose,
    )
    if res.output.strip():
        print(res.output.rstrip())
    if res.returncode != 0:
        raise BuildError(f"{label} failed with exit code {res.returncode}")


def _run_command(
    argv: Sequence[str],
    *,
    timeout_seconds: int,
    verbose: bool,
    cwd: Path | None = None,
) -> CommandResult:
    """Run an external command with a mandatory timeout."""
    invariant(len(argv) > 0, "command argv must be non-empty")
    invariant(timeout_seconds > 0, "timeout_seconds must be positive")
    if verbose:
        print(f"  $ {' '.join(argv)}")
    try:
        completed = subprocess.run(
            list(argv),
            cwd=cwd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout_seconds,
            check=False,
        )
    except FileNotFoundError as exc:
        return CommandResult(returncode=127, output=f"command not found: {argv[0]} ({exc})")
    except subprocess.TimeoutExpired as exc:
        raise BuildError(f"command timed out after {timeout_seconds}s: {argv[0]}") from exc
    except OSError as exc:
        return CommandResult(returncode=126, output=f"could not execute {argv[0]}: {exc}")
    decoded = completed.stdout.decode("utf-8", errors="replace") if completed.stdout else ""
    return CommandResult(returncode=completed.returncode, output=decoded)


def _resolve_zig_argv(explicit_path: str | None) -> list[str]:
    """Locate a working zig compiler command from --zig, $ZIG, or PATH."""
    candidates: list[list[str]] = []
    if explicit_path:
        candidates.append(_zig_argv_from_path(explicit_path))
    env_zig = os.environ.get("ZIG")
    if env_zig:
        candidates.append(_zig_argv_from_path(env_zig))
    on_path = shutil.which("zig")
    if on_path:
        candidates.append([on_path])

    for argv in candidates:
        result = _run_command(
            [*argv, "version"],
            timeout_seconds=COMMAND_TIMEOUT_SECONDS,
            verbose=False,
        )
        if result.returncode == 0 and result.output.strip():
            return argv

    raise BuildError(
        "zig toolchain not found. Install zig (or pass --zig PATH / set $ZIG), "
        "or use --toolchain gcc."
    )


def _zig_argv_from_path(path_text: str) -> list[str]:
    """Build argv prefix from a zig binary path or python-with-ziglang path."""
    base = Path(path_text).name.lower()
    if base.startswith("python"):
        return [path_text, "-m", "ziglang"]
    return [path_text]


def _prepare_alsa_include_dir(temp_dir: Path) -> Path:
    """Copy system ALSA headers into an isolated include directory for cross-builds."""
    if not (ALSA_INCLUDE_SYSTEM_DIR / "asoundlib.h").is_file():
        raise BuildError(
            f"ALSA headers not found in {ALSA_INCLUDE_SYSTEM_DIR}. "
            "Install libasound2-dev (Debian/Ubuntu) or alsa-lib (Arch)."
        )
    include_root = temp_dir / "include"
    shutil.copytree(ALSA_INCLUDE_SYSTEM_DIR, include_root / "alsa")
    return include_root


def _compiler_prefix(*, spec: TargetSpec, toolchain: str, zig_argv: list[str] | None) -> list[str]:
    """Return the compiler executable and target/arch flags for one TargetSpec."""
    if toolchain == "zig":
        invariant(zig_argv is not None, "zig_argv required for zig toolchain")
        prefix = [*zig_argv, "cc"]
        if spec.zig_target is not None:
            prefix.extend(["-target", spec.zig_target])
        if spec.zig_cpu is not None:
            prefix.append(f"-mcpu={spec.zig_cpu}")
        return prefix

    compiler_path = shutil.which(spec.gcc_compiler)
    if compiler_path is None:
        raise BuildError(f"GCC compiler not found on PATH: {spec.gcc_compiler}")
    return [compiler_path, *spec.gcc_arch_flags]


def _resolve_alsa_libdir(
    *,
    spec: TargetSpec,
    config: BuildConfig,
    compiler_cmd: list[str],
    temp_dir: Path,
) -> Path | None:
    """Return directory containing libasound.so.2, compiling a link-time stub if needed."""
    override_dir: Path | None = None
    if spec.name == "arm32":
        override_dir = config.gen1_libdir
    elif spec.name == "arm64":
        override_dir = config.gen2_libdir

    if override_dir is not None:
        lib_path = override_dir / ALSA_STUB_SONAME
        if not lib_path.is_file():
            raise BuildError(f"missing {ALSA_STUB_SONAME} in override libdir: {override_dir}")
        return override_dir.resolve()

    if spec.name == "native":
        return None

    return _compile_alsa_stub(
        spec=spec,
        compiler_cmd=compiler_cmd,
        temp_dir=temp_dir,
        verbose=config.verbose,
    )


def _compile_alsa_stub(
    *,
    spec: TargetSpec,
    compiler_cmd: list[str],
    temp_dir: Path,
    verbose: bool,
) -> Path:
    """Compile a link-time libasound.so.2 stub in temp_dir for cross-linking."""
    stub_dir = temp_dir / f"alsa-stub-{spec.name}"
    stub_dir.mkdir(parents=True, exist_ok=True)
    stub_c = stub_dir / "alsa_stub.c"
    stub_map = stub_dir / "alsa_stub.map"
    stub_so = stub_dir / ALSA_STUB_SONAME

    stub_c.write_text(generate_alsa_stub_source(ALSA_STUB_SYMBOLS), encoding="utf-8")
    stub_map.write_text(generate_alsa_stub_map(ALSA_STUB_SYMBOLS), encoding="utf-8")

    cmd = [
        *compiler_cmd,
        "-shared",
        "-fPIC",
        "-O2",
        f"-Wl,-soname,{ALSA_STUB_SONAME}",
        f"-Wl,--version-script={stub_map}",
        "-o",
        str(stub_so),
        str(stub_c),
    ]
    res = _run_command(cmd, timeout_seconds=COMMAND_TIMEOUT_SECONDS, verbose=verbose)
    if res.returncode != 0 or not stub_so.is_file():
        raise BuildError(f"failed to compile ALSA stub for {spec.name}:\n{res.output}")
    return stub_dir


def _build_single_target(
    *,
    spec: TargetSpec,
    config: BuildConfig,
    repo_root: Path,
    exports_map: Path,
    alsa_include_root: Path,
    temp_dir: Path,
    zig_argv: list[str] | None,
) -> None:
    """Build s61helper and libs61launch for a single TargetSpec."""
    compiler_cmd = _compiler_prefix(spec=spec, toolchain=config.toolchain, zig_argv=zig_argv)
    alsa_libdir = _resolve_alsa_libdir(
        spec=spec,
        config=config,
        compiler_cmd=compiler_cmd,
        temp_dir=temp_dir,
    )
    common_cflags = ["-O2", "-Wall", "-Wextra", "-D_GNU_SOURCE="]
    if config.toolchain == "gcc" and spec.use_older_glibc:
        common_cflags.extend(["-include", str(repo_root / "helper" / "older_glibc.h")])

    print(f"BUILD {spec.name} ({config.toolchain})")
    _build_helper_binary(
        spec=spec,
        compiler_cmd=compiler_cmd,
        common_cflags=common_cflags,
        helper_dir=repo_root / "helper",
        out_dir=config.out_dir,
        alsa_include_root=alsa_include_root,
        alsa_libdir=alsa_libdir,
        verbose=config.verbose,
    )
    _build_launcher_library(
        spec=spec,
        compiler_cmd=compiler_cmd,
        common_cflags=common_cflags,
        helper_dir=repo_root / "helper",
        out_dir=config.out_dir,
        exports_map=exports_map,
        verbose=config.verbose,
    )


def _build_helper_binary(
    *,
    spec: TargetSpec,
    compiler_cmd: list[str],
    common_cflags: list[str],
    helper_dir: Path,
    out_dir: Path,
    alsa_include_root: Path,
    alsa_libdir: Path | None,
    verbose: bool,
) -> None:
    """Compile and link the s61helper executable."""
    sources = [str(helper_dir / name) for name in HELPER_SOURCES]
    out_path = out_dir / spec.helper_name
    cmd = [
        *compiler_cmd,
        *common_cflags,
        "-isystem",
        str(alsa_include_root),
        "-Wl,-s",
        "-o",
        str(out_path),
        *sources,
        "-pthread",
    ]
    if alsa_libdir is not None:
        cmd.extend(
            [
                str(alsa_libdir / ALSA_STUB_SONAME),
                f"-Wl,-rpath-link,{alsa_libdir}",
                "-Wl,--allow-shlib-undefined",
            ]
        )
    else:
        cmd.append("-lasound")
    cmd.extend(["-lm", "-ldl"])

    res = _run_command(cmd, timeout_seconds=COMMAND_TIMEOUT_SECONDS, verbose=verbose)
    if res.returncode != 0:
        raise BuildError(f"failed to build {spec.helper_name}:\n{res.output}")


def _build_launcher_library(
    *,
    spec: TargetSpec,
    compiler_cmd: list[str],
    common_cflags: list[str],
    helper_dir: Path,
    out_dir: Path,
    exports_map: Path,
    verbose: bool,
) -> None:
    """Compile and link libs61launch*.so with full binary hygiene."""
    out_path = out_dir / spec.launcher_name
    cmd = [
        *compiler_cmd,
        *common_cflags,
        "-shared",
        "-fPIC",
        *LAUNCHER_HYGIENE_FLAGS,
        f"-Wl,--version-script={exports_map}",
        "-o",
        str(out_path),
        str(helper_dir / LAUNCHER_SOURCE),
        "-ldl",
    ]
    res = _run_command(cmd, timeout_seconds=COMMAND_TIMEOUT_SECONDS, verbose=verbose)
    if res.returncode != 0:
        raise BuildError(f"failed to build {spec.launcher_name}:\n{res.output}")


def _print_elf_summary(*, report: ElfReport, verbose: bool) -> None:
    """Print one-line ELF verification summary for a binary."""
    size_text = _format_size_bytes(report.size_bytes)
    if not report.tool_available:
        print(f"OK   {report.binary_path.name:<22} {size_text:>8}  (readelf/objdump unavailable)")
        return
    arch_text = f"{report.elf_class or '?'}/{report.elf_machine or '?'}"
    glibc_text = f"GLIBC_{report.glibc_version_max}" if report.glibc_version_max else "GLIBC=none"
    needed_text = ", ".join(report.needed_libs) if report.needed_libs else "none"
    print(f"OK   {report.binary_path.name:<22} {size_text:>8}  {arch_text:<14} {glibc_text:<12}")
    if verbose:
        print(f"     NEEDED: {needed_text}")


def _format_size_bytes(size_bytes: int) -> str:
    """Format a byte count into a human-readable string."""
    invariant(size_bytes >= 0, "size_bytes must be non-negative")
    if size_bytes < 1024:
        return f"{size_bytes} B"
    if size_bytes < 1024 * 1024:
        return f"{size_bytes / 1024.0:.1f} KB"
    return f"{size_bytes / (1024.0 * 1024.0):.1f} MB"


if __name__ == "__main__":
    raise SystemExit(main())
