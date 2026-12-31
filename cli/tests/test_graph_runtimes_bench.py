# test_graph_runtimes_bench.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that `sr bench graph_runtimes` runs the comparison's programs and builds its contenders."""

from __future__ import annotations

import os
from pathlib import Path

import pytest
from typer.testing import CliRunner

from sushiruntime.cli import app
from sushiruntime.config import Config
from sushiruntime.services import bench
from sushiruntime.services.graph_runtimes_bench import (
    ContenderToolchain,
    contender_configure_arguments,
    find_contender_toolchain,
    with_results,
)


def _write_program(folder: Path, name: str) -> Path:
    """Writes an empty executable called *name* into *folder* and returns it."""
    folder.mkdir(parents=True, exist_ok=True)
    program = folder / (name + (".exe" if os.name == "nt" else ""))
    program.write_text("", encoding="utf-8")
    program.chmod(0o755)
    return program


def _write_file(path: Path) -> None:
    """Writes an empty file at *path*, with its folders."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("", encoding="utf-8")


@pytest.mark.medium
def test_a_missing_program_names_the_build_that_makes_it(rig):
    """Without sr_graph_runtimes in the Release tree, the run fails and says how to build it."""
    built = rig()
    assert bench.bench_scenario("graph_runtimes", False, [],
                                surroundings=built.surroundings) == 1
    assert "sr build --type release" in built.console.texts("error")[0]


K_ROW_ONE = "--workload chain --size 1 --path chain"
K_ROW_TWO = "--workload chain --size 1 --path replay"


def _program_in_tree(built) -> tuple[Path, Path]:
    """Writes sr_graph_runtimes into the rig's Release tree; returns it and the tree."""
    tree = built.root / "build" / "intel-llvm-release"
    program = _write_program(tree / "applications" / "benchmarks" / "graph_runtimes",
                             "sr_graph_runtimes")
    return program, tree


@pytest.mark.medium
def test_the_rows_are_listed_with_the_options_given(rig):
    """The program is asked for its rows with --list-rows, followed by the caller's options."""
    built = rig()
    program, _ = _program_in_tree(built)
    built.runner.script(0, lines=(K_ROW_ONE,))
    bench.bench_scenario("graph_runtimes", False, ["--workload", "chain"],
                         surroundings=built.surroundings)
    assert built.captured == [[str(program), "--list-rows", "--workload", "chain"]]


@pytest.mark.medium
def test_each_listed_row_runs_in_a_process_of_its_own(rig):
    """Each listed row runs as its own command, with --csv naming the tree's result file."""
    built = rig()
    program, tree = _program_in_tree(built)
    built.runner.script(0, lines=(K_ROW_ONE, K_ROW_TWO))
    assert bench.bench_scenario("graph_runtimes", False, [],
                                surroundings=built.surroundings) == 0
    results = ["--csv", str(tree / "graph_runtimes.csv")]
    assert built.shown == [[str(program), *K_ROW_ONE.split(), *results],
                           [str(program), *K_ROW_TWO.split(), *results]]


@pytest.mark.medium
def test_a_failed_row_fails_the_run_and_the_next_row_still_runs(rig):
    """A row that exits 1 makes the run exit 1; the rows after it are still measured."""
    built = rig()
    _program_in_tree(built)
    built.runner.script(0, lines=(K_ROW_ONE, K_ROW_TWO)).script(1).script(0)
    assert bench.bench_scenario("graph_runtimes", False, [],
                                surroundings=built.surroundings) == 1
    assert len(built.shown) == 2


@pytest.mark.medium
def test_refused_options_run_no_row(rig):
    """When the program refuses the options while listing, no row runs and the run exits 1."""
    built = rig()
    _program_in_tree(built)
    built.runner.script(2, stderr="unknown workload 'fanout'")
    assert bench.bench_scenario("graph_runtimes", False, ["--workload", "fanout"],
                                surroundings=built.surroundings) == 1
    assert built.shown == []


@pytest.mark.medium
def test_refused_options_count_no_run_and_name_no_result_file(rig):
    """A refusal is the run's one error: no count of failed runs, and no result file named."""
    built = rig()
    _program_in_tree(built)
    built.runner.script(2, stderr="unknown workload 'fanout'")
    bench.bench_scenario("graph_runtimes", False, ["--workload", "fanout"],
                         surroundings=built.surroundings)
    assert len(built.console.texts("error")) == 1
    assert not any("Rows appended" in text for text in built.console.texts("info"))


@pytest.mark.medium
def test_an_unknown_scenario_is_refused(rig):
    """A scenario applications/benchmarks does not hold exits 2 and runs nothing."""
    built = rig()
    assert bench.bench_scenario("nothing", False, [], surroundings=built.surroundings) == 2
    assert built.shown == []


@pytest.mark.medium
def test_contenders_without_a_scenario_is_a_usage_error(rig):
    """`sr bench --contenders` names no comparison, so the command line is refused."""
    built = rig()
    result = CliRunner().invoke(app, ["bench", "--contenders"], obj=built.surroundings)
    assert result.exit_code == 2


@pytest.mark.small
@pytest.mark.parametrize("options, expected", [
    (["--workload", "chain"], ["--workload", "chain", "--csv", "out.csv"]),
    (["--csv", "mine.csv"], ["--csv", "mine.csv"]),
])
def test_with_results_adds_a_results_file_only_when_none_is_named(options, expected):
    """The default result file is appended unless the options already name one."""
    assert with_results(options, Path("out.csv")) == expected


@pytest.mark.medium
def test_contenders_configure_their_own_source_into_their_own_tree(tmp_path):
    """The configure names the contenders' source and tree, nvcc, Kokkos, Taskflow and cl."""
    toolchain = ContenderToolchain(tmp_path / "nvcc.exe", tmp_path / "kokkos",
                                   tmp_path / "taskflow")
    cfg = Config(platform="windows", generator="Ninja")
    arguments = contender_configure_arguments("cmake", cfg, tmp_path / "source",
                                              tmp_path / "tree", "Release", toolchain)
    assert arguments[:5] == ["cmake", "-S", str(tmp_path / "source"), "-B",
                             str(tmp_path / "tree")]
    assert f"-DCMAKE_CUDA_COMPILER={(tmp_path / 'nvcc.exe').as_posix()}" in arguments
    assert f"-DKokkos_ROOT={(tmp_path / 'kokkos').as_posix()}" in arguments
    assert f"-DGRAPH_RUNTIMES_TASKFLOW_DIR={(tmp_path / 'taskflow').as_posix()}" in arguments
    assert "-DCMAKE_CXX_COMPILER=cl" in arguments


@pytest.mark.medium
def test_the_toolchain_is_found_below_a_dependency_root(tmp_path):
    """nvcc comes from CUDA_PATH; Kokkos and Taskflow from third_party below a root."""
    cuda = tmp_path / "cuda"
    _write_file(cuda / "bin" / "nvcc")
    _write_file(tmp_path / "third_party" / "kokkos-install" / "lib" / "cmake" / "Kokkos" /
                "KokkosConfig.cmake")
    _write_file(tmp_path / "third_party" / "taskflow" / "taskflow" / "taskflow.hpp")
    cfg = Config(platform="linux", generator="Ninja")
    found = find_contender_toolchain(cfg, {"CUDA_PATH": str(cuda)}, [tmp_path])
    assert found == ContenderToolchain(cuda / "bin" / "nvcc",
                                       tmp_path / "third_party" / "kokkos-install",
                                       tmp_path / "third_party" / "taskflow")


@pytest.mark.medium
def test_no_cuda_toolkit_finds_no_toolchain(tmp_path):
    """Without a configured CUDA root or CUDA_PATH there is nothing to build the contenders."""
    cfg = Config(platform="linux", generator="Ninja")
    assert find_contender_toolchain(cfg, {}, [tmp_path]) is None


@pytest.mark.medium
def test_the_contenders_compile_with_the_configured_jobs(rig, tmp_path):
    """The compile of the contenders ignored the build_jobs key and took every thread."""
    cuda = tmp_path / "cuda"
    _write_file(cuda / "bin" / "nvcc")
    built = rig(cfg=Config(platform="linux", generator="Ninja", cxx="clang++",
                           toolchain="intel-llvm", cuda_root=str(cuda), build_jobs=3))
    _program_in_tree(built)
    bench.bench_scenario("graph_runtimes", True, [], surroundings=built.surroundings)
    compile_line = next(command.argv for command in built.runner.commands
                        if "--build" in command.argv)
    assert compile_line[compile_line.index("--parallel") + 1] == "3"
