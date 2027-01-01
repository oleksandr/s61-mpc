#!/usr/bin/env python3
"""Remote discovery, deployment, and Lua ABI probe tooling for S61/S49 MK2 on Akai MPC.

Standard library only. All subprocess and socket operations enforce explicit timeouts.
"""

from __future__ import annotations

import argparse
import ipaddress
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path
from typing import Final, Literal

EXIT_CODE_OK: Final[int] = 0
EXIT_CODE_ERROR: Final[int] = 1
EXIT_CODE_USAGE: Final[int] = 2

SSH_PORT_DEFAULT: Final[int] = 22
SSH_PORT_MIN: Final[int] = 1
SSH_PORT_MAX: Final[int] = 65535
SSH_USER_DEFAULT: Final[str] = "root"
SSH_CONNECT_TIMEOUT_S: Final[int] = 8
SSH_COMMAND_TIMEOUT_S_DEFAULT: Final[float] = 30.0
SSH_COMMAND_TIMEOUT_S_MAX: Final[float] = 600.0
SCP_TIMEOUT_S_DEFAULT: Final[float] = 120.0
LOGS_TIMEOUT_S_DEFAULT: Final[float] = 300.0
LOGS_TIMEOUT_S_MAX: Final[float] = 3600.0

DISCOVER_TIMEOUT_S_DEFAULT: Final[float] = 1.0
DISCOVER_TIMEOUT_S_MAX: Final[float] = 10.0
DISCOVER_WORKERS_MAX: Final[int] = 16
DISCOVER_SUBNET_HOSTS_MAX: Final[int] = 1024

MDNS_HOSTNAMES_DEFAULT: Final[tuple[str, ...]] = (
    "mpc.local",
    "mpc-live.local",
    "mpc-live-iii.local",
    "mpc-live-iii",
    "mpc-one.local",
    "mpc-x.local",
    "mpc-key.local",
)

MPC_DEVICE_FOLDER_NAME: Final[str] = "Komplete-Kontrol-S61-MK2"
MPC_DEVICES_SUBPATH: Final[str] = "MPC Documents/Devices/Komplete-Kontrol-S61-MK2"
MPC_SERVICE_NAME: Final[str] = "acvs"
HELPER_LOG_PATH: Final[str] = "/tmp/s61helper.log"

COMMON_DEPLOY_FILES: Final[tuple[str, ...]] = (
    "kompleteKontrolS61.ini",
    "kompleteKontrolS61.lua",
    "kompleteKontrolS61Controls.ini",
    "kompleteKontrolS61Controls.lua",
    "LICENSE",
    "helper/fonts/OFL-TitilliumWeb.txt",
)

ArchName = Literal["arm32", "arm64"]

ARCH_BINARY_FILES: Final[dict[ArchName, tuple[str, ...]]] = {
    "arm32": ("helper/out/libs61launch.so", "helper/out/s61helper"),
    "arm64": ("helper/out/libs61launch64.so", "helper/out/s61helper64"),
}

ARCH_EXECUTABLE_NAMES: Final[dict[ArchName, str]] = {
    "arm32": "s61helper",
    "arm64": "s61helper64",
}

PRESERVED_FILENAMES: Final[frozenset[str]] = frozenset({"options.txt", "samples.txt"})

ABI_REQUIRED_SYMBOLS: Final[tuple[str, ...]] = (
    "lua_pushstring",
    "lua_tolstring",
    "luaL_setfuncs",
)
ABI_EXPORT_BINDS: Final[frozenset[str]] = frozenset({"GLOBAL", "WEAK"})
ABI_EXPORT_VISIBILITIES: Final[frozenset[str]] = frozenset({"DEFAULT", "PROTECTED"})

VERSION_DEFINE_RE: Final[re.Pattern[str]] = re.compile(r'#define\s+VERSION\s+"([^"]+)"')
LDD_PATH_RE: Final[re.Pattern[str]] = re.compile(r"(/[^\s]+)")


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


# Module-load invariant checks ensure static tables never drift out of sync.
invariant(DISCOVER_WORKERS_MAX > 0, "DISCOVER_WORKERS_MAX must be positive")
invariant(DISCOVER_SUBNET_HOSTS_MAX > 0, "DISCOVER_SUBNET_HOSTS_MAX must be positive")
invariant(SSH_PORT_MIN <= SSH_PORT_DEFAULT <= SSH_PORT_MAX, "default SSH port out of range")
invariant(len(COMMON_DEPLOY_FILES) == 6, "expected 6 common deployment files")
invariant(
    PRESERVED_FILENAMES.isdisjoint({Path(path).name for path in COMMON_DEPLOY_FILES}),
    "common deployment files must not collide with preserved user files",
)
invariant(
    PRESERVED_FILENAMES.isdisjoint(
        {Path(path).name for files in ARCH_BINARY_FILES.values() for path in files}
    ),
    "architecture binary files must not collide with preserved user files",
)


class DeployToolError(Exception):
    """Base operational error for MPC deployment tooling."""


class DiscoveryError(DeployToolError):
    """Raised when network discovery configuration or execution fails."""


class SshCommandError(DeployToolError):
    """Raised when an SSH or SCP subprocess fails or times out."""


class ArchDetectionError(DeployToolError):
    """Raised when a remote MPC architecture string is unsupported."""


class StagingError(DeployToolError):
    """Raised when required local deployment artifacts are missing or invalid."""


class AbiProbeError(DeployToolError):
    """Raised when the remote Lua ABI probe fails to execute."""


@dataclass(frozen=True, slots=True)
class SshTarget:
    """Connection parameters for an Akai MPC SSH endpoint."""

    host: str
    user: str = SSH_USER_DEFAULT
    port: int = SSH_PORT_DEFAULT


@dataclass(frozen=True, slots=True)
class DiscoveredHost:
    """Result of probing a single mDNS name or subnet IP address."""

    query: str
    address_ip: str
    ssh_open: bool
    source: Literal["mdns", "subnet"]


@dataclass(frozen=True, slots=True)
class DeployPlan:
    """Immutable deployment plan computed before mutating the target MPC."""

    arch: ArchName
    uname_machine: str
    version: str
    remote_dir: str
    source_files: tuple[Path, ...]
    staged_filenames: tuple[str, ...]
    stale_filenames: tuple[str, ...]
    preserved_filenames: tuple[str, ...]
    dry_run: bool


@dataclass(frozen=True, slots=True)
class AbiProbeResult:
    """Parsed result of inspecting the running MPC binary for exported Lua symbols."""

    mpc_pid: str
    mpc_exe_path: str
    lua_libraries: tuple[str, ...]
    symbols_exported: tuple[str, ...]
    symbols_missing: tuple[str, ...]
    supported: bool
    verdict: str


CommandRunner = Callable[[list[str], float], subprocess.CompletedProcess[str]]


def main(argv: list[str] | None = None) -> int:
    """Entry point for CLI execution."""
    parser = build_argument_parser()
    args = parser.parse_args(argv)
    try:
        return dispatch_cli(args)
    except DeployToolError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_CODE_ERROR


def build_argument_parser() -> argparse.ArgumentParser:
    """Build the CLI argument parser using long flags exclusively."""
    parser = argparse.ArgumentParser(
        prog="mpc_deploy.py",
        description="Discover Akai MPC devices, deploy S61/S49 MK2 files, and probe Lua ABI.",
    )
    _add_discovery_arguments(parser)
    _add_remote_arguments(parser)
    return parser


def _add_discovery_arguments(parser: argparse.ArgumentParser) -> None:
    """Register discovery-related long CLI flags."""
    parser.add_argument(
        "--discover",
        action="store_true",
        help="Probe common MPC mDNS hostnames and optional --subnet for SSH port 22.",
    )
    parser.add_argument(
        "--subnet",
        type=str,
        default=None,
        help="Optional IPv4 CIDR subnet to probe for SSH port 22 (e.g., 192.168.1.0/24).",
    )
    parser.add_argument(
        "--timeout-s",
        type=float,
        default=DISCOVER_TIMEOUT_S_DEFAULT,
        help=f"Per-host discovery timeout in seconds (default: {DISCOVER_TIMEOUT_S_DEFAULT}).",
    )


def _add_remote_arguments(parser: argparse.ArgumentParser) -> None:
    """Register SSH, deployment, ABI probe, restart, and log streaming long CLI flags."""
    parser.add_argument(
        "--host",
        type=str,
        default=None,
        help="Target MPC hostname or IP address for deploy, probe, restart, or logs.",
    )
    parser.add_argument(
        "--user",
        type=str,
        default=SSH_USER_DEFAULT,
        help=f"SSH username on the MPC (default: {SSH_USER_DEFAULT}).",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=SSH_PORT_DEFAULT,
        help=f"SSH port on the MPC (default: {SSH_PORT_DEFAULT}).",
    )
    parser.add_argument(
        "--deploy",
        action="store_true",
        help="Deploy controller scripts and arch-matched helper binaries to the MPC.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Show planned deployment actions without modifying the remote MPC.",
    )
    parser.add_argument(
        "--restart",
        action="store_true",
        help="Restart the MPC application service (acvs) over SSH.",
    )
    parser.add_argument(
        "--logs",
        action="store_true",
        help="Stream /tmp/s61helper.log and journalctl -f over SSH.",
    )
    parser.add_argument(
        "--probe-abi",
        action="store_true",
        help="Run a read-only SSH check for exported Lua C API symbols in the MPC binary.",
    )
    parser.add_argument(
        "--remote-dir",
        type=str,
        default=None,
        help="Explicit remote target directory (overrides auto-detection).",
    )
    parser.add_argument(
        "--arch",
        choices=("arm32", "arm64"),
        default=None,
        help="Override target architecture (useful for offline --dry-run).",
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="Path to the s61-mpc repository root.",
    )
    parser.add_argument(
        "--logs-timeout-s",
        type=float,
        default=LOGS_TIMEOUT_S_DEFAULT,
        help=f"Upper bound in seconds for --logs streaming (default: {LOGS_TIMEOUT_S_DEFAULT}).",
    )


def dispatch_cli(args: argparse.Namespace) -> int:
    """Validate CLI arguments and execute the selected operation(s)."""
    has_action = any([args.discover, args.deploy, args.probe_abi, args.restart, args.logs])
    if not has_action:
        print(
            "error: specify at least one action: --discover, --deploy, --probe-abi, "
            "--restart, or --logs",
            file=sys.stderr,
        )
        return EXIT_CODE_USAGE

    if args.discover:
        results = discover_devices(
            hostnames=MDNS_HOSTNAMES_DEFAULT,
            subnet_cidr=args.subnet,
            port=args.port,
            timeout_s=args.timeout_s,
        )
        print_discovery_results(results)
        if not any([args.deploy, args.probe_abi, args.restart, args.logs]):
            return EXIT_CODE_OK if any(item.ssh_open for item in results) else EXIT_CODE_ERROR

    if not any([args.deploy, args.probe_abi, args.restart, args.logs]):
        return EXIT_CODE_OK

    if not args.host:
        print(
            "error: --host is required for --deploy, --probe-abi, --restart, and --logs",
            file=sys.stderr,
        )
        return EXIT_CODE_USAGE

    target = SshTarget(host=args.host.strip(), user=args.user.strip(), port=args.port)
    validate_ssh_target(target)

    if args.probe_abi:
        result = probe_remote_abi(target=target, timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT)
        print_abi_probe_result(result)

    if args.deploy:
        plan = deploy_to_mpc(
            target=target,
            repo_root=args.repo_root.resolve(),
            remote_dir_override=args.remote_dir,
            arch_override=args.arch,
            dry_run=args.dry_run,
        )
        print_deploy_summary(plan)

    if args.restart:
        restart_mpc_service(target=target, dry_run=args.dry_run)

    if args.logs:
        stream_mpc_logs(target=target, timeout_s=args.logs_timeout_s)

    return EXIT_CODE_OK


def validate_ssh_target(target: SshTarget) -> None:
    """Validate SSH target fields before invoking network or subprocess calls."""
    if not target.host:
        raise DeployToolError("SSH host must be non-empty")
    if not target.user:
        raise DeployToolError("SSH user must be non-empty")
    if not (SSH_PORT_MIN <= target.port <= SSH_PORT_MAX):
        raise DeployToolError(f"SSH port out of range: {target.port}")


def map_uname_to_arch(uname_machine: str) -> ArchName:
    """Map `uname -m` output to canonical architecture ('arm32' or 'arm64')."""
    invariant(isinstance(uname_machine, str), "uname_machine must be a string")
    normalized = uname_machine.strip().lower()
    if normalized in ("aarch64", "arm64"):
        return "arm64"
    if normalized in ("armv7l", "armv7", "armv7hl", "armhf", "arm32"):
        return "arm32"
    raise ArchDetectionError(f"unsupported remote architecture: {uname_machine!r}")


def read_repo_version(repo_root: Path) -> str:
    """Extract the VERSION string from helper/version.h."""
    invariant(repo_root.is_absolute(), "repo_root must be an absolute path")
    version_path = repo_root / "helper" / "version.h"
    if not version_path.is_file():
        raise StagingError(f"missing version header: {version_path}")
    content = version_path.read_text(encoding="utf-8")
    match = VERSION_DEFINE_RE.search(content)
    if match is None:
        raise StagingError(f"VERSION define not found in {version_path}")
    version = match.group(1).strip()
    invariant(len(version) > 0, "parsed version must be non-empty")
    return version


def is_preserved_filename(filename: str) -> bool:
    """Return True if filename is a user state file that must never be overwritten."""
    invariant(len(filename) > 0, "filename must be non-empty")
    return Path(filename).name in PRESERVED_FILENAMES


def select_deploy_files(*, repo_root: Path, arch: ArchName) -> tuple[Path, ...]:
    """Return verified source Paths for the requested MPC architecture."""
    invariant(repo_root.is_absolute(), "repo_root must be an absolute path")
    invariant(arch in ARCH_BINARY_FILES, f"invalid arch: {arch}")
    relative_paths = COMMON_DEPLOY_FILES + ARCH_BINARY_FILES[arch]
    resolved: list[Path] = []
    missing: list[str] = []
    for rel_path in relative_paths:
        full_path = repo_root / rel_path
        invariant(
            not is_preserved_filename(full_path.name),
            f"deploy list must never include preserved file {full_path.name}",
        )
        if full_path.is_file():
            resolved.append(full_path)
        else:
            missing.append(str(full_path))
    if missing:
        joined = ", ".join(missing)
        raise StagingError(f"missing deployment files for {arch}: {joined}")
    invariant(len(resolved) == len(relative_paths), "resolved count must match expected count")
    return tuple(resolved)


def get_stale_arch_filenames(arch: ArchName) -> tuple[str, ...]:
    """Return binary filenames belonging to the opposite architecture for safe cleanup."""
    invariant(arch in ARCH_BINARY_FILES, f"invalid arch: {arch}")
    opposite: ArchName = "arm32" if arch == "arm64" else "arm64"
    stale = tuple(Path(path).name for path in ARCH_BINARY_FILES[opposite])
    for name in stale:
        invariant(
            not is_preserved_filename(name),
            f"stale cleanup list must never include preserved file {name}",
        )
    return stale


def stage_deploy_files(*, source_files: tuple[Path, ...], staging_dir: Path) -> tuple[Path, ...]:
    """Copy deployment files into a clean staging directory with strict preservation checks."""
    invariant(len(source_files) > 0, "source_files must be non-empty")
    invariant(staging_dir.is_dir(), "staging_dir must exist before staging")
    staged: list[Path] = []
    seen_names: set[str] = set()
    for source_path in source_files:
        filename = source_path.name
        invariant(
            not is_preserved_filename(filename),
            f"refusing to stage preserved file: {filename}",
        )
        invariant(filename not in seen_names, f"duplicate staged filename: {filename}")
        seen_names.add(filename)
        target_path = staging_dir / filename
        shutil.copy2(source_path, target_path)
        invariant(
            target_path.stat().st_size == source_path.stat().st_size,
            f"staged size mismatch for {filename}",
        )
        staged.append(target_path)
    invariant(
        PRESERVED_FILENAMES.isdisjoint(seen_names),
        "staged files must be disjoint from preserved files",
    )
    return tuple(staged)


def build_deploy_plan(
    *,
    repo_root: Path,
    uname_machine: str,
    remote_dir: str,
    dry_run: bool,
) -> DeployPlan:
    """Create a validated immutable DeployPlan without performing remote mutations."""
    invariant(len(remote_dir.strip()) > 0, "remote_dir must be non-empty")
    arch = map_uname_to_arch(uname_machine)
    version = read_repo_version(repo_root)
    source_files = select_deploy_files(repo_root=repo_root, arch=arch)
    staged_filenames = tuple(path.name for path in source_files)
    stale_filenames = get_stale_arch_filenames(arch)
    invariant(
        PRESERVED_FILENAMES.isdisjoint(staged_filenames),
        "plan staged filenames must never include preserved files",
    )
    invariant(
        PRESERVED_FILENAMES.isdisjoint(stale_filenames),
        "plan stale filenames must never include preserved files",
    )
    return DeployPlan(
        arch=arch,
        uname_machine=uname_machine.strip(),
        version=version,
        remote_dir=remote_dir.strip(),
        source_files=source_files,
        staged_filenames=staged_filenames,
        stale_filenames=stale_filenames,
        preserved_filenames=tuple(sorted(PRESERVED_FILENAMES)),
        dry_run=dry_run,
    )


def build_remote_prepare_script(*, remote_dir: str, stale_filenames: tuple[str, ...]) -> str:
    """Build a remote POSIX shell script that creates remote_dir and removes stale arch files."""
    invariant(len(remote_dir) > 0, "remote_dir must be non-empty")
    for name in stale_filenames:
        invariant(
            not is_preserved_filename(name),
            f"remote prepare script must never delete preserved file: {name}",
        )
    quoted_dir = shlex.quote(remote_dir)
    lines = [f"mkdir -p {quoted_dir}"]
    for name in stale_filenames + tuple(ARCH_EXECUTABLE_NAMES.values()):
        quoted_stale = shlex.quote(f"{remote_dir.rstrip('/')}/{name}")
        lines.append(f"rm -f {quoted_stale}")
    return " && ".join(lines)


def build_remote_finalize_script(*, remote_dir: str, arch: ArchName) -> str:
    """Build a remote shell script to mark the arch-matched helper binary executable."""
    invariant(len(remote_dir) > 0, "remote_dir must be non-empty")
    invariant(arch in ARCH_EXECUTABLE_NAMES, f"invalid arch: {arch}")
    helper_name = ARCH_EXECUTABLE_NAMES[arch]
    quoted_helper = shlex.quote(f"{remote_dir.rstrip('/')}/{helper_name}")
    return f"chmod 755 {quoted_helper}"


def deploy_to_mpc(
    *,
    target: SshTarget,
    repo_root: Path,
    remote_dir_override: str | None = None,
    arch_override: ArchName | None = None,
    dry_run: bool = False,
    runner: CommandRunner | None = None,
) -> DeployPlan:
    """Detect remote arch, stage files, and deploy to MPC while preserving user files."""
    validate_ssh_target(target)
    exec_runner = runner or _run_subprocess
    if arch_override is not None:
        uname_machine = "aarch64" if arch_override == "arm64" else "armv7l"
    else:
        uname_machine = detect_remote_uname(target=target, runner=exec_runner)

    if remote_dir_override is not None:
        remote_dir = remote_dir_override.strip()
        if not remote_dir.startswith("/"):
            raise DeployToolError(f"--remote-dir must be an absolute path: {remote_dir!r}")
    elif dry_run and arch_override is not None:
        remote_dir = f"/media/az01-internal-sd/{MPC_DEVICES_SUBPATH}"
    else:
        remote_dir = detect_remote_devices_dir(target=target, runner=exec_runner)

    plan = build_deploy_plan(
        repo_root=repo_root,
        uname_machine=uname_machine,
        remote_dir=remote_dir,
        dry_run=dry_run,
    )
    if dry_run:
        return plan

    with tempfile.TemporaryDirectory(prefix="s61-deploy-") as temp_dir_str:
        staging_dir = Path(temp_dir_str) / MPC_DEVICE_FOLDER_NAME
        staging_dir.mkdir(mode=0o700)
        staged_paths = stage_deploy_files(source_files=plan.source_files, staging_dir=staging_dir)
        prepare_script = build_remote_prepare_script(
            remote_dir=plan.remote_dir,
            stale_filenames=plan.stale_filenames,
        )
        run_ssh_command(
            target=target,
            remote_script=prepare_script,
            timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT,
            runner=exec_runner,
        )
        copy_files_via_scp(
            target=target,
            local_files=staged_paths,
            remote_dir=plan.remote_dir,
            timeout_s=SCP_TIMEOUT_S_DEFAULT,
            runner=exec_runner,
        )
        finalize_script = build_remote_finalize_script(
            remote_dir=plan.remote_dir,
            arch=plan.arch,
        )
        run_ssh_command(
            target=target,
            remote_script=finalize_script,
            timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT,
            runner=exec_runner,
        )
    return plan


def discover_devices(
    *,
    hostnames: tuple[str, ...] = MDNS_HOSTNAMES_DEFAULT,
    subnet_cidr: str | None = None,
    port: int = SSH_PORT_DEFAULT,
    timeout_s: float = DISCOVER_TIMEOUT_S_DEFAULT,
) -> tuple[DiscoveredHost, ...]:
    """Probe mDNS hostnames and an optional IPv4 subnet for SSH port reachability."""
    if not (0.05 <= timeout_s <= DISCOVER_TIMEOUT_S_MAX):
        raise DiscoveryError(
            f"--timeout-s must be between 0.05 and {DISCOVER_TIMEOUT_S_MAX}, got {timeout_s}"
        )
    if not (SSH_PORT_MIN <= port <= SSH_PORT_MAX):
        raise DiscoveryError(f"--port out of range: {port}")

    targets: list[tuple[str, Literal["mdns", "subnet"]]] = [(name, "mdns") for name in hostnames]
    if subnet_cidr is not None:
        subnet_ips = expand_subnet_hosts(subnet_cidr)
        targets.extend((ip_str, "subnet") for ip_str in subnet_ips)

    invariant(len(targets) > 0, "discovery target list must be non-empty")
    worker_count = min(DISCOVER_WORKERS_MAX, len(targets))
    results: list[DiscoveredHost] = []

    with ThreadPoolExecutor(max_workers=worker_count) as executor:
        future_map = {
            executor.submit(
                _probe_single_host,
                query=query,
                source=source,
                port=port,
                timeout_s=timeout_s,
            ): (query, source)
            for query, source in targets
        }
        for future in as_completed(future_map):
            results.append(future.result())

    results.sort(key=lambda item: (0 if item.source == "mdns" else 1, item.query))
    return tuple(results)


def expand_subnet_hosts(subnet_cidr: str) -> tuple[str, ...]:
    """Parse an IPv4 CIDR subnet and return bounded host IP strings."""
    invariant(isinstance(subnet_cidr, str), "subnet_cidr must be a string")
    try:
        network = ipaddress.ip_network(subnet_cidr.strip(), strict=False)
    except ValueError as exc:
        raise DiscoveryError(f"invalid --subnet CIDR {subnet_cidr!r}: {exc}") from exc
    if not isinstance(network, ipaddress.IPv4Network):
        raise DiscoveryError("only IPv4 subnets are supported for --subnet probing")
    if network.prefixlen == 32:
        host_count = network.num_addresses
        hosts = [str(network.network_address)]
    else:
        host_count = max(0, network.num_addresses - 2)
        if host_count > DISCOVER_SUBNET_HOSTS_MAX:
            raise DiscoveryError(
                f"subnet {network} has {host_count} hosts (max {DISCOVER_SUBNET_HOSTS_MAX})"
            )
        hosts = [str(addr) for addr in network.hosts()]
    invariant(len(hosts) <= DISCOVER_SUBNET_HOSTS_MAX, "expanded subnet exceeded host bound")
    return tuple(hosts)


def build_abi_probe_script() -> str:
    """Return the read-only remote shell script that inspects the running MPC Lua ABI."""
    return (
        "PID=$(pidof MPC 2>/dev/null | awk '{print $1}'); "
        "printf 'MPC_PID=%s\\n' \"$PID\"; "
        'if [ -n "$PID" ]; then '
        '  EXE=$(readlink -f "/proc/$PID/exe" 2>/dev/null); '
        "  printf 'MPC_EXE=%s\\n' \"$EXE\"; "
        '  if [ -n "$EXE" ]; then '
        "    echo '@@LDD_BEGIN'; "
        '    ldd "$EXE" 2>/dev/null || true; '
        "    echo '@@LDD_END'; "
        "    echo '@@DYNSYM_BEGIN'; "
        '    readelf --dyn-syms -W "$EXE" 2>/dev/null || true; '
        '    for lib in $(ldd "$EXE" 2>/dev/null | awk '
        "'/[Ll]ua/ {for (i=1; i<=NF; i++) if ($i ~ /^\\//) print $i}'); do "
        '      readelf --dyn-syms -W "$lib" 2>/dev/null || true; '
        "    done; "
        "    echo '@@DYNSYM_END'; "
        "  fi; "
        "fi"
    )


def probe_remote_abi(
    *,
    target: SshTarget,
    timeout_s: float = SSH_COMMAND_TIMEOUT_S_DEFAULT,
    runner: CommandRunner | None = None,
) -> AbiProbeResult:
    """Run the read-only Lua ABI probe over SSH and parse the result."""
    validate_ssh_target(target)
    exec_runner = runner or _run_subprocess
    completed = run_ssh_command(
        target=target,
        remote_script=build_abi_probe_script(),
        timeout_s=timeout_s,
        runner=exec_runner,
    )
    return parse_abi_probe_output(completed.stdout)


def parse_abi_probe_output(raw_output: str) -> AbiProbeResult:
    """Parse structured MPC PID, ldd, and readelf --dyn-syms output into an ABI verdict."""
    invariant(isinstance(raw_output, str), "raw_output must be a string")
    mpc_pid = _extract_kv_field(raw_output, "MPC_PID=")
    mpc_exe_path = _extract_kv_field(raw_output, "MPC_EXE=")
    ldd_block = _extract_marked_block(raw_output, "@@LDD_BEGIN", "@@LDD_END")
    dynsym_block = _extract_marked_block(raw_output, "@@DYNSYM_BEGIN", "@@DYNSYM_END")

    lua_libs = _parse_lua_libraries(ldd_block)
    exported_set = _parse_exported_dynsyms(dynsym_block)
    symbols_exported = tuple(sym for sym in ABI_REQUIRED_SYMBOLS if sym in exported_set)
    symbols_missing = tuple(sym for sym in ABI_REQUIRED_SYMBOLS if sym not in exported_set)

    invariant(
        len(symbols_exported) + len(symbols_missing) == len(ABI_REQUIRED_SYMBOLS),
        "exported and missing symbol sets must partition ABI_REQUIRED_SYMBOLS",
    )

    if not mpc_pid or not mpc_exe_path:
        return AbiProbeResult(
            mpc_pid=mpc_pid,
            mpc_exe_path=mpc_exe_path,
            lua_libraries=lua_libs,
            symbols_exported=(),
            symbols_missing=ABI_REQUIRED_SYMBOLS,
            supported=False,
            verdict="UNKNOWN: running MPC process or executable path could not be inspected.",
        )

    supported = len(symbols_missing) == 0
    if supported:
        verdict = (
            "SUPPORTED: native luaopen_* C IPC modules can resolve all required Lua C API symbols."
        )
    else:
        missing_text = ", ".join(symbols_missing)
        verdict = (
            "NOT SUPPORTED: native luaopen_* C IPC modules cannot resolve hidden/missing "
            f"Lua symbols ({missing_text})."
        )
    return AbiProbeResult(
        mpc_pid=mpc_pid,
        mpc_exe_path=mpc_exe_path,
        lua_libraries=lua_libs,
        symbols_exported=symbols_exported,
        symbols_missing=symbols_missing,
        supported=supported,
        verdict=verdict,
    )


def restart_mpc_service(
    *,
    target: SshTarget,
    dry_run: bool = False,
    runner: CommandRunner | None = None,
) -> None:
    """Restart the MPC application systemd unit over SSH."""
    validate_ssh_target(target)
    if dry_run:
        print(f"[dry-run] would run: systemctl restart {MPC_SERVICE_NAME} on {target.host}")
        return
    exec_runner = runner or _run_subprocess
    run_ssh_command(
        target=target,
        remote_script=f"systemctl restart {shlex.quote(MPC_SERVICE_NAME)}",
        timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT,
        runner=exec_runner,
    )
    print(f"restarted {MPC_SERVICE_NAME} on {target.host}")


def stream_mpc_logs(
    *,
    target: SshTarget,
    timeout_s: float = LOGS_TIMEOUT_S_DEFAULT,
) -> None:
    """Stream /tmp/s61helper.log and journalctl -f over SSH with an explicit upper timeout."""
    validate_ssh_target(target)
    if not (1.0 <= timeout_s <= LOGS_TIMEOUT_S_MAX):
        raise DeployToolError(
            f"--logs-timeout-s must be between 1.0 and {LOGS_TIMEOUT_S_MAX}, got {timeout_s}"
        )
    quoted_log = shlex.quote(HELPER_LOG_PATH)
    remote_script = (
        "trap 'kill 0' EXIT INT TERM; "
        f"if [ -f {quoted_log} ]; then "
        f"  tail -n 50 -f {quoted_log} | sed 's/^/[s61helper] /' & "
        "else "
        f"  echo '[s61helper] {HELPER_LOG_PATH} not found yet'; "
        "fi; "
        "journalctl -f -n 50 | sed 's/^/[journal] /'"
    )
    cmd = [*build_ssh_base_command(target), f"sh -c {shlex.quote(remote_script)}"]
    try:
        subprocess.run(cmd, check=False, timeout=timeout_s)
    except FileNotFoundError as exc:
        raise SshCommandError("ssh binary not found on PATH") from exc
    except subprocess.TimeoutExpired:
        print(f"log stream reached timeout ({timeout_s}s); exiting.")
    except KeyboardInterrupt:
        print("log stream stopped by user.")


def detect_remote_uname(*, target: SshTarget, runner: CommandRunner) -> str:
    """Query `uname -m` on the remote MPC over SSH."""
    completed = run_ssh_command(
        target=target,
        remote_script="uname -m",
        timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT,
        runner=runner,
    )
    uname_machine = completed.stdout.strip()
    if not uname_machine:
        raise ArchDetectionError("remote `uname -m` returned empty output")
    return uname_machine


def detect_remote_devices_dir(*, target: SshTarget, runner: CommandRunner) -> str:
    """Locate the internal MPC Documents/Devices/Komplete-Kontrol-S61-MK2 directory over SSH."""
    folder = shlex.quote(MPC_DEVICE_FOLDER_NAME)
    remote_script = (
        "for root in /nvme /media/az01-internal-sd* /media/az01-internal* "
        "/media/acvs-content* /media/acvs-synths*; do "
        '  [ -d "$root" ] || continue; '
        f'  if [ -d "$root/MPC Documents/Devices/{folder}" ] || '
        '     [ -d "$root/MPC Documents" ]; then '
        f"    printf '%s/MPC Documents/Devices/%s\\n' \"$root\" {folder}; exit 0; "
        "  fi; "
        "done; "
        "for root in /nvme /media/az01-internal-sd* /media/az01-internal*; do "
        '  [ -d "$root" ] || continue; '
        f"  printf '%s/MPC Documents/Devices/%s\\n' \"$root\" {folder}; exit 0; "
        "done; "
        "exit 1"
    )
    completed = run_ssh_command(
        target=target,
        remote_script=remote_script,
        timeout_s=SSH_COMMAND_TIMEOUT_S_DEFAULT,
        runner=runner,
    )
    detected = completed.stdout.strip().splitlines()
    if not detected or not detected[0].startswith("/"):
        raise DeployToolError("could not locate MPC internal storage; pass --remote-dir explicitly")
    return detected[0]


def build_ssh_base_command(target: SshTarget) -> list[str]:
    """Construct the base OpenSSH command with explicit non-interactive options."""
    validate_ssh_target(target)
    return [
        "ssh",
        "-p",
        str(target.port),
        "-o",
        "StrictHostKeyChecking=no",
        "-o",
        "UserKnownHostsFile=/dev/null",
        "-o",
        "LogLevel=ERROR",
        "-o",
        f"ConnectTimeout={SSH_CONNECT_TIMEOUT_S}",
        f"{target.user}@{target.host}",
    ]


def run_ssh_command(
    *,
    target: SshTarget,
    remote_script: str,
    timeout_s: float,
    runner: CommandRunner,
) -> subprocess.CompletedProcess[str]:
    """Execute a POSIX shell snippet on the target MPC with an explicit timeout."""
    invariant(len(remote_script) > 0, "remote_script must be non-empty")
    invariant(0.1 <= timeout_s <= SSH_COMMAND_TIMEOUT_S_MAX, "timeout_s out of bounds")
    cmd = [*build_ssh_base_command(target), f"sh -c {shlex.quote(remote_script)}"]
    completed = runner(cmd, timeout_s)
    if completed.returncode != 0:
        detail = (completed.stderr or completed.stdout).strip()
        raise SshCommandError(
            f"SSH command failed on {target.host} (exit {completed.returncode}): {detail}"
        )
    return completed


def copy_files_via_scp(
    *,
    target: SshTarget,
    local_files: tuple[Path, ...],
    remote_dir: str,
    timeout_s: float,
    runner: CommandRunner,
) -> None:
    """Copy staged files to the target MPC directory via SCP with an explicit timeout."""
    invariant(len(local_files) > 0, "local_files must be non-empty")
    invariant(len(remote_dir) > 0, "remote_dir must be non-empty")
    for path in local_files:
        invariant(
            not is_preserved_filename(path.name),
            f"SCP must never overwrite preserved file: {path.name}",
        )
    remote_spec = f"{target.user}@{target.host}:{shlex.quote(remote_dir.rstrip('/') + '/')}"
    cmd = [
        "scp",
        "-O",
        "-P",
        str(target.port),
        "-o",
        "StrictHostKeyChecking=no",
        "-o",
        "UserKnownHostsFile=/dev/null",
        "-o",
        "LogLevel=ERROR",
        "-o",
        f"ConnectTimeout={SSH_CONNECT_TIMEOUT_S}",
        *[str(path) for path in local_files],
        remote_spec,
    ]
    completed = runner(cmd, timeout_s)
    if completed.returncode != 0:
        detail = (completed.stderr or completed.stdout).strip()
        raise SshCommandError(
            f"SCP transfer failed to {target.host} (exit {completed.returncode}): {detail}"
        )


def print_discovery_results(results: tuple[DiscoveredHost, ...]) -> None:
    """Print a human-readable table of discovery probe results."""
    print(f"{'SOURCE':<8}  {'QUERY':<20}  {'ADDRESS':<16}  {'SSH:22'}")
    print(f"{'-' * 8}  {'-' * 20}  {'-' * 16}  {'-' * 10}")
    for item in results:
        if item.source == "subnet" and not item.ssh_open:
            continue
        status = "open" if item.ssh_open else "closed"
        address = item.address_ip or "-"
        print(f"{item.source:<8}  {item.query:<20}  {address:<16}  {status}")


def print_deploy_summary(plan: DeployPlan) -> None:
    """Print a concise summary of the executed or planned deployment."""
    prefix = "[dry-run] " if plan.dry_run else ""
    print(f"{prefix}S61/S49 MK2 deployment summary:")
    print(f"  version:    {plan.version}")
    print(f"  arch:       {plan.arch} ({plan.uname_machine})")
    print(f"  remote_dir: {plan.remote_dir}")
    print(f"  files ({len(plan.staged_filenames)}):  {', '.join(plan.staged_filenames)}")
    print(f"  preserved:  {', '.join(plan.preserved_filenames)}")
    if plan.stale_filenames:
        print(f"  cleaned:    {', '.join(plan.stale_filenames)}")


def print_abi_probe_result(result: AbiProbeResult) -> None:
    """Print the Lua ABI probe findings and clear support verdict."""
    print("MPC Lua ABI probe:")
    print(f"  mpc_pid:   {result.mpc_pid or '(not running)'}")
    print(f"  mpc_exe:   {result.mpc_exe_path or '(unknown)'}")
    lua_libs = ", ".join(result.lua_libraries) if result.lua_libraries else "(none linked)"
    print(f"  lua_libs:  {lua_libs}")
    exported = ", ".join(result.symbols_exported) if result.symbols_exported else "(none)"
    missing = ", ".join(result.symbols_missing) if result.symbols_missing else "(none)"
    print(f"  exported:  {exported}")
    print(f"  missing:   {missing}")
    print(f"  verdict:   {result.verdict}")


def _run_subprocess(cmd: list[str], timeout_s: float) -> subprocess.CompletedProcess[str]:
    """Execute a subprocess with explicit timeout and UTF-8 capture."""
    invariant(len(cmd) > 0, "subprocess command must be non-empty")
    invariant(timeout_s > 0.0, "timeout_s must be positive")
    try:
        return subprocess.run(
            cmd,
            check=False,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout_s,
        )
    except FileNotFoundError as exc:
        raise SshCommandError(f"command not found: {cmd[0]}") from exc
    except subprocess.TimeoutExpired as exc:
        raise SshCommandError(f"command timed out after {timeout_s}s: {cmd[0]}") from exc


def _probe_single_host(
    *,
    query: str,
    source: Literal["mdns", "subnet"],
    port: int,
    timeout_s: float,
) -> DiscoveredHost:
    """Resolve a host (if needed) and probe TCP connectivity on SSH port."""
    address_ip = query if source == "subnet" else ""
    if source == "mdns":
        try:
            infos = socket.getaddrinfo(query, port, family=socket.AF_INET, type=socket.SOCK_STREAM)
            if infos:
                address_ip = str(infos[0][4][0])
        except OSError:
            return DiscoveredHost(query=query, address_ip="", ssh_open=False, source=source)

    target_addr = address_ip or query
    try:
        with socket.create_connection((target_addr, port), timeout=timeout_s):
            return DiscoveredHost(query=query, address_ip=address_ip, ssh_open=True, source=source)
    except OSError:
        return DiscoveredHost(query=query, address_ip=address_ip, ssh_open=False, source=source)


def _extract_kv_field(text: str, prefix: str) -> str:
    """Extract the first line value matching a key= prefix."""
    for line in text.splitlines():
        if line.startswith(prefix):
            return line[len(prefix) :].strip()
    return ""


def _extract_marked_block(text: str, begin_marker: str, end_marker: str) -> str:
    """Extract text between begin_marker and end_marker lines."""
    lines = text.splitlines()
    collecting = False
    collected: list[str] = []
    for line in lines:
        stripped = line.strip()
        if stripped == begin_marker:
            collecting = True
            continue
        if stripped == end_marker and collecting:
            break
        if collecting:
            collected.append(line)
    return "\n".join(collected)


def _parse_lua_libraries(ldd_block: str) -> tuple[str, ...]:
    """Extract linked Lua shared library paths from ldd output."""
    libraries: list[str] = []
    for line in ldd_block.splitlines():
        if "lua" not in line.lower():
            continue
        match = LDD_PATH_RE.search(line)
        if match is not None and match.group(1) not in libraries:
            libraries.append(match.group(1))
    return tuple(libraries)


def _parse_exported_dynsyms(dynsym_block: str) -> frozenset[str]:
    """Parse readelf --dyn-syms -W output and return exported symbol names."""
    exported: set[str] = set()
    for line in dynsym_block.splitlines():
        parts = line.split()
        if len(parts) < 8 or not parts[0].endswith(":"):
            continue
        bind = parts[4]
        visibility = parts[5]
        section_index = parts[6]
        raw_name = parts[7]
        if bind not in ABI_EXPORT_BINDS:
            continue
        if visibility not in ABI_EXPORT_VISIBILITIES:
            continue
        if section_index == "UND":
            continue
        symbol_name = raw_name.split("@", 1)[0]
        if symbol_name:
            exported.add(symbol_name)
    return frozenset(exported)


if __name__ == "__main__":
    sys.exit(main())
