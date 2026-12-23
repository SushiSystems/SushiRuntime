# program_bench.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs a scenario benchmark that is one program of applications/benchmarks.

See applications/benchmarks/README.md.
"""

from __future__ import annotations

from pathlib import Path
from typing import final

from .discovery import program_in
from .surroundings import Surroundings

#: The folder of the scenario benchmarks, below the checkout and below the tree.
K_BENCHMARKS = Path("applications") / "benchmarks"

#: The scenarios that are one program, each with the options its tree needs of `sr`.
K_PROGRAM_SCENARIOS = {"cluster_transfer": "--distributed"}


@final
class ProgramBench:
    """Runs sr_<scenario> once, with the options as they are given.

    Args:
        surroundings: What the run prints through and runs the program with.
        tree: The built tree the program is in.
        environment: The environment it runs under.
        scenario: A name of K_PROGRAM_SCENARIOS.
    """

    def __init__(self, surroundings: Surroundings, tree: Path, environment: dict[str, str],
                 scenario: str) -> None:
        """Keep the parts; run nothing yet."""
        self._ws = surroundings
        self._tree = tree
        self._environment = environment
        self._scenario = scenario

    def run(self, options: list[str]) -> int:
        """Run the program and return its exit code; 1 when the tree does not hold it."""
        name = f"sr_{self._scenario}"
        program = program_in(self._tree / K_BENCHMARKS / self._scenario, name)
        if program is None:
            needed = K_PROGRAM_SCENARIOS[self._scenario]
            self._ws.console.error(
                f"{name} is not in {self._tree.name}/. Run `sr build --type release {needed}`, "
                f"then `sr bench {self._scenario} {needed}`.")
            return 1
        self._ws.console.info(f"Executing: {program.name}")
        return self._ws.runner.run([str(program), *options], self._ws.root, self._environment)
