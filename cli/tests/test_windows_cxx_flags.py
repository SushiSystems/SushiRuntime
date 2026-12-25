# test_windows_cxx_flags.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests the C++ flags a Windows configure states.

See cli/README.md.
"""

from pathlib import Path

import pytest

from sushiruntime.config import Config
from sushiruntime.services import cmake_arguments

pytestmark = pytest.mark.small


def _cxx_flags(asan_flags: str) -> str:
    """Returns the CMAKE_CXX_FLAGS the Windows configure states, failing when it states none."""
    arguments = cmake_arguments.configure_command(
        "cmake", Config(platform="windows", vcpkg_root="C:/vcpkg"),
        cmake_arguments.ConfigureRequest(Path("build"), "Release", "clang++", "auto",
                                         asan_flags=asan_flags))
    stated = [argument for argument in arguments if argument.startswith("-DCMAKE_CXX_FLAGS=")]
    assert len(stated) == 1, f"CMAKE_CXX_FLAGS stated {len(stated)} times:\n{arguments}"
    return stated[0].split("=", 1)[1]


def test_a_release_configure_states_empty_cxx_flags():
    """An empty entry rewrites the -fsycl an older configure left in the cache."""
    assert _cxx_flags("") == ""


def test_an_asan_configure_states_the_asan_flags_only():
    """The ASan flags reach the compiler; -fsycl does not."""
    assert _cxx_flags("-Xarch_host -fsanitize=address") == "-Xarch_host -fsanitize=address"
