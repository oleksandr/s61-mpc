#!/usr/bin/env python3
"""Unit tests for tools/build.py covering positive and negative space."""

from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import build  # noqa: E402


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
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(build.BuildError):
                build.parse_version_header(Path(tmp) / "nonexistent.h")

    def test_parse_lua_version_valid(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            lua = Path(tmp) / "script.lua"
            lua.write_text(
                'local x = 1\nsetup.version = "1.2.3"; -- comment\n',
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
                'setup.version = "0.9.3";\n',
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
            needed_libs=("libasound.so.2", "libm.so.6", "libc.so.6"),
            glibc_versions=("2.4", "2.28", "2.31"),
            glibc_version_max="2.31",
            tool_available=True,
        )
        self.assertEqual(
            build.verify_elf_report(
                report=good,
                expected_class="ELF32",
                expected_machine="ARM",
                required_needed=("libasound.so.2", "libc.so.6"),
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
        )
        errors = build.verify_elf_report(
            report=bad,
            expected_class="ELF32",
            expected_machine="ARM",
            required_needed=("libc.so.6",),
            forbidden_needed=("libasound.so.2",),
            glibc_version_max_allowed=(2, 31),
        )
        self.assertEqual(len(errors), 5)


class TestAlsaStubAndExportsMap(unittest.TestCase):
    """Tests for ALSA stub generation and exports.map binary hygiene."""

    def test_generate_alsa_stub_source_contains_all_symbols(self) -> None:
        source = build.generate_alsa_stub_source(build.ALSA_STUB_SYMBOLS)
        for symbol in build.ALSA_STUB_SYMBOLS:
            self.assertIn(f"int {symbol}(void) {{ return 0; }}", source)

    def test_generate_alsa_stub_map_contains_version_node(self) -> None:
        version_map = build.generate_alsa_stub_map(build.ALSA_STUB_SYMBOLS)
        self.assertIn("ALSA_0.9 {", version_map)
        self.assertIn("local:", version_map)
        self.assertIn("*;", version_map)
        for symbol in build.ALSA_STUB_SYMBOLS:
            self.assertIn(f"{symbol};", version_map)

    def test_generate_alsa_stub_rejects_empty_and_invalid_symbols(self) -> None:
        with self.assertRaises(build.InvariantError):
            build.generate_alsa_stub_source(())
        with self.assertRaises(build.InvariantError):
            build.generate_alsa_stub_map(())
        with self.assertRaises(build.InvariantError):
            build.generate_alsa_stub_source(("not_alsa_sym",))
        with self.assertRaises(build.InvariantError):
            build.generate_alsa_stub_map(("snd_seq_open; system(0)",))

    def test_exports_map_hides_all_symbols(self) -> None:
        content = build.EXPORTS_MAP_PATH.read_text(encoding="utf-8")
        self.assertIn("{ local: *; };", content)


class TestCliValidation(unittest.TestCase):
    """Tests for CLI flag parsing and target resolution."""

    def test_cli_defaults(self) -> None:
        cfg = build.parse_cli_args([])
        self.assertEqual(cfg.target, "all")
        self.assertEqual(cfg.toolchain, "zig")
        self.assertEqual(cfg.out_dir, build.DEFAULT_OUT_DIR)
        self.assertIsNone(cfg.gen1_libdir)
        self.assertIsNone(cfg.gen2_libdir)
        self.assertFalse(cfg.run_tests)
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
                "--gen1-libdir",
                "/tmp/gen1",
                "--verify-only",
                "--test",
                "--verbose",
            ]
        )
        self.assertEqual(cfg.target, "arm32")
        self.assertEqual(cfg.toolchain, "gcc")
        self.assertEqual(cfg.out_dir, Path("/tmp/custom-out"))
        self.assertEqual(cfg.gen1_libdir, Path("/tmp/gen1"))
        self.assertTrue(cfg.verify_only)
        self.assertTrue(cfg.run_tests)
        self.assertTrue(cfg.verbose)

    def test_cli_rejects_invalid_target_and_toolchain(self) -> None:
        with self.assertRaises(SystemExit) as ctx_target:
            build.parse_cli_args(["--target", "mips"])
        self.assertEqual(ctx_target.exception.code, 2)

        with self.assertRaises(SystemExit) as ctx_tool:
            build.parse_cli_args(["--toolchain", "clang"])
        self.assertEqual(ctx_tool.exception.code, 2)

    def test_resolve_targets_positive_and_negative(self) -> None:
        self.assertEqual(build.resolve_targets("all"), ("arm32", "arm64"))
        self.assertEqual(build.resolve_targets("arm32"), ("arm32",))
        self.assertEqual(build.resolve_targets("arm64"), ("arm64",))
        self.assertEqual(build.resolve_targets("native"), ("native",))
        with self.assertRaises(build.InvariantError):
            build.resolve_targets("riscv64")

    def test_resolve_alsa_libdir_rejects_missing_override_so(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            empty_dir = Path(tmp)
            cfg = build.parse_cli_args(["--target", "arm32", "--gen1-libdir", str(empty_dir)])
            with self.assertRaises(build.BuildError):
                build._resolve_alsa_libdir(
                    spec=build.TARGET_SPECS["arm32"],
                    config=cfg,
                    compiler_cmd=["gcc"],
                    temp_dir=empty_dir,
                )


if __name__ == "__main__":
    unittest.main()
