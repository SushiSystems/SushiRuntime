# declared_sources.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Reads which sources, device sources and include folders a build file gives its targets."""

from __future__ import annotations

import re
from collections.abc import Callable, Iterator, Mapping
from dataclasses import dataclass
from pathlib import Path

from sushicore.tools.repo_settings import K_MODULE_FUNCTION

# Declaring functions, each with the folder its source paths are relative to, below its build file.
K_DECLARING_CALLS = {
    K_MODULE_FUNCTION: "source",
    "sushiruntime_add_module_tests": "",
    "sushiruntime_add_test_program": "",
    "sushiruntime_add_example": "",
    "sushiruntime_apply_sycl": "",
    "add_cluster_transfer_program": "",
}
K_SOURCE_LISTS = ("SOURCES", "BENCHMARK_SOURCES")
K_DEVICE_LIST = "DEVICE_SOURCES"
K_CMAKE_COMMENT = re.compile(r"#[^\n]*")
K_CMAKE_KEYWORD = re.compile(r"[A-Z][A-Z_]*")
K_CMAKE_TOKEN = re.compile(r"[^\s()]+")
K_CMAKE_SET = re.compile(r"\bset\s*\(\s*(\w+)\s+([^)]*)\)")
K_CMAKE_INCLUDES = re.compile(r"\btarget_include_directories\s*\(([^)]*)\)")
K_CMAKE_REFERENCE = re.compile(r"\$\{(\w+)\}")


@dataclass(frozen=True, slots=True)
class Entry:
    """Holds one source a declaring call names, with its line in the build file."""

    path: Path
    build_file: Path
    line: int


@dataclass(frozen=True, slots=True)
class Declaration:
    """Holds the sources, the device sources and the include folders of one declaring call."""

    sources: tuple[Entry, ...]
    device_sources: tuple[Entry, ...]
    include_folders: tuple[Path, ...] = ()


def _value(code: str, name: str, before: int) -> tuple[int, int] | None:
    """Returns where the value of the last set() of a variable lies, None without one."""
    spans = [match.span(2) for match in K_CMAKE_SET.finditer(code, 0, before)
             if match.group(1) == name]
    return spans[-1] if spans else None


def _words(code: str, start: int, end: int) -> Iterator[tuple[str, int]]:
    """Yields each word of a call and its place, a variable the file sets as the words of its value."""
    for token in K_CMAKE_TOKEN.finditer(code, start, end):
        reference = K_CMAKE_REFERENCE.fullmatch(token.group(0))
        value = None if reference is None else _value(code, reference.group(1), start)
        if value is None:
            yield _joined(token.group(0).strip('"'), code, start), token.start()
        else:
            yield from _words(code, *value)


def _joined(word: str, code: str, before: int) -> str:
    """Returns a word with each variable inside it replaced by its value, where that is one word."""
    def replaced(match: re.Match[str]) -> str:
        value = _value(code, match.group(1), before)
        words = [] if value is None else list(_words(code, *value))
        return words[0][0] if len(words) == 1 else match.group(0)
    return K_CMAKE_REFERENCE.sub(replaced, word)


def _located(word: str, base: Path, folders: Mapping[str, Path]) -> Path | None:
    """Returns the path a word names below base or below a folder variable, None for any other variable."""
    for name, folder in folders.items():
        prefix = f"${{{name}}}"
        if word.startswith(prefix):
            word, base = word[len(prefix):].lstrip("/"), folder
    return None if "$" in word else base / word


def parse_declarations(
    build_file: Path, root: Path, text: str, canonical: Callable[[Path], Path]
) -> list[Declaration]:
    """Returns every declaring call of a build file's text, with what it lists.

    The include folders are those the file gives any target. The canonical function gives each
    path the form the caller compares it by.
    """
    code = K_CMAKE_COMMENT.sub(lambda match: " " * len(match.group(0)), text)
    folders = {"CMAKE_CURRENT_SOURCE_DIR": build_file.parent, "PROJECT_SOURCE_DIR": root}
    includes = tuple(
        canonical(path)
        for call in K_CMAKE_INCLUDES.finditer(code)
        for word, _ in _words(code, *call.span(1))
        if word.startswith("$") and (path := _located(word, root, folders)) is not None
    )
    declarations: list[Declaration] = []
    for function, folder in K_DECLARING_CALLS.items():
        base = build_file.parent / folder if folder else build_file.parent
        for call in re.finditer(rf"\b{re.escape(function)}\s*\(([^)]*)\)", code):
            lists: dict[str, list[Entry]] = {name: [] for name in (*K_SOURCE_LISTS, K_DEVICE_LIST)}
            keyword = ""
            for word, place in _words(code, *call.span(1)):
                if K_CMAKE_KEYWORD.fullmatch(word):
                    keyword = word
                    continue
                if keyword not in lists or not word.endswith(".cpp"):
                    continue
                path = _located(word, base, folders)
                if path is not None:
                    line = code.count("\n", 0, place) + 1
                    lists[keyword].append(Entry(canonical(path), build_file, line))
            sources = tuple(entry for name in K_SOURCE_LISTS for entry in lists[name])
            declarations.append(Declaration(sources, tuple(lists[K_DEVICE_LIST]), includes))
    return declarations
