# test_sushisycl_toolchain.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that `sr` hands CMake and the programs an installed SushiSYCL."""

from __future__ import annotations

from pathlib import Path

import pytest

from sushiruntime import env
from sushiruntime.config import Config
from sushiruntime.toolchains import toolchain_named


def _installed_package(prefix: Path) -> Path:
    """Writes the files of an installed SushiSYCL `sr` looks for below *prefix*."""
    package = prefix / "lib" / "cmake" / "SushiSYCL"
    package.mkdir(parents=True)
    (package / "SushiSYCLConfig.cmake").write_text("")
    (prefix / "bin").mkdir()
    return prefix


@pytest.mark.medium
def test_a_named_package_reaches_cmake(tmp_path):
    """`sushisycl_root` becomes the folder find_package(SushiSYCL) reads."""
    cfg = Config(toolchain="sushisycl", sushisycl_root=str(tmp_path))
    assert toolchain_named("sushisycl").definitions(cfg) == (
        f"-DSushiSYCL_DIR={tmp_path.as_posix()}/lib/cmake/SushiSYCL",)


@pytest.mark.medium
def test_a_package_below_the_dependency_root_is_found(tmp_path, monkeypatch):
    """Without a setting the package is found where the workspace keeps its toolchains."""
    monkeypatch.setenv("SUSHISYSTEMS_HOME", str(tmp_path))
    prefix = _installed_package(tmp_path / "toolchains" / "sushisycl")
    definitions = toolchain_named("sushisycl").definitions(Config(toolchain="sushisycl"))
    assert definitions == (f"-DSushiSYCL_DIR={prefix.as_posix()}/lib/cmake/SushiSYCL",)


@pytest.mark.medium
def test_the_programs_find_the_library_of_the_package(tmp_path):
    """The package's bin leads PATH, where the library and its backends lie on Windows."""
    prefix = _installed_package(tmp_path)
    environment = {"PATH": "C:/old"}
    env._inject_toolchain_paths(
        Config(platform="windows", toolchain="sushisycl", sushisycl_root=str(prefix),
               use_vcpkg=False), environment)
    assert environment["PATH"].startswith(str(prefix / "bin"))


@pytest.mark.medium
def test_the_package_alone_is_not_an_installed_toolchain(tmp_path):
    """SushiSYCL compiles no host code, so without a clang++ it is not ready."""
    prefix = _installed_package(tmp_path / "package")
    bundle = tmp_path / "llvm"
    cfg = Config(platform="linux", sushisycl_root=str(prefix), llvm_root=str(bundle))
    assert not toolchain_named("sushisycl").is_installed(cfg)

    (bundle / "bin").mkdir(parents=True)
    (bundle / "bin" / "clang++").write_text("")
    assert toolchain_named("sushisycl").is_installed(cfg)


@pytest.mark.small
def test_no_other_toolchain_gives_cmake_a_package():
    """The definitions are SushiSYCL's alone, so the other trees keep their configure stamp."""
    cfg = Config(sushisycl_root="/opt/sushisycl")
    for name in ("intel-llvm", "adaptivecpp", "oneapi"):
        assert toolchain_named(name).definitions(cfg) == ()
