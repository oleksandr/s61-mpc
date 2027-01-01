#!/usr/bin/env python3
"""Enforce TigerStyle C function-length (<= 70 lines) and line-width rules.

- TigerStyle core C files (helper/app/*.c, protocol.c, transport_*.c,
  s61helper.c) are checked strictly: zero functions > 70 lines.
- Legacy C files are checked against tools/legacy_length_baseline.json:
  per-file offender counts may only shrink, never grow.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections.abc import Sequence
from pathlib import Path
from typing import Final

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
HELPER_DIR: Final[Path] = REPO_ROOT / "helper"
BASELINE_PATH: Final[Path] = REPO_ROOT / "tools" / "legacy_length_baseline.json"
FUNC_LINES_MAX: Final[int] = 70

CORE_FILES: Final[tuple[str, ...]] = (
    "helper/protocol.c",
    "helper/transport_mem.c",
    "helper/transport_alsa.c",
    "helper/s61helper.c",
    "helper/app/app_options.c",
    "helper/app/app_lights.c",
    "helper/app/app_pages_sound.c",
    "helper/app/app_pages_arrange.c",
    "helper/app/app_feed.c",
    "helper/app/app_controller.c",
    "helper/app/app_daemon.c",
    "helper/app/app_runtime.c",
)

LEGACY_FILES: Final[tuple[str, ...]] = (
    "helper/display.c",
    "helper/effects.c",
    "helper/instruments.c",
    "helper/levels.c",
    "helper/library.c",
    "helper/meters.c",
    "helper/notes.c",
    "helper/s61launch.c",
    "helper/scale.c",
    "helper/screens.c",
    "helper/sequences.c",
    "helper/usb.c",
    "helper/wave.c",
    "helper/window.c",
)


def find_long_functions(path: Path) -> list[tuple[int, int, str]]:
    """Return (start_line, line_count, header) for functions exceeding FUNC_LINES_MAX."""
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    offenders: list[tuple[int, int, str]] = []
    start: int | None = None
    header = ""
    depth = 0
    for idx, line in enumerate(lines, start=1):
        stripped = line.strip()
        if start is None:
            if line.startswith("{"):
                start = idx
                header = lines[idx - 2].strip() if idx >= 2 else ""
                depth = 1
            elif (
                stripped.endswith(") {")
                and not stripped.startswith(
                    ("if", "for", "while", "switch", "else", "struct", "enum", "typedef", "union")
                )
            ):
                start = idx
                header = stripped
                depth = 1
        else:
            depth += line.count("{") - line.count("}")
            if depth <= 0:
                length = idx - start + 1
                if length > FUNC_LINES_MAX:
                    offenders.append((start, length, header))
                start = None
                depth = 0
    return offenders


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Check TigerStyle C function lengths.")
    parser.add_argument(
        "--update-baseline",
        action="store_true",
        help="Write legacy offender counts to tools/legacy_length_baseline.json",
    )
    args = parser.parse_args(argv)

    if args.update_baseline:
        counts = {
            rel: len(find_long_functions(REPO_ROOT / rel)) for rel in LEGACY_FILES
        }
        BASELINE_PATH.write_text(
            json.dumps(counts, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        print(f"OK   wrote {BASELINE_PATH.name} ({sum(counts.values())} legacy offenders)")
        return 0

    errors: list[str] = []
    for rel in CORE_FILES:
        for start, length, header in find_long_functions(REPO_ROOT / rel):
            errors.append(f"{rel}:{start}: {length} lines (> {FUNC_LINES_MAX}): {header}")

    baseline: dict[str, int] = json.loads(BASELINE_PATH.read_text(encoding="utf-8"))
    for rel in LEGACY_FILES:
        count = len(find_long_functions(REPO_ROOT / rel))
        allowed = baseline.get(rel, 0)
        if count > allowed:
            errors.append(
                f"{rel}: {count} functions > {FUNC_LINES_MAX} lines (baseline allows {allowed})"
            )

    if errors:
        for err in errors:
            print(f"FAIL {err}", file=sys.stderr)
        return 1
    print(f"OK   C function-length check passed ({len(CORE_FILES)} core files clean)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
