#!/usr/bin/env python3
"""Measure line and branch coverage for the TigerStyle C core using gcov JSON.

Compiles all TigerStyle C test suites with --coverage into a temporary
directory, executes them, aggregates per-file gcov JSON statistics across the
core modules, prints a summary table, and fails when coverage is empty or drops
below the configured floor.
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Final

import build

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
HELPER_DIR: Final[Path] = REPO_ROOT / "helper"
COV_TIMEOUT_SECONDS: Final[int] = 90
DEFAULT_MIN_LINE_PCT: Final[float] = 80.0

# Apple's own `gcc`/`gcov` are clang/llvm-cov aliases with a different, incompatible gcov
# dialect (no --json-format). Real GNU gcc+gcov, from `brew install gcc` on macOS, installs
# under a versioned name to avoid clobbering Apple's, so try those first.
GCC_CANDIDATE_VERSIONS: Final[tuple[str, ...]] = ("-16", "-15", "-14", "-13", "-12", "-11", "")

CORE_SOURCES: Final[tuple[str, ...]] = (
    "helper/protocol.c",
    "helper/transport_mem.c",
    "helper/usb.c",
    "helper/display.c",
    "helper/app/app_options.c",
    "helper/app/app_lights.c",
    "helper/app/app_pages_sound.c",
    "helper/app/app_pages_arrange.c",
    "helper/app/app_feed.c",
    "helper/app/app_controller.c",
    "helper/app/app_daemon.c",
    "helper/app/app_runtime.c",
    "helper/app/app_backend.c",
)


@dataclass(frozen=True, slots=True)
class FileCoverage:
    """Aggregated line and branch counts for one C source file."""

    rel_path: str
    lines_hit: int
    lines_total: int
    branches_taken: int
    branches_total: int

    @property
    def line_pct(self) -> float:
        return (100.0 * self.lines_hit / self.lines_total) if self.lines_total > 0 else 0.0

    @property
    def branch_pct(self) -> float:
        return (
            (100.0 * self.branches_taken / self.branches_total) if self.branches_total > 0 else 0.0
        )


def _run(cmd: list[str], *, cwd: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        cmd,
        cwd=cwd,
        capture_output=True,
        text=True,
        timeout=COV_TIMEOUT_SECONDS,
        check=False,
    )


def _compile_and_run_suite(
    *,
    spec: build.TigerCTestSpec,
    cc: str,
    work_dir: Path,
    screens_obj: Path,
    extra_isystem_flags: Sequence[str],
) -> None:
    suite_dir = work_dir / spec.name
    suite_dir.mkdir(parents=True, exist_ok=True)
    binary = suite_dir / spec.name
    sources = [str(REPO_ROOT / spec.primary_source)]
    sources.extend(str(REPO_ROOT / src) for src in spec.extra_sources)
    cmd = [
        cc,
        "-std=c11",
        "-O0",
        "--coverage",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-Wpedantic",
        "-Wshadow",
        "-I",
        str(HELPER_DIR),
        *extra_isystem_flags,
        *spec.extra_cflags,
        *sources,
    ]
    if spec.uses_screens_obj:
        cmd.append(str(screens_obj))
    cmd.extend(["-o", str(binary), *spec.link_flags])

    res = _run(cmd, cwd=suite_dir)
    if res.returncode != 0:
        raise RuntimeError(f"compile {spec.name} failed:\n{res.stderr}")
    run_res = _run([str(binary)], cwd=suite_dir)
    if run_res.returncode != 0:
        raise RuntimeError(f"run {spec.name} failed ({run_res.returncode}):\n{run_res.stderr}")


def _collect_gcov_for_suite(
    *,
    gcov_bin: str,
    suite_dir: Path,
    line_hits: dict[str, dict[int, int]],
    branch_hits: dict[str, dict[tuple[int, int], bool]],
) -> None:
    gcda_files = sorted(suite_dir.glob("*.gcda"))
    if not gcda_files:
        return
    res = _run(
        [
            gcov_bin,
            "--json-format",
            "--branch-probabilities",
            "--stdout",
            *[str(p) for p in gcda_files],
        ],
        cwd=suite_dir,
    )
    if res.returncode != 0:
        raise RuntimeError(f"gcov failed in {suite_dir.name}: {res.stderr}")

    for raw_line in res.stdout.splitlines():
        if not raw_line.startswith("{"):
            continue
        payload = json.loads(raw_line)
        for file_entry in payload.get("files", []):
            file_path = Path(file_entry["file"]).resolve()
            try:
                rel = file_path.relative_to(REPO_ROOT).as_posix()
            except ValueError:
                continue
            if rel not in line_hits:
                continue
            for line_entry in file_entry.get("lines", []):
                lineno = int(line_entry["line_number"])
                count = int(line_entry["count"])
                prev = line_hits[rel].get(lineno, 0)
                line_hits[rel][lineno] = max(prev, count)
                for idx, branch in enumerate(line_entry.get("branches", [])):
                    key = (lineno, idx)
                    taken = int(branch.get("count", 0)) > 0
                    branch_hits[rel][key] = branch_hits[rel].get(key, False) or taken


def _gcov_supports_json_format(gcov_bin: str) -> bool:
    """Whether this gcov is real GNU gcov, not Apple/LLVM's incompatible --help surface."""
    res = _run([gcov_bin, "--help"], cwd=REPO_ROOT)
    return "json-format" in res.stdout.lower()


def _resolve_gnu_gcc_and_gcov() -> tuple[str, str]:
    """Find a matched (gcc, gcov) pair that supports GNU gcov's --json-format."""
    for suffix in GCC_CANDIDATE_VERSIONS:
        cc = shutil.which(f"gcc{suffix}")
        gcov_bin = shutil.which(f"gcov{suffix}")
        if cc is not None and gcov_bin is not None and _gcov_supports_json_format(gcov_bin):
            return cc, gcov_bin
    raise RuntimeError(
        "no GNU gcc/gcov pair found on PATH (tried gcc, gcc-11..gcc-16). "
        "On macOS, Apple's own gcc/gcov are clang aliases that don't support "
        "--json-format: run `brew install gcc` for a real GNU toolchain."
    )


def measure_coverage() -> list[FileCoverage]:
    cc, gcov_bin = _resolve_gnu_gcc_and_gcov()
    zig_argv = build._resolve_zig_argv(None)
    extra_isystem_dirs = [
        build._vendored_alsa_include_dir(),
        *build._linux_uapi_include_dirs(zig_argv),
    ]
    isystem_flags = [flag for d in extra_isystem_dirs for flag in ("-isystem", str(d))]

    line_hits: dict[str, dict[int, int]] = {src: {} for src in CORE_SOURCES}
    branch_hits: dict[str, dict[tuple[int, int], bool]] = {src: {} for src in CORE_SOURCES}

    with tempfile.TemporaryDirectory(prefix="s61_cov_") as tmp:
        work_dir = Path(tmp)
        screens_obj = work_dir / "screens.o"
        scr_res = _run(
            [
                cc,
                "-std=c11",
                "-O1",
                "-D_GNU_SOURCE=",
                "-I",
                str(HELPER_DIR),
                "-c",
                str(HELPER_DIR / "screens.c"),
                "-o",
                str(screens_obj),
            ],
            cwd=work_dir,
        )
        if scr_res.returncode != 0:
            raise RuntimeError(f"compile screens.c failed:\n{scr_res.stderr}")

        for spec in build.TIGER_C_TEST_SPECS:
            _compile_and_run_suite(
                spec=spec,
                cc=cc,
                work_dir=work_dir,
                screens_obj=screens_obj,
                extra_isystem_flags=isystem_flags,
            )
            _collect_gcov_for_suite(
                gcov_bin=gcov_bin,
                suite_dir=work_dir / spec.name,
                line_hits=line_hits,
                branch_hits=branch_hits,
            )

    reports: list[FileCoverage] = []
    for src in CORE_SOURCES:
        lines = line_hits[src]
        branches = branch_hits[src]
        reports.append(
            FileCoverage(
                rel_path=src,
                lines_hit=sum(1 for c in lines.values() if c > 0),
                lines_total=len(lines),
                branches_taken=sum(1 for t in branches.values() if t),
                branches_total=len(branches),
            )
        )
    return reports


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Measure TigerStyle C core coverage.")
    parser.add_argument(
        "--min-line",
        type=float,
        default=DEFAULT_MIN_LINE_PCT,
        help=f"Minimum overall line coverage percent (default: {DEFAULT_MIN_LINE_PCT})",
    )
    args = parser.parse_args(argv)

    try:
        reports = measure_coverage()
    except RuntimeError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    print(f"{'Module':<34} {'Lines':>14} {'Line %':>8} {'Branches':>14} {'Branch %':>9}")
    print("-" * 83)
    tot_lh = sum(r.lines_hit for r in reports)
    tot_lt = sum(r.lines_total for r in reports)
    tot_bh = sum(r.branches_taken for r in reports)
    tot_bt = sum(r.branches_total for r in reports)
    for r in reports:
        print(
            f"{r.rel_path:<34} {r.lines_hit:>6}/{r.lines_total:<7} "
            f"{r.line_pct:>7.1f}% {r.branches_taken:>6}/{r.branches_total:<7} "
            f"{r.branch_pct:>8.1f}%"
        )
    if tot_lt == 0:
        print("FAIL  no gcov line data collected", file=sys.stderr)
        return 1
    tot_lp = 100.0 * tot_lh / tot_lt
    tot_bp = (100.0 * tot_bh / tot_bt) if tot_bt > 0 else 0.0
    print("-" * 83)
    print(
        f"{'TOTAL (TigerStyle core)':<34} {tot_lh:>6}/{tot_lt:<7} "
        f"{tot_lp:>7.1f}% {tot_bh:>6}/{tot_bt:<7} {tot_bp:>8.1f}%"
    )
    if tot_lp < args.min_line:
        print(f"FAIL  line coverage {tot_lp:.1f}% < floor {args.min_line:.1f}%", file=sys.stderr)
        return 1
    print(f"OK    line coverage {tot_lp:.1f}% >= floor {args.min_line:.1f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
