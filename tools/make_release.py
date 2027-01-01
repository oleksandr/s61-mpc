#!/usr/bin/env python3
"""Pack the release zips from the last commit, one for each MPC generation,
in Open MPC's format for controller scripts with a helper.

  python tools/make_release.py dist --packager ../mpc-vst-plugins

--packager is a checkout of https://github.com/open-mpc/mpc-vst-plugins.
Its tools/release_devices.py adds the installer, checks the files and writes the zip.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import subprocess
import sys
import tempfile
from typing import Final

ROOT: Final[pathlib.Path] = pathlib.Path(__file__).resolve().parent.parent
FOLDER: Final[str] = "Komplete-Kontrol-S61-MK2"
FILES: Final[tuple[str, ...]] = (
    "kompleteKontrolS61.ini",
    "kompleteKontrolS61.lua",
    "kompleteKontrolS61Controls.ini",
    "kompleteKontrolS61Controls.lua",
    "LICENSE",
    "helper/fonts/OFL-TitilliumWeb.txt",
)
GENERATIONS: Final[tuple[tuple[str, str], ...]] = (
    ("helper/out/libs61launch.so", "helper/out/s61helper"),
    ("helper/out/libs61launch64.so", "helper/out/s61helper64"),
)
GIT_TIMEOUT_SECONDS: Final[int] = 30
PACKAGER_TIMEOUT_SECONDS: Final[int] = 120
VERSION_RE: Final[re.Pattern[bytes]] = re.compile(rb'#define VERSION "([^"]+)"')


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


invariant(len(FILES) > 0, "FILES must be non-empty")
invariant(len(GENERATIONS) > 0, "GENERATIONS must be non-empty")
invariant(GIT_TIMEOUT_SECONDS > 0, "GIT_TIMEOUT_SECONDS must be positive")
invariant(PACKAGER_TIMEOUT_SECONDS > 0, "PACKAGER_TIMEOUT_SECONDS must be positive")


def committed(path: str) -> bytes:
    """Return the committed bytes of a repository-relative path at HEAD."""
    invariant(len(path) > 0, "path must be non-empty")
    invariant(not path.startswith("/"), "path must be repository-relative")
    result = subprocess.run(
        ["git", "show", "HEAD:" + path],
        check=True,
        capture_output=True,
        cwd=ROOT,
        timeout=GIT_TIMEOUT_SECONDS,
    )
    return result.stdout


def extract_version() -> str:
    """Extract the VERSION string from the committed helper/version.h header."""
    header = committed("helper/version.h")
    match = VERSION_RE.search(header)
    if match is None:
        sys.exit("helper/version.h does not define VERSION")
    version = match.group(1).decode("utf-8")
    invariant(len(version) > 0, "VERSION must be non-empty")
    return version


def pack_generation(
    *,
    programs: tuple[str, str],
    version: str,
    packager: pathlib.Path,
    out_dir: pathlib.Path,
) -> None:
    """Validate and package one MPC architecture generation into out_dir."""
    invariant(len(programs) == 2, "each generation must have launcher and helper")
    invariant(len(version) > 0, "version must be non-empty")
    marker = f"{version}\0".encode()
    if marker not in committed(programs[1]):
        sys.exit(f"{programs[1]} is not version {version}: build it again")
    with tempfile.TemporaryDirectory() as tmp:
        folder = pathlib.Path(tmp) / FOLDER
        folder.mkdir()
        for path in FILES + programs:
            (folder / pathlib.Path(path).name).write_bytes(committed(path))
        subprocess.run(
            [
                sys.executable,
                str(packager / "tools" / "release_devices.py"),
                "--dir",
                str(folder),
                "--id",
                "komplete-kontrol-s61-mk2",
                "--name",
                "Komplete Kontrol S61 MK2",
                "--version",
                version,
                "--repo",
                "anthonytheinventor/s61-mpc",
                "--license",
                "MIT",
                "--about",
                (
                    "Use a Native Instruments Komplete Kontrol S61 MK2 or S49 MK2 "
                    "as a full controller, with both of its screens."
                ),
                "--requires",
                ("A Native Instruments Komplete Kontrol S61 MK2 or S49 MK2, connected by USB."),
                "-o",
                str(out_dir),
            ],
            check=True,
            timeout=PACKAGER_TIMEOUT_SECONDS,
        )


def parse_args() -> argparse.Namespace:
    """Parse CLI arguments."""
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--packager", required=True, type=pathlib.Path)
    return parser.parse_args()


def main() -> None:
    """Entry point for building all generation release zips."""
    args = parse_args()
    version = extract_version()
    for programs in GENERATIONS:
        pack_generation(
            programs=programs,
            version=version,
            packager=args.packager,
            out_dir=args.out,
        )


if __name__ == "__main__":
    main()
