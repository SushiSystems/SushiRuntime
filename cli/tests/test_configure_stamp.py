# test_configure_stamp.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that a change that reaches the configure changes the stamp, and no other does.

See cli/README.md.
"""

from __future__ import annotations

from dataclasses import replace
from pathlib import Path

import pytest

from sushiruntime.services import configure_stamp
from sushiruntime.services.cmake_arguments import ConfigureRequest

pytestmark = pytest.mark.small

K_REQUEST = ConfigureRequest(Path("build"), "Release", "clang++", "auto")


def _stamp(request: ConfigureRequest = K_REQUEST, toolchain: str = "intel-llvm",
           compiler: str = "/a/clang++", package: str = "/a/sushilog") -> str:
    """Returns the stamp of a configure, whose compiler lies at *compiler*."""
    return configure_stamp.configure_stamp(
        toolchain, request, compiler, (f"-DSUSHILOG_DIR={package}",), {})


@pytest.mark.parametrize("changed", [
    {"toolchain": "adaptivecpp"},
    {"compiler": "/b/clang++"},
    {"package": "/b/sushilog"},
    {"request": replace(K_REQUEST, asan_flags="-fsanitize=address")},
    {"request": replace(K_REQUEST, distributed=True)},
    {"request": replace(K_REQUEST, tests=False)},
    {"request": replace(K_REQUEST, lean=True)},
    {"request": replace(K_REQUEST, gpu_backend="cpu")},
], ids=["toolchain", "compiler", "package", "asan_flags", "distributed", "tests", "lean", "gpu"])
def test_the_stamp_changes_with_what_the_configure_is_given(changed):
    """An unchanged stamp skips the configure, so the change would not reach the tree."""
    assert _stamp(**changed) != _stamp()


def test_the_same_configure_has_the_same_stamp():
    """A stamp that moved by itself would configure the tree at every build."""
    assert _stamp() == _stamp()


def test_the_base_flags_are_part_of_the_stamp(monkeypatch):
    """A change to K_BASE_CXX_FLAGS configures an existing tree again."""
    before = _stamp()
    monkeypatch.setattr(configure_stamp, "K_BASE_CXX_FLAGS", "-fsycl")
    assert _stamp() != before
