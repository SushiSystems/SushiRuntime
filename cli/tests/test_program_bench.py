# test_program_bench.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that `sr bench cluster_transfer` runs its one program with the caller's options."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from sushiruntime.services import project


def _program_in_tree(built) -> Path:
    """Writes sr_cluster_transfer into the rig's distributed Release tree and returns it."""
    folder = (built.root / "build" / "distributed-release" / "applications" / "benchmarks" /
              "cluster_transfer")
    folder.mkdir(parents=True)
    program = folder / ("sr_cluster_transfer" + (".exe" if os.name == "nt" else ""))
    program.write_text("", encoding="utf-8")
    program.chmod(0o755)
    return program


@pytest.mark.medium
def test_the_program_runs_once_with_the_options_given(rig):
    """The scenario is one run of its program, and its exit code is the command's."""
    built = rig()
    program = _program_in_tree(built)
    built.runner.script(3)
    assert project.bench_scenario("cluster_transfer", False, ["--samples", "5"],
                                  surroundings=built.surroundings, distributed=True) == 3
    assert built.shown == [[str(program), "--samples", "5"]]


@pytest.mark.medium
def test_a_tree_without_the_program_names_the_build_that_makes_it(rig):
    """The default tree lacks the program, so the run fails and names both commands."""
    built = rig()
    _program_in_tree(built)
    assert project.bench_scenario("cluster_transfer", False, [],
                                  surroundings=built.surroundings) == 1
    assert "sr build --type release --distributed" in built.console.texts("error")[0]
    assert built.shown == []


@pytest.mark.medium
def test_contenders_belong_to_the_comparison(rig):
    """--contenders with another scenario is refused with 2 and runs nothing."""
    built = rig()
    _program_in_tree(built)
    assert project.bench_scenario("cluster_transfer", True, [],
                                  surroundings=built.surroundings, distributed=True) == 2
    assert built.shown == []
