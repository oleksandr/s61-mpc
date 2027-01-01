#!/usr/bin/env python3
"""Unit tests for tools/build.py covering positive and negative space."""

from __future__ import annotations

import contextlib
import io
import sys
import tempfile
import unittest
from collections.abc import Sequence
from pathlib import Path
from unittest import mock

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import build  # noqa: E402
import bundle_lua  # noqa: E402


class TestVersionParsing(unittest.TestCase):
    """Tests for helper/version.h and kompleteKontrolS61Controls.lua version checks."""

    def test_repo_versions_match(self) -> None:
        version_text = build.verify_version_sync(build.REPO_ROOT)
        self.assertRegex(version_text, r"^[0-9]+\.[0-9]+\.[0-9]+$")

    def test_parse_version_header_valid(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            header = Path(tmp) / "version.h"
            header.write_text('#pragma once\n#define VERSION "1.2.3"\n', encoding="utf-8")
            self.assertEqual(build.parse_version_header(header), "1.2.3")

    def test_parse_version_header_missing_macro_raises(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            header = Path(tmp) / "version.h"
            header.write_text("#pragma once\n// no version here\n", encoding="utf-8")
            with self.assertRaises(build.BuildError):
                build.parse_version_header(header)

    def test_parse_version_header_missing_file_raises(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, self.assertRaises(build.BuildError):
            build.parse_version_header(Path(tmp) / "nonexistent.h")

    def test_parse_lua_version_valid(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            lua = Path(tmp) / "script.lua"
            lua.write_text(
                'local x = 1\nlocal BUNDLE_VERSION = "1.2.3"\n-- comment\n',
                encoding="utf-8",
            )
            self.assertEqual(build.parse_lua_version(lua), "1.2.3")

    def test_parse_lua_version_missing_raises(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            lua = Path(tmp) / "script.lua"
            lua.write_text("local x = 1\n", encoding="utf-8")
            with self.assertRaises(build.BuildError):
                build.parse_lua_version(lua)

    def test_verify_version_sync_mismatch_raises(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "helper").mkdir()
            (root / "helper" / "version.h").write_text(
                '#define VERSION "0.9.2"\n',
                encoding="utf-8",
            )
            (root / "kompleteKontrolS61Controls.lua").write_text(
                'local BUNDLE_VERSION = "0.9.3"\n',
                encoding="utf-8",
            )
            with self.assertRaises(build.BuildError):
                build.verify_version_sync(root)


class TestElfParsingAndVerification(unittest.TestCase):
    """Tests for GLIBC version ordering, readelf parsing, and ELF constraints."""

    def test_parse_glibc_version_tuple_ordering(self) -> None:
        self.assertLess(
            build.parse_glibc_version_tuple("2.2.5"),
            build.parse_glibc_version_tuple("2.4"),
        )
        self.assertLess(
            build.parse_glibc_version_tuple("2.4"),
            build.parse_glibc_version_tuple("2.17"),
        )
        self.assertLess(
            build.parse_glibc_version_tuple("2.17"),
            build.parse_glibc_version_tuple("2.31"),
        )
        self.assertLess(
            build.parse_glibc_version_tuple("2.31"),
            build.parse_glibc_version_tuple("2.34"),
        )

    def test_parse_glibc_version_tuple_invalid_raises(self) -> None:
        for bad in ("", "   ", "2", "2.abc", "GLIBC_2.31", "2..31"):
            with self.assertRaises(ValueError):
                build.parse_glibc_version_tuple(bad)

    def test_extract_and_max_glibc_versions(self) -> None:
        sample = (
            "00000000 DF *UND* 00000000 (GLIBC_2.4) memcpy\n"
            "00000000 DF *UND* 00000000 (GLIBC_2.31) clock_gettime\n"
            "00000000 DF *UND* 00000000 (GLIBC_2.17) strlen\n"
            "00000000 DF *UND* 00000000 (GLIBC_2.4) free\n"
        )
        versions = build.extract_glibc_versions(sample)
        self.assertEqual(versions, ["2.4", "2.17", "2.31"])
        self.assertEqual(build.max_glibc_version(versions), "2.31")
        self.assertIsNone(build.max_glibc_version([]))

    def test_parse_readelf_header_and_needed(self) -> None:
        header_out = (
            "ELF Header:\n"
            "  Class:                             ELF64\n"
            "  Machine:                           AArch64\n"
        )
        self.assertEqual(build.parse_readelf_header(header_out), ("ELF64", "AArch64"))
        self.assertEqual(build.parse_readelf_header(""), (None, None))

        dynamic_out = (
            " 0x00000001 (NEEDED) Shared library: [libasound.so.2]\n"
            " 0x00000001 (NEEDED) Shared library: [libc.so.6]\n"
        )
        self.assertEqual(
            build.parse_readelf_needed(dynamic_out),
            ["libasound.so.2", "libc.so.6"],
        )

    def test_verify_elf_report_positive_and_negative(self) -> None:
        good = build.ElfReport(
            binary_path=Path("s61helper"),
            size_bytes=4096,
            elf_class="ELF32",
            elf_machine="ARM",
            needed_libs=("libm.so.6", "libc.so.6"),
            glibc_versions=("2.4", "2.28", "2.31"),
            glibc_version_max="2.31",
            tool_available=True,
        )
        self.assertEqual(
            build.verify_elf_report(
                report=good,
                expected_class="ELF32",
                expected_machine="ARM",
                required_needed=("libc.so.6", "libm.so.6"),
                forbidden_needed=(),
                glibc_version_max_allowed=(2, 31),
            ),
            [],
        )

        bad = build.ElfReport(
            binary_path=Path("libs61launch.so"),
            size_bytes=2048,
            elf_class="ELF64",
            elf_machine="Advanced Micro Devices X86-64",
            needed_libs=("libasound.so.2",),
            glibc_versions=("2.34",),
            glibc_version_max="2.34",
            tool_available=True,
            heap_symbols=("malloc",),
        )
        errors = build.verify_elf_report(
            report=bad,
            expected_class="ELF32",
            expected_machine="ARM",
            required_needed=("libc.so.6",),
            forbidden_needed=("libasound.so.2",),
            glibc_version_max_allowed=(2, 31),
        )
        self.assertEqual(len(errors), 6)


class TestHelperSourcesAndExportsMap(unittest.TestCase):
    """Tests for HELPER_SOURCES completeness and exports.map binary hygiene."""

    def test_helper_sources_include_native_engine_and_exist(self) -> None:
        expected_engine = (
            "protocol.c",
            "transport_alsa.c",
            "app/app_options.c",
            "app/app_lights.c",
            "app/app_controller.c",
            "app/app_pages_sound.c",
            "app/app_pages_arrange.c",
            "app/app_daemon.c",
        )
        for rel_path in expected_engine:
            self.assertIn(rel_path, build.HELPER_SOURCES)
        for rel_path in build.HELPER_SOURCES:
            self.assertTrue((build.HELPER_DIR / rel_path).is_file(), f"missing {rel_path}")

    def test_exports_map_hides_all_symbols(self) -> None:
        content = build.EXPORTS_MAP_PATH.read_text(encoding="utf-8")
        self.assertIn("{ local: *; };", content)


class TestBuildHelperBinary(unittest.TestCase):
    """Tests for build._build_helper_binary() compilation and linking behavior."""

    def test_screens_compiled_separately_at_o3_and_linked_once(self) -> None:
        recorded_argvs: list[list[str]] = []

        def fake_run_command(
            argv: Sequence[str],
            *,
            timeout_seconds: int,
            verbose: bool,
            cwd: Path | None = None,
        ) -> build.CommandResult:
            del timeout_seconds, verbose, cwd
            recorded_argvs.append(list(argv))
            return build.CommandResult(returncode=0, output="")

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            helper_dir = root / "helper"
            out_dir = root / "out"
            alsa_include_root = root / "alsa_include"
            obj_temp_dir = root / "obj_temp"
            spec = build.TARGET_SPECS["arm32"]

            with mock.patch.object(build, "_run_command", side_effect=fake_run_command):
                build._build_helper_binary(
                    spec=spec,
                    compiler_cmd=["zig", "cc"],
                    common_cflags=["-std=c11", "-O2"],
                    helper_dir=helper_dir,
                    out_dir=out_dir,
                    alsa_include_root=alsa_include_root,
                    obj_temp_dir=obj_temp_dir,
                    verbose=False,
                )

            self.assertEqual(len(recorded_argvs), 2)
            screens_cmd, link_cmd = recorded_argvs
            expected_screens_c = str(helper_dir / "screens.c")
            expected_screens_obj = str(obj_temp_dir / f"screens_{spec.name}.o")
            expected_out = str(out_dir / spec.helper_name)

            self.assertIn("-O3", screens_cmd)
            self.assertGreater(screens_cmd.index("-O3"), screens_cmd.index("-O2"))
            self.assertIn("-c", screens_cmd)
            self.assertIn(expected_screens_c, screens_cmd)
            self.assertEqual(screens_cmd[-2:], ["-o", expected_screens_obj])

            self.assertIn(expected_screens_obj, link_cmd)
            self.assertIn(expected_out, link_cmd)
            self.assertNotIn(expected_screens_c, link_cmd)
            self.assertFalse(any(arg.endswith("screens.c") for arg in link_cmd))
            for rel_src in build.HELPER_SOURCES:
                if rel_src != "screens.c":
                    self.assertIn(str(helper_dir / rel_src), link_cmd)

    def test_screens_compile_failure_raises_before_link(self) -> None:
        recorded_argvs: list[list[str]] = []

        def fake_run_command(
            argv: Sequence[str],
            *,
            timeout_seconds: int,
            verbose: bool,
            cwd: Path | None = None,
        ) -> build.CommandResult:
            del timeout_seconds, verbose, cwd
            recorded_argvs.append(list(argv))
            return build.CommandResult(returncode=1, output="screens.c error")

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            spec = build.TARGET_SPECS["arm32"]
            with (
                mock.patch.object(build, "_run_command", side_effect=fake_run_command),
                self.assertRaises(build.BuildError),
            ):
                build._build_helper_binary(
                    spec=spec,
                    compiler_cmd=["zig", "cc"],
                    common_cflags=["-std=c11", "-O2"],
                    helper_dir=root / "helper",
                    out_dir=root / "out",
                    alsa_include_root=root / "alsa_include",
                    obj_temp_dir=root / "obj_temp",
                    verbose=False,
                )
            self.assertEqual(len(recorded_argvs), 1)


class TestCliValidation(unittest.TestCase):
    """Tests for CLI flag parsing and target resolution."""

    def test_cli_defaults(self) -> None:
        cfg = build.parse_cli_args([])
        self.assertEqual(cfg.target, "all")
        self.assertEqual(cfg.toolchain, "zig")
        self.assertEqual(cfg.out_dir, build.DEFAULT_OUT_DIR)
        self.assertFalse(cfg.run_tests)
        self.assertFalse(cfg.tiger_tests_only)
        self.assertFalse(cfg.verify_only)
        self.assertFalse(cfg.verbose)

    def test_cli_custom_flags(self) -> None:
        cfg = build.parse_cli_args(
            [
                "--target",
                "arm32",
                "--toolchain",
                "gcc",
                "--out-dir",
                "/tmp/custom-out",
                "--verify-only",
                "--test",
                "--tiger-tests-only",
                "--verbose",
            ]
        )
        self.assertEqual(cfg.target, "arm32")
        self.assertEqual(cfg.toolchain, "gcc")
        self.assertEqual(cfg.out_dir, Path("/tmp/custom-out"))
        self.assertTrue(cfg.verify_only)
        self.assertTrue(cfg.run_tests)
        self.assertTrue(cfg.tiger_tests_only)
        self.assertTrue(cfg.verbose)

    def test_cli_rejects_invalid_target_and_toolchain(self) -> None:
        err_target = io.StringIO()
        with contextlib.redirect_stderr(err_target), self.assertRaises(SystemExit) as ctx_target:
            build.parse_cli_args(["--target", "mips"])
        self.assertEqual(ctx_target.exception.code, 2)
        self.assertIn("invalid choice: 'mips'", err_target.getvalue())

        err_tool = io.StringIO()
        with contextlib.redirect_stderr(err_tool), self.assertRaises(SystemExit) as ctx_tool:
            build.parse_cli_args(["--toolchain", "clang"])
        self.assertEqual(ctx_tool.exception.code, 2)
        self.assertIn("invalid choice: 'clang'", err_tool.getvalue())

    def test_resolve_targets_positive_and_negative(self) -> None:
        self.assertEqual(build.resolve_targets("all"), ("arm32", "arm64"))
        self.assertEqual(build.resolve_targets("arm32"), ("arm32",))
        self.assertEqual(build.resolve_targets("arm64"), ("arm64",))
        self.assertEqual(build.resolve_targets("native"), ("native",))
        with self.assertRaises(build.InvariantError):
            build.resolve_targets("riscv64")

    def test_tiger_tests_only_flag_and_strict_flags(self) -> None:
        cfg = build.parse_cli_args(["--tiger-tests-only"])
        self.assertTrue(cfg.tiger_tests_only)
        self.assertFalse(cfg.run_tests)
        for required_flag in (
            "-std=c11",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wpedantic",
            "-Wshadow",
            "-fsanitize=address,undefined",
        ):
            self.assertIn(required_flag, build.TIGER_C_FLAGS)
        spec_names = {spec.name for spec in build.TIGER_C_TEST_SPECS}
        self.assertTrue(
            {
                "test_protocol",
                "test_transport",
                "test_sim",
                "test_app_options",
                "test_app_lights",
                "test_app_controller",
            }.issubset(spec_names)
        )


class TestBundleLua(unittest.TestCase):
    """Tests for tools/bundle_lua.py covering positive and negative space."""

    def test_format_preload_entry_valid_and_invalid(self) -> None:
        entry = bundle_lua.format_preload_entry(
            module_name="protocol",
            source_text="return { ok = true }\r\n",
        )
        self.assertIn('package.preload["protocol"] = function(...)', entry)
        self.assertIn("return { ok = true }", entry)
        self.assertNotIn("\r", entry)

        with self.assertRaises(bundle_lua.InvariantError):
            bundle_lua.format_preload_entry(module_name="Bad-Name", source_text="return {}")
        with self.assertRaises(bundle_lua.InvariantError):
            bundle_lua.format_preload_entry(module_name="protocol", source_text="")

    def test_bundle_lua_modules_rejects_empty_and_duplicate(self) -> None:
        with self.assertRaises(bundle_lua.InvariantError):
            bundle_lua.bundle_lua_modules([])
        with self.assertRaises(bundle_lua.InvariantError):
            bundle_lua.bundle_lua_modules([("protocol", "return {}"), ("protocol", "return {}")])

    def test_bundle_repo_lua_directory_and_write_check(self) -> None:
        bundled = bundle_lua.bundle_lua_directory(lua_dir=bundle_lua.DEFAULT_LUA_DIR)
        for mod_name in ("protocol", "transport_midi", "mpc_adapter"):
            self.assertIn(f'package.preload["{mod_name}"] = function(...)', bundled)
            self.assertIn(f'{mod_name} = require("{mod_name}")', bundled)

        with tempfile.TemporaryDirectory() as tmp:
            out_file = Path(tmp) / "nested" / "s61_bundle.lua"
            rc = bundle_lua.main(["--out", str(out_file), "--check"])
            self.assertEqual(rc, 0)
            self.assertTrue(out_file.is_file())
            self.assertEqual(out_file.read_text(encoding="utf-8"), bundled)

    def test_bundle_lua_directory_missing_and_empty_fail(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            missing_dir = Path(tmp) / "does_not_exist"
            with self.assertRaises(bundle_lua.BundleError):
                bundle_lua.bundle_lua_directory(lua_dir=missing_dir)

            bad_dir = Path(tmp) / "partial"
            bad_dir.mkdir()
            (bad_dir / "protocol.lua").write_text("", encoding="utf-8")
            with self.assertRaises(bundle_lua.BundleError):
                bundle_lua.bundle_lua_directory(lua_dir=bad_dir)

    def test_bundle_cli_validation(self) -> None:
        cfg = bundle_lua.parse_cli_args(["--out", "/tmp/out.lua", "--check"])
        self.assertEqual(cfg.out_path, Path("/tmp/out.lua"))
        self.assertTrue(cfg.check)
        err_timeout = io.StringIO()
        with contextlib.redirect_stderr(err_timeout), self.assertRaises(SystemExit) as ctx:
            bundle_lua.parse_cli_args(["--timeout-seconds", "0"])
        self.assertEqual(ctx.exception.code, 2)
        self.assertIn("--timeout-seconds must be positive", err_timeout.getvalue())


if __name__ == "__main__":
    unittest.main()
