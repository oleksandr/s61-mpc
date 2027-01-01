#!/usr/bin/env python3
"""Unit tests for tools/mpc_deploy.py (positive and negative space, no real SSH required)."""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import mpc_deploy as md  # noqa: E402

REPO_ROOT = TOOLS_DIR.parent


def _create_fake_repo(
    root: Path,
    *,
    include_arm32: bool = True,
    include_arm64: bool = True,
) -> None:
    """Populate a minimal synthetic s61-mpc repository tree for isolated staging tests."""
    (root / "helper" / "fonts").mkdir(parents=True)
    (root / "helper" / "out").mkdir(parents=True)
    (root / "helper" / "version.h").write_text(
        '#pragma once\n#define VERSION "0.9.2"\n', encoding="utf-8"
    )
    for rel_path in md.COMMON_DEPLOY_FILES:
        file_path = root / rel_path
        file_path.parent.mkdir(parents=True, exist_ok=True)
        file_path.write_text(f"content of {rel_path}\n", encoding="utf-8")
    if include_arm32:
        for rel_path in md.ARCH_BINARY_FILES["arm32"]:
            (root / rel_path).write_bytes(b"\x7fELF32-stub")
    if include_arm64:
        for rel_path in md.ARCH_BINARY_FILES["arm64"]:
            (root / rel_path).write_bytes(b"\x7fELF64-stub")


class ArchMappingTests(unittest.TestCase):
    """Test uname -m to canonical MPC architecture mapping."""

    def test_valid_arm32_variants(self) -> None:
        for machine in ("armv7l", "armv7", "armv7hl", "armhf", "arm32", "  ARMV7L\n"):
            self.assertEqual(md.map_uname_to_arch(machine), "arm32")

    def test_valid_arm64_variants(self) -> None:
        for machine in ("aarch64", "arm64", " AARCH64\n"):
            self.assertEqual(md.map_uname_to_arch(machine), "arm64")

    def test_unsupported_arch_rejected(self) -> None:
        for machine in ("x86_64", "riscv64", "i686", ""):
            with self.assertRaises(md.ArchDetectionError):
                md.map_uname_to_arch(machine)


class StagingAndPreservationTests(unittest.TestCase):
    """Test 32-bit vs 64-bit staging selection and strict user-file preservation."""

    def test_arm32_selection_and_staging(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp_path = Path(tmp_str)
            repo = tmp_path / "repo"
            staging = tmp_path / "staging"
            staging.mkdir()
            _create_fake_repo(repo)

            plan = md.build_deploy_plan(
                repo_root=repo,
                uname_machine="armv7l",
                remote_dir="/media/az01-internal-sd/MPC Documents/Devices/Komplete-Kontrol-S61-MK2",
                dry_run=True,
            )
            self.assertEqual(plan.arch, "arm32")
            self.assertEqual(plan.version, "0.9.2")
            self.assertIn("libs61launch.so", plan.staged_filenames)
            self.assertIn("s61helper", plan.staged_filenames)
            self.assertNotIn("libs61launch64.so", plan.staged_filenames)
            self.assertNotIn("s61helper64", plan.staged_filenames)
            self.assertEqual(plan.stale_filenames, ("libs61launch64.so", "s61helper64"))
            self.assertEqual(plan.preserved_filenames, ("options.txt", "samples.txt"))

            staged = md.stage_deploy_files(source_files=plan.source_files, staging_dir=staging)
            staged_names = {p.name for p in staged}
            self.assertEqual(len(staged), 8)
            self.assertIn("OFL-TitilliumWeb.txt", staged_names)
            self.assertTrue(md.PRESERVED_FILENAMES.isdisjoint(staged_names))

    def test_arm64_selection_matches_real_repo(self) -> None:
        plan = md.build_deploy_plan(
            repo_root=REPO_ROOT,
            uname_machine="aarch64",
            remote_dir="/nvme/MPC Documents/Devices/Komplete-Kontrol-S61-MK2",
            dry_run=True,
        )
        self.assertEqual(plan.arch, "arm64")
        self.assertEqual(len(plan.staged_filenames), 8)
        self.assertIn("libs61launch64.so", plan.staged_filenames)
        self.assertIn("s61helper64", plan.staged_filenames)
        self.assertNotIn("libs61launch.so", plan.staged_filenames)
        self.assertNotIn("s61helper", plan.staged_filenames)
        self.assertEqual(plan.stale_filenames, ("libs61launch.so", "s61helper"))

    def test_missing_arch_binaries_raises_staging_error(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            repo = Path(tmp_str) / "repo"
            _create_fake_repo(repo, include_arm32=True, include_arm64=False)
            with self.assertRaises(md.StagingError):
                md.select_deploy_files(repo_root=repo, arch="arm64")

    def test_preservation_rules_positive_and_negative_space(self) -> None:
        self.assertTrue(md.is_preserved_filename("options.txt"))
        self.assertTrue(md.is_preserved_filename("/some/dir/samples.txt"))
        self.assertFalse(md.is_preserved_filename("kompleteKontrolS61.lua"))

        with tempfile.TemporaryDirectory() as tmp_str:
            tmp_path = Path(tmp_str)
            staging = tmp_path / "staging"
            staging.mkdir()
            options_file = tmp_path / "options.txt"
            options_file.write_text("user=1\n", encoding="utf-8")
            samples_file = tmp_path / "samples.txt"
            samples_file.write_text("/samples\n", encoding="utf-8")

            with self.assertRaises(md.InvariantError):
                md.stage_deploy_files(source_files=(options_file,), staging_dir=staging)
            with self.assertRaises(md.InvariantError):
                md.stage_deploy_files(source_files=(samples_file,), staging_dir=staging)
            with self.assertRaises(md.InvariantError):
                md.build_remote_prepare_script(
                    remote_dir="/nvme/MPC Documents/Devices/Komplete-Kontrol-S61-MK2",
                    stale_filenames=("options.txt",),
                )
            with self.assertRaises(md.InvariantError):
                md.copy_files_via_scp(
                    target=md.SshTarget(host="192.168.1.50"),
                    local_files=(samples_file,),
                    remote_dir="/nvme/MPC Documents/Devices/Komplete-Kontrol-S61-MK2",
                    timeout_s=10.0,
                    runner=lambda cmd, timeout_s: subprocess.CompletedProcess(cmd, 0, "", ""),
                )


class AbiProbeParserTests(unittest.TestCase):
    """Test parsing of MPC Lua ABI probe output (exported vs hidden/missing symbols)."""

    def test_all_required_symbols_exported_supported(self) -> None:
        raw_output = "\n".join(
            [
                "MPC_PID=1234",
                "MPC_EXE=/usr/bin/MPC",
                "@@LDD_BEGIN",
                "    liblua5.4.so => /usr/lib/liblua5.4.so (0x0000ffff80000000)",
                "    libc.so.6 => /lib/libc.so.6 (0x0000ffff7f000000)",
                "@@LDD_END",
                "@@DYNSYM_BEGIN",
                "Symbol table '.dynsym' contains 3 entries:",
                "   Num:    Value          Size Type    Bind   Vis      Ndx Name",
                "    10: 0000000000012340    64 FUNC    GLOBAL DEFAULT   12 lua_pushstring",
                "    11: 0000000000012400    80 FUNC    GLOBAL DEFAULT   12 lua_tolstring@@LUA_5.4",
                "    12: 0000000000012500    48 FUNC    WEAK   DEFAULT   12 luaL_setfuncs",
                "@@DYNSYM_END",
            ]
        )
        result = md.parse_abi_probe_output(raw_output)
        self.assertTrue(result.supported)
        self.assertEqual(result.mpc_pid, "1234")
        self.assertEqual(result.mpc_exe_path, "/usr/bin/MPC")
        self.assertEqual(result.lua_libraries, ("/usr/lib/liblua5.4.so",))
        self.assertEqual(result.symbols_exported, md.ABI_REQUIRED_SYMBOLS)
        self.assertEqual(result.symbols_missing, ())
        self.assertTrue(result.verdict.startswith("SUPPORTED:"))

    def test_hidden_or_undefined_symbols_not_supported(self) -> None:
        raw_output = "\n".join(
            [
                "MPC_PID=4321",
                "MPC_EXE=/usr/bin/MPC",
                "@@LDD_BEGIN",
                "    libc.so.6 => /lib/libc.so.6 (0x0000ffff7f000000)",
                "@@LDD_END",
                "@@DYNSYM_BEGIN",
                "   Num:    Value          Size Type    Bind   Vis      Ndx Name",
                "    10: 0000000000012340    64 FUNC    LOCAL  HIDDEN    12 lua_pushstring",
                "    11: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND lua_tolstring",
                "    12: 0000000000012500    48 FUNC    GLOBAL HIDDEN    12 luaL_setfuncs",
                "@@DYNSYM_END",
            ]
        )
        result = md.parse_abi_probe_output(raw_output)
        self.assertFalse(result.supported)
        self.assertEqual(result.lua_libraries, ())
        self.assertEqual(result.symbols_exported, ())
        self.assertEqual(result.symbols_missing, md.ABI_REQUIRED_SYMBOLS)
        self.assertTrue(result.verdict.startswith("NOT SUPPORTED:"))

    def test_partial_exported_symbols_not_supported(self) -> None:
        raw_output = "\n".join(
            [
                "MPC_PID=555",
                "MPC_EXE=/usr/bin/MPC",
                "@@LDD_BEGIN",
                "@@LDD_END",
                "@@DYNSYM_BEGIN",
                "    10: 0000000000012340    64 FUNC    GLOBAL DEFAULT   12 lua_pushstring",
                "@@DYNSYM_END",
            ]
        )
        result = md.parse_abi_probe_output(raw_output)
        self.assertFalse(result.supported)
        self.assertEqual(result.symbols_exported, ("lua_pushstring",))
        self.assertEqual(result.symbols_missing, ("lua_tolstring", "luaL_setfuncs"))
        self.assertIn("lua_tolstring", result.verdict)

    def test_mpc_not_running_returns_unknown(self) -> None:
        result = md.parse_abi_probe_output("MPC_PID=\n")
        self.assertFalse(result.supported)
        self.assertTrue(result.verdict.startswith("UNKNOWN:"))


class DryRunAndDeploymentFlowTests(unittest.TestCase):
    """Test dry-run isolation and full deployment command sequence without real SSH."""

    def test_offline_dry_run_invokes_zero_remote_commands(self) -> None:
        recorded: list[list[str]] = []

        def fake_runner(cmd: list[str], timeout_s: float) -> subprocess.CompletedProcess[str]:
            recorded.append(cmd)
            return subprocess.CompletedProcess(cmd, 0, "", "")

        with tempfile.TemporaryDirectory() as tmp_str:
            repo = Path(tmp_str) / "repo"
            _create_fake_repo(repo)
            plan = md.deploy_to_mpc(
                target=md.SshTarget(host="mpc.local"),
                repo_root=repo,
                arch_override="arm64",
                dry_run=True,
                runner=fake_runner,
            )
        self.assertTrue(plan.dry_run)
        self.assertEqual(plan.arch, "arm64")
        self.assertEqual(recorded, [])

    def test_dry_run_with_remote_probe_only_runs_readonly_commands(self) -> None:
        recorded: list[list[str]] = []

        def fake_runner(cmd: list[str], timeout_s: float) -> subprocess.CompletedProcess[str]:
            recorded.append(cmd)
            if "uname -m" in cmd[-1]:
                return subprocess.CompletedProcess(cmd, 0, "armv7l\n", "")
            return subprocess.CompletedProcess(
                cmd,
                0,
                "/media/az01-internal-sd/MPC Documents/Devices/Komplete-Kontrol-S61-MK2\n",
                "",
            )

        with tempfile.TemporaryDirectory() as tmp_str:
            repo = Path(tmp_str) / "repo"
            _create_fake_repo(repo)
            plan = md.deploy_to_mpc(
                target=md.SshTarget(host="192.168.1.50"),
                repo_root=repo,
                dry_run=True,
                runner=fake_runner,
            )
        self.assertEqual(plan.arch, "arm32")
        self.assertEqual(len(recorded), 2)
        self.assertTrue(all(cmd[0] == "ssh" for cmd in recorded))
        self.assertFalse(any(cmd[0] == "scp" for cmd in recorded))

    def test_real_deploy_sequence_preserves_user_files(self) -> None:
        recorded: list[list[str]] = []

        def fake_runner(cmd: list[str], timeout_s: float) -> subprocess.CompletedProcess[str]:
            recorded.append(cmd)
            return subprocess.CompletedProcess(cmd, 0, "", "")

        with tempfile.TemporaryDirectory() as tmp_str:
            repo = Path(tmp_str) / "repo"
            _create_fake_repo(repo)
            plan = md.deploy_to_mpc(
                target=md.SshTarget(host="192.168.1.50"),
                repo_root=repo,
                remote_dir_override="/nvme/MPC Documents/Devices/Komplete-Kontrol-S61-MK2",
                arch_override="arm64",
                dry_run=False,
                runner=fake_runner,
            )
        self.assertEqual(plan.arch, "arm64")
        self.assertEqual(len(recorded), 3)
        prepare_cmd, scp_cmd, finalize_cmd = recorded
        self.assertEqual(prepare_cmd[0], "ssh")
        self.assertNotIn("options.txt", prepare_cmd[-1])
        self.assertNotIn("samples.txt", prepare_cmd[-1])
        self.assertEqual(scp_cmd[0], "scp")
        self.assertFalse(any(arg.endswith("options.txt") for arg in scp_cmd))
        self.assertFalse(any(arg.endswith("samples.txt") for arg in scp_cmd))
        self.assertEqual(finalize_cmd[0], "ssh")
        self.assertIn("chmod 755", finalize_cmd[-1])
        self.assertIn("s61helper64", finalize_cmd[-1])

    def test_restart_dry_run_skips_ssh(self) -> None:
        recorded: list[list[str]] = []

        def fake_runner(cmd: list[str], timeout_s: float) -> subprocess.CompletedProcess[str]:
            recorded.append(cmd)
            return subprocess.CompletedProcess(cmd, 0, "", "")

        md.restart_mpc_service(
            target=md.SshTarget(host="mpc.local"),
            dry_run=True,
            runner=fake_runner,
        )
        self.assertEqual(recorded, [])
        md.restart_mpc_service(
            target=md.SshTarget(host="mpc.local"),
            dry_run=False,
            runner=fake_runner,
        )
        self.assertEqual(len(recorded), 1)
        self.assertIn("systemctl restart acvs", recorded[0][-1])


class SubnetExpansionTests(unittest.TestCase):
    """Test bounded IPv4 subnet expansion for --discover --subnet."""

    def test_small_subnet_and_single_host(self) -> None:
        self.assertEqual(md.expand_subnet_hosts("192.168.1.0/30"), ("192.168.1.1", "192.168.1.2"))
        self.assertEqual(md.expand_subnet_hosts("192.168.1.50/32"), ("192.168.1.50",))

    def test_oversized_or_invalid_subnet_rejected(self) -> None:
        with self.assertRaises(md.DiscoveryError):
            md.expand_subnet_hosts("10.0.0.0/16")
        with self.assertRaises(md.DiscoveryError):
            md.expand_subnet_hosts("not-a-cidr")
        with self.assertRaises(md.DiscoveryError):
            md.expand_subnet_hosts("fe80::/64")


if __name__ == "__main__":
    unittest.main()
