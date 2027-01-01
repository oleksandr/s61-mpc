#!/usr/bin/env python3
"""Unit tests for install.sh and uninstall.sh covering positive and negative space."""

from __future__ import annotations

from pathlib import Path
import subprocess
import tempfile
import unittest

REPO_ROOT = Path(__file__).resolve().parent.parent
INSTALL_SH = REPO_ROOT / "install.sh"
UNINSTALL_SH = REPO_ROOT / "uninstall.sh"
TIMEOUT_S = 15


class TestInstallAndUninstallScripts(unittest.TestCase):
    """End-to-end tests of install.sh and uninstall.sh against a temporary Devices directory."""

    def test_install_arm64_preserves_options_and_samples(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            devices_dir = Path(tmp) / "Devices"
            target_dir = devices_dir / "Komplete-Kontrol-S61-MK2"
            target_dir.mkdir(parents=True)
            (target_dir / "options.txt").write_text("S61 options 1: 1 2 .\n", encoding="utf-8")
            (target_dir / "samples.txt").write_text("/media/Samples\n", encoding="utf-8")
            (target_dir / "stale_file.txt").write_text("obsolete", encoding="utf-8")

            res = subprocess.run(
                [
                    "sh",
                    str(INSTALL_SH),
                    "--devices-dir",
                    str(devices_dir),
                    "--arch",
                    "arm64",
                ],
                capture_output=True,
                text=True,
                timeout=TIMEOUT_S,
                check=False,
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertTrue((target_dir / "kompleteKontrolS61.ini").is_file())
            self.assertTrue((target_dir / "kompleteKontrolS61.lua").is_file())
            self.assertTrue((target_dir / "kompleteKontrolS61Controls.ini").is_file())
            self.assertTrue((target_dir / "kompleteKontrolS61Controls.lua").is_file())
            self.assertTrue((target_dir / "libs61launch64.so").is_file())
            self.assertTrue((target_dir / "s61helper64").is_file())
            self.assertTrue((target_dir / "uninstall.sh").is_file())
            self.assertFalse((target_dir / "stale_file.txt").exists())
            self.assertEqual(
                (target_dir / "options.txt").read_text(encoding="utf-8"),
                "S61 options 1: 1 2 .\n",
            )
            self.assertEqual(
                (target_dir / "samples.txt").read_text(encoding="utf-8"),
                "/media/Samples\n",
            )

    def test_install_arm32_and_uninstall_keep_options_then_full(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            devices_dir = Path(tmp) / "Devices"
            target_dir = devices_dir / "Komplete-Kontrol-S61-MK2"
            res = subprocess.run(
                [
                    "sh",
                    str(INSTALL_SH),
                    "--devices-dir",
                    str(devices_dir),
                    "--arch",
                    "arm32",
                ],
                capture_output=True,
                text=True,
                timeout=TIMEOUT_S,
                check=False,
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertTrue((target_dir / "libs61launch.so").is_file())
            self.assertTrue((target_dir / "s61helper").is_file())
            (target_dir / "options.txt").write_text("saved", encoding="utf-8")

            res_keep = subprocess.run(
                [
                    "sh",
                    str(UNINSTALL_SH),
                    "--devices-dir",
                    str(devices_dir),
                    "--keep-options",
                ],
                capture_output=True,
                text=True,
                timeout=TIMEOUT_S,
                check=False,
            )
            self.assertEqual(res_keep.returncode, 0, res_keep.stderr)
            self.assertTrue((target_dir / "options.txt").is_file())
            self.assertFalse((target_dir / "s61helper").exists())

            res_full = subprocess.run(
                ["sh", str(UNINSTALL_SH), "--devices-dir", str(devices_dir)],
                capture_output=True,
                text=True,
                timeout=TIMEOUT_S,
                check=False,
            )
            self.assertEqual(res_full.returncode, 0, res_full.stderr)
            self.assertFalse(target_dir.exists())

    def test_invalid_arch_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = subprocess.run(
                [
                    "sh",
                    str(INSTALL_SH),
                    "--devices-dir",
                    tmp,
                    "--arch",
                    "mips",
                ],
                capture_output=True,
                text=True,
                timeout=TIMEOUT_S,
                check=False,
            )
            self.assertEqual(res.returncode, 2)
            self.assertIn("unsupported --arch", res.stderr)


if __name__ == "__main__":
    unittest.main()
