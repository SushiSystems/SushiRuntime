# sycl_toolchain.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Declares what `sr` asks of a SYCL toolchain, one class of this folder per toolchain.

See cli/README.md.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING, Protocol

if TYPE_CHECKING:
    from ..config import Config


@dataclass(frozen=True, slots=True)
class SearchFolders:
    """Holds the folders a toolchain needs on the search paths of a build and of a run."""

    programs: tuple[str, ...] = ()
    libraries: tuple[str, ...] = ()


@dataclass(frozen=True, slots=True)
class EnvironmentScript:
    """Holds the shell script that sets a toolchain's environment on Linux, and its arguments."""

    path: Path
    arguments: tuple[str, ...] = ()


class SyclToolchain(Protocol):
    """Answers what a build, a run and `sr toolchain` ask about one SYCL toolchain."""

    @property
    def name(self) -> str:
        """Returns the value of `SR_SYCL_TOOLCHAIN` that selects this toolchain."""

    @property
    def description(self) -> str:
        """Returns the line `sr toolchain` prints about it."""

    @property
    def compilers(self) -> tuple[str, str]:
        """Returns the names of its C and C++ compiler, for a configuration that pins none."""

    @property
    def missing_compiler(self) -> str:
        """Returns the sentence that says which compiler is not installed."""

    @property
    def install_note(self) -> str:
        """Returns what a person should know before installing it, or an empty text."""

    @property
    def uses_llvm_bundle(self) -> bool:
        """Says whether the intel/llvm bundle's clang++ compiles the host code."""

    def windows_compiler(self, cfg: Config) -> str:
        """Returns the C++ compiler of a Windows build, a bare name when none is configured."""

    def is_installed(self, cfg: Config) -> bool:
        """Says whether the files of the toolchain are there."""

    def install_advice(self, program: str) -> str:
        """Returns what installs it: a command of *program*, or the setting that names one."""

    def search_folders(self, cfg: Config) -> SearchFolders:
        """Returns the folders its compiler and its run-time libraries are found in."""

    def environment_script(self, cfg: Config) -> EnvironmentScript | None:
        """Returns the script a Linux build sources first, or None when it needs none."""

    def sanitizer_flags(self, cfg: Config) -> str:
        """Returns the AddressSanitizer flags its C++ compiler takes."""

    def sanitizer_substitutes(self, cfg: Config, search_path: str | None) \
            -> tuple[tuple[str, str], ...]:
        """Returns the C and C++ compilers a sanitizer build takes before its own, best first."""

    def definitions(self, cfg: Config) -> tuple[str, ...]:
        """Returns the `-D` arguments only this toolchain gives CMake."""


def setup_command(program: str, name: str) -> str:
    """Returns the command of *program* that installs the toolchain *name*."""
    return f"{program} setup --toolchain {name}"
