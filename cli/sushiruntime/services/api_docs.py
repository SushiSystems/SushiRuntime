# api_docs.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Builds the API reference with Doxygen.
"""

from __future__ import annotations

from pathlib import Path

from ..env import load_build_env
from .build_trees import K_DEFAULT_TYPE, build_tree
from .surroundings import Surroundings

_API_SITE_DIR = Path("build") / "docs" / "api-site"

_DOXYGEN_HINT = (
    "  - Windows: winget install DimitriVanHeesch.Doxygen"
    "  (or: choco install doxygen.install)\n"
    "  - Linux:   apt-get install -y doxygen graphviz\n"
    "  - macOS:   brew install doxygen graphviz\n"
    "  - or set doxygen_exe in config.local.toml to an existing doxygen binary.")


def docs(surroundings: Surroundings | None = None) -> int:
    """Builds the API reference with Doxygen and returns its exit code."""
    ws = surroundings or Surroundings()
    ws.console.header("Doxygen Generation")
    root = ws.root
    cfg = ws.cfg
    env = load_build_env(cfg, root, build_tree(root, K_DEFAULT_TYPE, toolchain=cfg.toolchain))
    doxyfile = root / ".config" / "doxygen" / "Doxyfile"
    (root / _API_SITE_DIR).mkdir(parents=True, exist_ok=True)
    return ws.driver.doxygen(cfg, doxyfile, root, env, install_hint=_DOXYGEN_HINT)
