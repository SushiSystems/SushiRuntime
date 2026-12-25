# test_toolchain_sanitizers.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests what an AddressSanitizer build and a Linux environment ask of each toolchain."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from sushiruntime import env
from sushiruntime.config import TOOLCHAINS, Config
from sushiruntime.services import project
from sushiruntime.toolchains import toolchain_named, toolchain_of
from sushiruntime.toolchains.sanitizer_flags import K_ASAN_FLAGS, K_ASAN_FLAGS_WINDOWS

K_HOST_PASS_ONLY = ("-Xarch_host -fsanitize=address,undefined "
                    "-Xarch_host -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g -O1")

K_NO_SCRIPT = tuple(name for name in TOOLCHAINS if name != "oneapi")


class _Console:
    """Collects what the CLI would print."""

    def __init__(self) -> None:
        """Starts with nothing printed."""
        self.lines: list[str] = []

    def info(self, text: str) -> None:
        """Collects an information line."""
        self.lines.append(text)

    warn = info
    error = info


def _bundle(folder: Path) -> Path:
    """Writes a bundle whose bin holds clang++, and returns its root."""
    (folder / "bin").mkdir(parents=True)
    (folder / "bin" / "clang++").write_text("", encoding="utf-8")
    return folder


def _program(folder: Path, name: str) -> str:
    """Writes a program the platform's search finds in *folder*, and returns the folder."""
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / (f"{name}.exe" if os.name == "nt" else name)
    path.write_text("", encoding="utf-8")
    path.chmod(0o755)
    return str(folder)


def _linux_cxx_flags(toolchain: str, cxx: str) -> str:
    """Returns the CMAKE_CXX_FLAGS of a Linux ASan configure that compiles with *cxx*."""
    arguments = project._configure_args_linux(
        "cmake", Config(platform="linux", toolchain=toolchain), Path("build"), "Release", "cpu",
        "OFF", asan=True, tests=True, cc="cc", cxx=cxx)
    return next(argument.split("=", 1)[1] for argument in arguments
                if argument.startswith("-DCMAKE_CXX_FLAGS="))


@pytest.mark.small
@pytest.mark.parametrize(("toolchain", "cxx", "expected"), [
    ("intel-llvm", "/opt/llvm/bin/clang++", K_ASAN_FLAGS),
    ("sushisycl", "/opt/llvm/bin/clang++", K_ASAN_FLAGS),
    ("adaptivecpp", "/opt/acpp/bin/acpp", K_ASAN_FLAGS),
    ("oneapi", "/opt/intel/bin/icpx", K_HOST_PASS_ONLY),
    ("oneapi", "/opt/acpp/bin/acpp", K_ASAN_FLAGS),
    ("oneapi", "/opt/llvm/bin/clang++", K_ASAN_FLAGS),
])
def test_the_flags_are_those_of_the_compiler_that_builds(toolchain, cxx, expected):
    """A substitute for icpx has no trouble with the device pass, so it takes the plain flags."""
    assert _linux_cxx_flags(toolchain, cxx) == expected


@pytest.mark.small
@pytest.mark.parametrize("toolchain", ["intel-llvm", "sushisycl", "oneapi"])
def test_a_windows_build_sanitizes_the_host_pass(toolchain):
    """Every compiler with a device pass gets the Windows flags; acpp gets the plain ones."""
    windows = Config(platform="windows")
    assert toolchain_named(toolchain).sanitizer_flags(windows) == K_ASAN_FLAGS_WINDOWS
    assert toolchain_named("adaptivecpp").sanitizer_flags(windows) == K_ASAN_FLAGS


@pytest.mark.medium
def test_oneapi_sanitizes_with_the_bundle(tmp_path):
    """The bundle's clang++ is taken before icpx."""
    root = _bundle(tmp_path / "llvm")
    cfg = Config(platform="linux", toolchain="oneapi", llvm_root=str(root))
    resolved = project._resolve_compiler(_Console(), cfg, False, {"PATH": str(tmp_path)}, True)
    assert resolved == (str(root / "bin" / "clang"), str(root / "bin" / "clang++"))


@pytest.mark.medium
def test_oneapi_sanitizes_with_acpp_before_the_bundle(tmp_path):
    """acpp on the search path wins over the bundle."""
    root = _bundle(tmp_path / "llvm")
    cfg = Config(platform="linux", toolchain="oneapi", llvm_root=str(root))
    path = _program(tmp_path / "acpp", "acpp")
    resolved = project._resolve_compiler(_Console(), cfg, False, {"PATH": path}, True)
    assert resolved is not None
    assert Path(resolved[1]).stem == "acpp"


@pytest.mark.medium
def test_a_sanitizer_build_without_a_compiler_stops(tmp_path, monkeypatch):
    """Neither a substitute nor icpx: the build names the compiler it lacks."""
    monkeypatch.setenv("SUSHISYSTEMS_HOME", str(tmp_path))
    printed = _Console()
    cfg = Config(platform="linux", toolchain="oneapi")
    assert project._resolve_compiler(printed, cfg, False, {"PATH": str(tmp_path)}, True) is None
    assert "needs 'icpx'" in printed.lines[0]


@pytest.mark.small
def test_only_oneapi_names_a_script():
    """The others would run against oneAPI's libraries if its script were sourced for them."""
    cfg = Config(platform="linux", oneapi_root="/opt/intel/oneapi")
    script = toolchain_named("oneapi").environment_script(cfg)
    assert script is not None
    assert script.path == Path("/opt/intel/oneapi/setvars.sh")
    assert [toolchain_named(name).environment_script(cfg) for name in K_NO_SCRIPT] == [
        None] * len(K_NO_SCRIPT)


@pytest.mark.medium
def test_no_script_is_run_that_is_not_there(tmp_path):
    """A oneAPI folder without setvars leaves the environment of the shell."""
    cfg = Config(platform="linux", toolchain="oneapi", oneapi_root=str(tmp_path))
    assert env._snapshot_linux(cfg) is None


@pytest.mark.small
@pytest.mark.parametrize(("toolchain", "expected"), [
    ("oneapi", "/shell/lib"), ("intel-llvm", "/bundle/lib"), ("sushisycl", "/bundle/lib")])
def test_a_program_runs_without_the_libraries_of_the_script(toolchain, expected, monkeypatch):
    """The library path of setvars is dropped at run time; folders the CLI named stay."""
    monkeypatch.setenv("LD_LIBRARY_PATH", "/shell/lib")
    environment = {"LD_LIBRARY_PATH": "/bundle/lib"}
    cfg = Config(platform="linux", toolchain=toolchain, oneapi_root="/opt/intel/oneapi")
    project._neutralize_runtime_ld(cfg, environment)
    assert environment["LD_LIBRARY_PATH"] == expected


@pytest.mark.small
def test_the_selected_toolchain_answers_for_a_compiler_it_shares():
    """intel-llvm and sushisycl compile with one clang++, so the selection decides."""
    sushisycl = toolchain_named("sushisycl")
    assert toolchain_of("/opt/llvm/bin/clang++", sushisycl) is sushisycl
    assert toolchain_of("/opt/intel/bin/icpx", sushisycl) is toolchain_named("oneapi")
    assert toolchain_of("/usr/bin/clang++-23", sushisycl) is sushisycl
