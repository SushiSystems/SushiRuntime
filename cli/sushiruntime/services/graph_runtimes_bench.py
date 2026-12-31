# graph_runtimes_bench.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs the graph runtime comparison, one process per row: SushiRuntime, then the contenders.

See applications/benchmarks/graph_runtimes/README.md.
"""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from typing import final

from sushicore.build_admission import hardware_threads
from sushicore.compiler_name import compiler_name
from sushicore.job_resolution import resolve_jobs
from sushicore.provision import home
from sushicore.tree_name import TreeName

from ..config import Config
from ..env import load_build_env
from .discovery import program_in
from .surroundings import Surroundings

#: The comparison's folder, below the checkout and below SushiRuntime's tree.
K_GRAPH_RUNTIMES = Path("applications") / "benchmarks" / "graph_runtimes"

#: SushiRuntime's program, in its folder below the tree.
K_SUSHIRUNTIME_PROGRAM = "sr_graph_runtimes"

#: The contenders' programs, in the order they run.
K_CONTENDER_PROGRAMS = ("raw_cuda_graph_runtimes", "taskflow_graph_runtimes",
                        "kokkos_graph_runtimes")

#: The word of the contenders' tree, a CMake project of its own in build/<compiler>-<type>-contenders.
K_CONTENDER_WORD = "contenders"

#: The result file rows go to when the options name none, below SushiRuntime's tree.
K_RESULTS = "graph_runtimes.csv"

#: The first argument with which a program prints one line of options per row it would measure.
K_LIST_ROWS = "--list-rows"

#: Where a Kokkos install and a Taskflow checkout sit below a dependency root.
K_KOKKOS_INSTALL = Path("third_party") / "kokkos-install"
K_TASKFLOW_CHECKOUT = Path("third_party") / "taskflow"


@dataclass(frozen=True, slots=True)
class ContenderToolchain:
    """Names what the contenders build with; an empty Kokkos or Taskflow path skips that one."""

    nvcc: Path
    kokkos: Path | None
    taskflow: Path | None


def find_contender_toolchain(cfg: Config, environment: dict[str, str],
                             roots: list[Path]) -> ContenderToolchain | None:
    """Find nvcc, Kokkos and Taskflow: the configured paths first, then CUDA_PATH and *roots*.

    Returns:
        None when no CUDA toolkit is found; Kokkos and Taskflow are None when absent.
    """
    cuda = cfg.expand(cfg.cuda_root) or environment.get("CUDA_PATH", "")
    nvcc = Path(cuda) / "bin" / ("nvcc.exe" if cfg.is_windows else "nvcc") if cuda else None
    if nvcc is None or not nvcc.is_file():
        return None
    kokkos = _first_present(cfg.expand(cfg.kokkos_root), roots, K_KOKKOS_INSTALL,
                            Path("lib") / "cmake" / "Kokkos" / "KokkosConfig.cmake")
    taskflow = _first_present(cfg.expand(cfg.taskflow_root), roots, K_TASKFLOW_CHECKOUT,
                              Path("taskflow") / "taskflow.hpp")
    return ContenderToolchain(nvcc, kokkos, taskflow)


def contender_tree(root: Path, cmake_build_type: str, is_windows: bool) -> Path:
    """Return the contenders' tree; its compiler is cl on Windows and CMake's default elsewhere."""
    compiler = compiler_name("", is_windows=is_windows)
    return TreeName(compiler, cmake_build_type, features=(K_CONTENDER_WORD,)).directory(root)


def contender_configure_arguments(cmake: str, cfg: Config, source: Path, tree: Path,
                                  cmake_build_type: str,
                                  toolchain: ContenderToolchain) -> list[str]:
    """Return the configure command of the contenders' tree; on Windows its compiler is cl."""
    arguments = [
        cmake, "-S", str(source), "-B", str(tree), "-G", "Ninja",
        f"-DCMAKE_BUILD_TYPE={cmake_build_type}",
        f"-DCMAKE_CUDA_COMPILER={toolchain.nvcc.as_posix()}",
        f"-DKokkos_ROOT={toolchain.kokkos.as_posix() if toolchain.kokkos else ''}",
        "-DGRAPH_RUNTIMES_TASKFLOW_DIR="
        f"{toolchain.taskflow.as_posix() if toolchain.taskflow else ''}",
    ]
    if cfg.ninja_exe:
        arguments.append(f"-DCMAKE_MAKE_PROGRAM={cfg.expand(cfg.ninja_exe)}")
    if cfg.is_windows:
        arguments.append("-DCMAKE_CXX_COMPILER=cl")
    return arguments


def with_results(options: list[str], results: Path) -> list[str]:
    """Return *options* with --csv naming *results* when they name no result file."""
    if "--csv" in options:
        return list(options)
    return [*options, "--csv", str(results)]


@final
class GraphRuntimesBench:
    """Runs SushiRuntime's side of the comparison and, when asked, builds and runs the contenders.

    Args:
        surroundings: What the run prints through, runs commands with and reads its checkout from.
        tree: SushiRuntime's built tree.
        environment: The environment its programs run under.
        cmake_build_type: The configuration the contenders build in.
        contenders: Also builds and runs the raw CUDA, Taskflow and Kokkos programs.
    """

    def __init__(self, surroundings: Surroundings, tree: Path, environment: dict[str, str],
                 cmake_build_type: str, contenders: bool) -> None:
        """Keep the parts; run nothing yet."""
        self._ws = surroundings
        self._tree = tree
        self._environment = environment
        self._cmake_build_type = cmake_build_type
        self._contenders = contenders

    def run(self, options: list[str]) -> int:
        """Run every program of the comparison with *options*; 1 when one is missing or fails."""
        console = self._ws.console
        program = program_in(self._tree / K_GRAPH_RUNTIMES, K_SUSHIRUNTIME_PROGRAM)
        if program is None:
            console.error(f"{K_SUSHIRUNTIME_PROGRAM} is not in {self._tree.name}/. Run "
                          "`sr build --type release` with SR_BUILD_BENCHMARKS=ON.")
            return 1
        programs = [program]
        if self._contenders:
            built = self._build_contenders()
            if built is None:
                return 1
            programs += built
        arguments = with_results(options, self._tree / K_RESULTS)
        results = arguments[arguments.index("--csv") + 1]
        runs = 0
        failed = 0
        refused = 0
        for each in programs:
            rows = self._rows_of(each, options)
            if rows is None:
                refused += 1
                continue
            console.info(f"Executing: {each.name}, {len(rows)} rows, one process each")
            for row in rows:
                runs += 1
                if self._ws.runner.run([str(each), *row, "--csv", results], self._ws.root,
                                       self._environment) != 0:
                    failed += 1
        if runs:
            console.info(f"Rows appended to {results}")
        if failed:
            console.error(f"{failed} of {runs} comparison runs failed.")
        return 1 if failed or refused else 0

    def _rows_of(self, program: Path, options: list[str]) -> list[list[str]] | None:
        """Return the options of each row *program* measures under *options*; None on a refusal."""
        code, out, err = self._ws.runner.capture([str(program), K_LIST_ROWS, *options],
                                                 self._ws.root, self._environment)
        if code != 0:
            self._ws.console.error(f"{program.name} refused the options: {err.strip()}")
            return None
        return [line.split() for line in out.splitlines() if line.strip()]

    def _build_contenders(self) -> list[Path] | None:
        """Configure and build the contenders' tree; return its programs, or None on a failure."""
        ws = self._ws
        cfg = ws.cfg
        toolchain = find_contender_toolchain(cfg, dict(os.environ), home.search_roots())
        if toolchain is None:
            ws.console.error("No CUDA toolkit: set cuda_root in cli/config.local.toml or "
                             "CUDA_PATH.")
            return None
        for name, found in (("Kokkos", toolchain.kokkos), ("Taskflow", toolchain.taskflow)):
            ws.console.info(f"{name}: {found if found else 'not found, skipped'}")
        tree = contender_tree(ws.root, self._cmake_build_type, cfg.is_windows)
        environment = load_build_env(cfg, ws.root, tree)
        source = ws.root / K_GRAPH_RUNTIMES / "contenders"
        if ws.driver.needs_configure(tree, "Ninja", root=source):
            arguments = contender_configure_arguments(ws.driver.cmake(cfg), cfg, source, tree,
                                                      self._cmake_build_type, toolchain)
            if ws.driver.configure(arguments, cwd=ws.root, env=environment) != 0:
                ws.console.error("The contenders' configure failed.")
                return None
        if ws.driver.compile(cfg, tree, cwd=ws.root, env=environment,
                             config=self._cmake_build_type,
                             jobs=resolve_jobs(None, cfg.build_jobs, hardware_threads)) != 0:
            ws.console.error("The contenders' build failed.")
            return None
        return [found for name in K_CONTENDER_PROGRAMS
                if (found := program_in(tree, name)) is not None]


def _first_present(configured: str, roots: list[Path], below: Path,
                   marker: Path) -> Path | None:
    """Return *configured*, or the first root's *below*, when it holds *marker*; else None."""
    candidates = [Path(configured)] if configured else [root / below for root in roots]
    for candidate in candidates:
        if (candidate / marker).is_file():
            return candidate
    return None
