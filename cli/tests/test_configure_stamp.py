# test_configure_stamp.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that a change that reaches the configure changes the stamp, and no other does.

See cli/README.md.
"""

from __future__ import annotations

import pytest

from sushiruntime.services import configure_stamp

pytestmark = pytest.mark.small


@pytest.mark.parametrize("changed", [
    {"toolchain": "adaptivecpp"},
    {"cxx": "/b/clang++"},
    {"sushi_definitions": ("-DSUSHILOG_DIR=/b/sushilog",)},
    {"asan_flags": "-fsanitize=address"},
])
def test_the_stamp_changes_with_what_the_configure_is_given(changed):
    """An unchanged stamp skips the configure, so the change would not reach the tree."""
    given = {"toolchain": "intel-llvm", "cxx": "/a/clang++",
             "sushi_definitions": ("-DSUSHILOG_DIR=/a/sushilog",), "asan_flags": ""}

    def stamp(values: dict) -> str:
        """Returns the stamp of a configure given *values*."""
        return configure_stamp.configure_stamp("OFF", "auto", True, **values)

    assert stamp({**given, **changed}) != stamp(given)
    assert stamp(dict(given)) == stamp(given)


def test_the_base_flags_are_part_of_the_stamp(monkeypatch):
    """A change to K_BASE_CXX_FLAGS configures an existing tree again."""
    before = configure_stamp.configure_stamp("OFF", "auto", True, "intel-llvm", "")
    monkeypatch.setattr(configure_stamp, "K_BASE_CXX_FLAGS", "-fsycl")
    assert configure_stamp.configure_stamp("OFF", "auto", True, "intel-llvm", "") != before
