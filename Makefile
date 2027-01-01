# S61 / S49 MK2 for MPC — Developer Makefile
#
# Run `make` or `make help` to list all targets.

PYTHON    ?= python3
TOOLCHAIN ?= zig
HOST      ?= mpc.local
OUT_DIR   ?= helper/out
BUNDLE    ?= kompleteKontrolS61Controls.lua

.PHONY: help lint test test-legacy test-all coverage build build-native build-arm32 build-arm64 \
        verify bundle-lua discover probe-abi deploy deploy-dry manual manual-html clean

.DEFAULT_GOAL := help

help: ## Show available make targets
	@printf "S61 / S49 MK2 for MPC — Available targets:\n\n"
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z0-9_-]+:.*## / {printf "  \033[36m%-16s\033[0m %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf "\nVariables:\n"
	@printf "  TOOLCHAIN=%s  (zig | gcc)\n" "$(TOOLCHAIN)"
	@printf "  HOST=%s  (MPC hostname or IP for deploy/probe)\n" "$(HOST)"
	@printf "  OUT_DIR=%s\n" "$(OUT_DIR)"

lint: ## Run TigerStyle static lint checks on Python, shell, and C sources
	$(PYTHON) -m py_compile tools/*.py helper/make_fonts.py
	$(PYTHON) tools/check_c_style.py
	sh -n install.sh uninstall.sh helper/test.sh
	@if command -v ruff >/dev/null 2>&1; then \
		ruff check tools/ helper/make_fonts.py && ruff format --check tools/ helper/make_fonts.py; \
	fi
	@if command -v shellcheck >/dev/null 2>&1; then \
		shellcheck install.sh uninstall.sh helper/test.sh; \
	fi
	@if command -v luac >/dev/null 2>&1; then \
		luac -p lua/*.lua kompleteKontrolS61.lua kompleteKontrolS61Controls.lua; \
	fi

test: ## Run all TigerStyle C (ASan/UBSan), PBT, Lua, and Python tests (~11s)
	$(PYTHON) tools/build.py --tiger-tests-only

test-legacy: ## Run legacy helper/test.sh suite
	sh helper/test.sh

test-all: test test-legacy ## Run both TigerStyle and legacy test suites

coverage: ## Measure gcov line and branch coverage for the TigerStyle C core
	$(PYTHON) tools/coverage.py

build: ## Cross-compile arm32 + arm64 binaries (TOOLCHAIN=zig|gcc)
	$(PYTHON) tools/build.py --target all --toolchain $(TOOLCHAIN) --out-dir $(OUT_DIR)

build-native: ## Build native host binaries for local smoke testing
	$(PYTHON) tools/build.py --target native --toolchain gcc --out-dir build/native

build-arm32: ## Cross-compile Gen 1 MPC (32-bit ARMv7) binaries
	$(PYTHON) tools/build.py --target arm32 --toolchain $(TOOLCHAIN) --out-dir $(OUT_DIR)

build-arm64: ## Cross-compile Gen 2 MPC (64-bit AArch64) binaries
	$(PYTHON) tools/build.py --target arm64 --toolchain $(TOOLCHAIN) --out-dir $(OUT_DIR)

verify: ## Verify version sync and ELF arch/GLIBC compliance of helper/out
	$(PYTHON) tools/build.py --verify-only --verbose --out-dir $(OUT_DIR)

bundle-lua: ## Bundle modular lua/*.lua into a single MPC script and verify it
	@mkdir -p $(dir $(BUNDLE))
	$(PYTHON) tools/bundle_lua.py --out $(BUNDLE) --check

discover: ## Discover standalone MPCs on the local network
	$(PYTHON) tools/mpc_deploy.py --discover

probe-abi: ## Probe MPC Lua C-ABI symbol exports over SSH (HOST=<ip>)
	$(PYTHON) tools/mpc_deploy.py --host $(HOST) --probe-abi

deploy: bundle-lua ## Deploy to MPC over SSH, preserving options.txt/samples.txt (HOST=<ip>)
	$(PYTHON) tools/mpc_deploy.py --host $(HOST) --deploy --restart

deploy-dry: ## Dry-run deployment check against MPC (HOST=<ip>)
	$(PYTHON) tools/mpc_deploy.py --host $(HOST) --deploy --dry-run

manual: ## Build HTML and PDF user manual (uses uv + Pillow when available)
	@if command -v uv >/dev/null 2>&1; then \
		uv run --with pillow $(PYTHON) tools/make_manual.py; \
	else \
		$(PYTHON) tools/make_manual.py; \
	fi

manual-html: ## Build HTML user manual only (no headless browser required)
	@if command -v uv >/dev/null 2>&1; then \
		uv run --with pillow $(PYTHON) tools/make_manual.py --html-only; \
	else \
		$(PYTHON) tools/make_manual.py --html-only; \
	fi

clean: ## Remove local build/ staging directory
	rm -rf build
