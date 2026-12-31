# test_build_tree.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that each build type has its own tree below the checkout."""

from __future__ import annotations

from pathlib import Path

import pytest

from sushiruntime.services import build_trees
from sushiruntime.services.build_trees import BuildType

pytestmark = pytest.mark.small

K_ROOT = Path("checkout")


@pytest.mark.parametrize("build_type, folder", [
    (BuildType.debug, "intel-llvm-debug"),
    (BuildType.release, "intel-llvm-release"),
    (BuildType.relwithdebinfo, "intel-llvm-relwithdebinfo"),
    (BuildType.asan, "intel-llvm-release-asan"),
    (BuildType.tsan, "intel-llvm-relwithdebinfo-tsan"),
])
def test_each_build_type_has_its_own_tree(build_type, folder):
    """The tree of a build type is build/<toolchain>-<type>, with the word of a sanitizer behind it."""
    assert build_trees.build_tree(K_ROOT, build_type, toolchain="intel-llvm") == K_ROOT / "build" / folder


@pytest.mark.parametrize("build_type, distributed, folder", [
    (BuildType.debug, False, "sushisycl-debug"),
    (BuildType.debug, True, "sushisycl-debug-distributed"),
    (BuildType.asan, False, "sushisycl-release-asan"),
])
def test_another_toolchain_has_trees_of_its_own(build_type, distributed, folder):
    """A switch back finds the objects of the first toolchain where it left them."""
    assert build_trees.build_tree(K_ROOT, build_type, distributed=distributed,
                                  toolchain="sushisycl") == K_ROOT / "build" / folder


def test_an_explicit_build_dir_overrides_the_tree_of_the_type():
    """--build-dir names the tree whatever the build type."""
    named = build_trees.build_tree(K_ROOT, BuildType.debug, "build/pkg-x")
    assert named == K_ROOT / "build" / "pkg-x"
