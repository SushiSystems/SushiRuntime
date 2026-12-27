# bench.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs the benchmark programs of the modules and the scenario benchmarks.

See cli/README.md.
"""

from __future__ import annotations

from sushicore.build_purpose import Purpose, choose_purpose

from .build_trees import K_BENCH_TYPE, K_CMAKE_BUILD_TYPE, BuildType, build_tree
from .graph_runtimes_bench import GraphRuntimesBench
from .program_bench import K_PROGRAM_SCENARIOS, ProgramBench
from .run_environment import run_environment
from .surroundings import Surroundings

#: The scenario that compares SushiRuntime with other runtimes; only it has contenders.
K_COMPARISON = "graph_runtimes"

#: The scenario benchmarks of applications/benchmarks that `sr bench <scenario>` runs.
K_SCENARIOS = (*K_PROGRAM_SCENARIOS, K_COMPARISON)


def bench(distributed: bool = False, filter: str | None = None,
          build_type: BuildType = K_BENCH_TYPE,
          surroundings: Surroundings | None = None, runs_on: Purpose | None = None) -> int:
    """Run every benchmark program of the tree, or the benchmarks *filter* names.

    Args:
        runs_on: The machines the tree was built for; the settings when None, else this machine.
    """
    ws = surroundings or Surroundings()
    console = ws.console
    console.header("Project Bench")
    root = ws.root
    cfg = ws.cfg
    build_dir = build_tree(root, build_type, distributed=distributed, toolchain=cfg.toolchain,
                           purpose=choose_purpose("bench", cfg.runs_on, runs_on))
    programs = sorted(p for p in (build_dir / "tests").glob("sr_*_benchmarks*")
                      if p.is_file() and p.suffix in ("", ".exe"))
    if not programs:
        console.error("No benchmark program found. Run `sr build` with SR_BUILD_BENCHMARKS=ON.")
        return 1
    env = run_environment(cfg, root, build_dir)
    forwarded = [f"--gtest_filter={filter}"] if filter else []
    failed = 0
    for program in programs:
        console.info(f"Executing: {program.name}")
        if ws.runner.run([str(program), *forwarded], build_dir / "tests", env) != 0:
            failed += 1
    if failed:
        console.error(f"{failed} of {len(programs)} benchmark programs failed.")
        return 1
    console.success(f"{len(programs)} benchmark programs completed.")
    return 0


def bench_scenario(scenario: str, contenders: bool, options: list[str],
                   build_type: BuildType = K_BENCH_TYPE,
                   surroundings: Surroundings | None = None,
                   distributed: bool = False, runs_on: Purpose | None = None) -> int:
    """Run a scenario benchmark with *options*; 2 for a scenario applications/benchmarks lacks.

    Args:
        contenders: Also builds and runs the comparison's raw CUDA, Taskflow and Kokkos programs;
            2 with any other scenario.
        runs_on: The machines the tree was built for; the settings when None, else this machine.
    """
    ws = surroundings or Surroundings()
    console = ws.console
    console.header("Scenario Bench")
    if scenario not in K_SCENARIOS:
        console.error(f"No scenario benchmark '{scenario}'; there is {', '.join(K_SCENARIOS)}.")
        return 2
    if contenders and scenario != K_COMPARISON:
        console.error(f"--contenders runs with {K_COMPARISON} only; {scenario} has none.")
        return 2
    tree = build_tree(ws.root, build_type, distributed=distributed, toolchain=ws.cfg.toolchain,
                      purpose=choose_purpose("bench", ws.cfg.runs_on, runs_on))
    env = run_environment(ws.cfg, ws.root, tree)
    if scenario == K_COMPARISON:
        return GraphRuntimesBench(ws, tree, env, K_CMAKE_BUILD_TYPE[build_type],
                                  contenders).run(options)
    return ProgramBench(ws, tree, env, scenario).run(options)
