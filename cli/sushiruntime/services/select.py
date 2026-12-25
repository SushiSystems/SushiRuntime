# select.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""SYCL toolchain selection (`sr toolchain`).

Persists the chosen toolchain into config.local.toml so every later build picks
it up. The choice flows to CMake as -DSR_SYCL_TOOLCHAIN at configure time.

See cli/README.md.
"""

from __future__ import annotations

from rich.table import Table

from .. import console
from ..config import TOOLCHAINS, load_config, set_toolchain
from ..toolchains import K_TOOLCHAINS, toolchain_named
from .install_hint import toolchain_install_command


def show() -> int:
    """Print a table of toolchains: which is active, which are installed, how to get the rest."""
    cfg = load_config()
    console.header("SYCL Toolchains")

    table = Table(show_header=True, header_style=console.accent)
    table.add_column("", width=3, justify="center")          # active marker
    table.add_column("Toolchain", style="bold")
    table.add_column("Status")
    table.add_column("Description", style="muted")
    table.add_column("Install with", style="cmd")

    for toolchain in K_TOOLCHAINS:
        active = toolchain.name == cfg.toolchain
        installed = toolchain.is_installed(cfg)
        status = "[success]installed[/success]" if installed else "[warn]not installed[/warn]"
        get_it = "" if installed else toolchain_install_command(toolchain.name)
        table.add_row(
            "[success]→[/success]" if active else "",
            toolchain.name,
            status,
            toolchain.description,
            get_it,
        )

    console.console.print(table)
    console.info(f"Active: [bold]{cfg.toolchain}[/bold]  "
                 f"(switch with [cmd]sr toolchain <name>[/cmd])")
    if not toolchain_named(cfg.toolchain).is_installed(cfg):
        console.warn(f"The active toolchain '{cfg.toolchain}' is not installed yet — "
                     f"run [cmd]{toolchain_install_command(cfg.toolchain)}[/cmd] to install it.")
    return 0


def select(toolchain: str) -> int:
    """Persist the chosen toolchain, warning clearly if it is not installed."""
    toolchain = toolchain.strip().lower()
    if toolchain not in TOOLCHAINS:
        console.error(f"Unknown toolchain '{toolchain}'. "
                      f"Choose one of: {', '.join(TOOLCHAINS)}.")
        return 1

    cfg = load_config()
    path = set_toolchain(toolchain)
    console.success(f"Toolchain set to '{toolchain}'.")
    console.console.print(f"[muted]{path}[/muted]")

    selected = toolchain_named(toolchain)
    if not selected.is_installed(cfg):
        # The warning names the exact profile that installs the missing toolchain.
        hint = toolchain_install_command(toolchain)
        console.warn(
            f"'{toolchain}' is not installed yet. Builds will fail until you install it:\n"
            f"    [cmd]{hint}[/cmd]"
        )
        if selected.install_note:
            console.info(selected.install_note)
    else:
        console.info("Run [cmd]sr build --clean[/cmd] to reconfigure with the new toolchain.")
    return 0
