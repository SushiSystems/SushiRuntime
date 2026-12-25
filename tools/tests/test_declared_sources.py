# test_declared_sources.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests how tools/layering/declared_sources.py reads a build file given as text."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from layering.declared_sources import Declaration, parse_declarations  # noqa: E402

K_TEST_SIZE = "small"
K_ROOT = Path("repository")
K_FOLDER = K_ROOT / "tests" / "area"


def _read(text: str) -> list[Declaration]:
    """Returns the declarations of a build file with the given text in K_FOLDER."""
    return parse_declarations(K_FOLDER / "CMakeLists.txt", K_ROOT, text, lambda path: path)


class ParseDeclarationsTest(unittest.TestCase):
    """Covers the words a declaring call may give its lists."""

    def test_reads_the_value_a_variable_has_at_the_call(self) -> None:
        """Takes the last set() before the call, and the line of the word inside it."""
        declaration, = _read(
            "set(device old.cpp)\n"
            "set(device\n    first.cpp\n    second.cpp)\n"
            "sushiruntime_apply_sycl(program SOURCES host.cpp ${device} DEVICE_SOURCES ${device})\n"
            "set(device late.cpp)\n")
        self.assertEqual([entry.path.name for entry in declaration.sources],
                         ["host.cpp", "first.cpp", "second.cpp"])
        self.assertEqual([(entry.path.name, entry.line) for entry in declaration.device_sources],
                         [("first.cpp", 3), ("second.cpp", 4)])

    def test_reads_a_folder_kept_in_a_variable(self) -> None:
        """Resolves a source and an include folder below the project's root."""
        declaration, = _read(
            'set(program "${PROJECT_SOURCE_DIR}/applications/program")\n'
            'sushiruntime_add_test_program(NAME tests SOURCES "${program}/unit.cpp"\n'
            '    "${CMAKE_CURRENT_SOURCE_DIR}/test_unit.cpp")\n'
            'target_include_directories(tests PRIVATE "${program}")\n')
        self.assertEqual([entry.path for entry in declaration.sources],
                         [K_ROOT / "applications/program/unit.cpp", K_FOLDER / "test_unit.cpp"])
        self.assertEqual(declaration.include_folders, (K_ROOT / "applications/program",))

    def test_leaves_out_what_the_file_does_not_set(self) -> None:
        """Skips a variable of another file, and a call that a comment holds."""
        declaration, = _read(
            "# sushiruntime_apply_sycl(old SOURCES old.cpp)\n"
            "sushiruntime_apply_sycl(program SOURCES ${ELSEWHERE} ${ELSEWHERE}/unit.cpp own.cpp)\n")
        self.assertEqual([entry.path.name for entry in declaration.sources], ["own.cpp"])


if __name__ == "__main__":
    unittest.main()
