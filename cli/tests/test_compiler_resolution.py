# test_compiler_resolution.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests which compiler a build takes, what it says when there is none, and its sanitizer flags."""

from __future__ import annotations

from pathlib import Path

import pytest
from sushicore.console_memory import RecordingConsole
from sushicore.proc_memory import RecordingRunner

from sushiruntime.config import Config
from sushiruntime.services import compiler_choice, run_environment

K_ROOT = Path("checkout")


def _bundle(folder: Path) -> Path:
    """Writes a bundle whose bin holds the clang++ of both systems, and returns its root."""
    (folder / "bin").mkdir(parents=True)
    for name in ("clang++", "clang++.exe"):
        (folder / "bin" / name).write_text("", encoding="utf-8")
    return folder


@pytest.mark.small
@pytest.mark.parametrize("name", Config.registry.names())
def test_a_missing_windows_compiler_names_what_installs_the_toolchain(name):
    """The advice is the toolchain's own: a command of `sr`, or the setting that names a package."""
    console = RecordingConsole()
    cfg = Config(platform="windows", toolchain=name)
    assert compiler_choice.check_windows_compiler(
        console, RecordingRunner(console), cfg, "no-such-compiler-xyz", {}) == 1
    assert cfg.sycl_toolchain().install_advice("sr") in console.texts("error")[0]


@pytest.mark.medium
def test_oneapi_sanitizes_with_the_bundle(tmp_path):
    """The bundle's clang++ is taken before icpx, whose device pass warns of the flags."""
    root = _bundle(tmp_path / "llvm")
    cfg = Config(platform="linux", toolchain="oneapi", llvm_root=str(root))
    resolved = compiler_choice.resolve_compiler(RecordingConsole(), cfg, tmp_path, False,
                                                {"PATH": str(tmp_path)}, True)
    assert resolved == str(root / "bin" / "clang++")


@pytest.mark.medium
def test_a_build_without_a_compiler_stops_and_names_it(tmp_path):
    """The message names the compiler and the toolchains there are to switch to."""
    console = RecordingConsole()
    cfg = Config(platform="linux", toolchain="adaptivecpp", acpp_exe="/no/such/acpp")
    assert compiler_choice.resolve_compiler(console, cfg, tmp_path, False,
                                            {"PATH": str(tmp_path)}) is None
    printed = console.texts("error")[0]
    assert "needs 'acpp'" in printed or "acpp" in printed
    assert "|".join(cfg.registry.names()) in printed


@pytest.mark.small
@pytest.mark.parametrize(("toolchain", "cxx", "of"), [
    ("sushisycl", "/opt/llvm/bin/clang++", "sushisycl"),
    ("oneapi", "/opt/intel/bin/icpx", "oneapi"),
    ("oneapi", "/opt/llvm/bin/clang++", "intel-llvm"),
])
def test_the_sanitizer_flags_are_those_of_the_compiler_that_builds(toolchain, cxx, of):
    """A substitute for icpx has no trouble with the device pass, so it takes the plain flags."""
    cfg = Config(platform="linux", toolchain=toolchain)
    expected = cfg.registry.building(of).sanitizer_flags(cfg.toolchain_search(K_ROOT))
    assert compiler_choice.sanitizer_flags(cfg, K_ROOT, cxx) == expected


@pytest.mark.medium
@pytest.mark.parametrize(("toolchain", "expected"), [
    ("oneapi", "/shell/lib"), ("intel-llvm", "/bundle/lib"), ("sushisycl", "/bundle/lib")])
def test_a_program_runs_without_the_libraries_of_the_script(tmp_path, toolchain, expected,
                                                            monkeypatch):
    """The library path of setvars is dropped at run time; folders the CLI named stay."""
    (tmp_path / "setvars.sh").write_text("", encoding="utf-8")
    monkeypatch.setenv("LD_LIBRARY_PATH", "/shell/lib")
    environment = {"LD_LIBRARY_PATH": "/bundle/lib"}
    cfg = Config(platform="linux", toolchain=toolchain, oneapi_root=str(tmp_path))
    run_environment.neutralize_runtime_ld(cfg, tmp_path, environment)
    assert environment["LD_LIBRARY_PATH"] == expected
