# compiler_choice.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Settles the C++ compiler of a build and its sanitizer flags, or says why there is none.

See cli/README.md.
"""

from __future__ import annotations

import shutil
from pathlib import Path

from sushicore.proc import CommandRunner

from ..config import PROFILE, Config
from .surroundings import Surroundings


def build_compiler(ws: Surroundings, cfg: Config, force: bool, env: dict[str, str],
                   asan: bool) -> str | None:
    """Return the C++ compiler of this build, or None after printing why there is none.

    The library packages are built with the same compiler, so it is settled before they are.
    Windows checks that the toolchain's compiler is installed; Linux looks for it on the PATH
    of *env*.
    """
    if cfg.is_windows:
        cxx = cfg.resolved_compiler(ws.root)
        failed = check_windows_compiler(ws.console, ws.runner, cfg, cxx, env) != 0
        return None if failed else cxx
    return resolve_compiler(ws.console, cfg, ws.root, force, env, asan=asan)


def resolve_compiler(console, cfg: Config, root: Path, force: bool,
                     env: dict[str, str] | None = None, asan: bool = False) -> str | None:
    """Resolve the C++ compiler of a Linux build, validating availability.

    It is the toolchain's, or the one a setting or the build above names. If it is missing the
    build stops with guidance — unless ``force`` is set, in which case it falls back to clang++
    (which CMake then treats as the 'intel-llvm' toolchain).

    Availability is checked against the snapshotted build ``env`` PATH, not just
    the parent process PATH: a compiler such as ``icpx`` only appears after the
    toolchain's script is sourced (which ``load_build_env`` does).

    An ASan build takes the first compiler the toolchain names as a substitute for
    its own, and its own compiler when it names none.

    Returns the compiler, or None to signal the caller to abort.
    """
    search_path = (env or {}).get("PATH")
    cxx = cfg.resolved_compiler(root)

    if asan:
        substitutes = cfg.sycl_toolchain().sanitizer_substitutes(cfg.toolchain_search(root))
        if substitutes:
            console.info(f"ASan: using '{substitutes[0][1]}' in place of '{cxx}'.")
            return substitutes[0][1]

    if shutil.which(cxx, path=search_path) is not None:
        return cxx

    if not force:
        console.error(
            f"Toolchain '{cfg.toolchain}' needs '{cxx}', which is not on PATH.\n"
            f"  - install it, or\n"
            f"  - switch toolchain with `sr toolchain <{'|'.join(cfg.registry.names())}>`, or\n"
            f"  - re-run with --force to fall back to clang++.")
        return None

    if shutil.which("clang++", path=search_path) is not None:
        console.warn(f"--force: '{cxx}' not found; falling back to clang++ "
                     f"(builds as the 'intel-llvm' toolchain).")
        return "clang++"

    console.error(f"--force: neither '{cxx}' nor clang++ found on PATH.")
    return None


def check_windows_compiler(console, runner: CommandRunner, cfg: Config, cxx: str,
                           env: dict[str, str]) -> int:
    """Fail early (with guidance) if *cxx*, the toolchain's compiler, is not installed.

    Without this, an unresolved compiler (e.g. selecting the adaptivecpp toolchain
    before acpp is built) surfaces only as a cryptic 'is not a full path' CMake
    error several lines into configure.
    """
    if Path(cxx).is_file() or runner.resolve_exe(cxx, env) != cxx:
        return 0
    toolchain = cfg.sycl_toolchain()
    hint = (f"{toolchain.missing_compiler} Install it with "
            f"`{toolchain.install_advice(PROFILE.program)}`, or choose another toolchain with "
            f"`sr toolchain`.")
    console.error(
        f"Toolchain '{cfg.toolchain}' compiler '{cxx}' was not found.\n  - {hint}")
    return 1


def check_sanitizer_runtime(console, cfg: Config, root: Path) -> int:
    """Fail early if the selected intel/llvm bundle ships no AddressSanitizer runtime.

    An intel/llvm bundle can carry the compiler and no compiler-rt at all, in
    which case `lib/clang/<n>/` holds headers and nothing else. Configure then
    dies inside CMake's compiler probe on a missing
    `clang_rt.asan_dynamic_runtime_thunk.lib`, which reads as a broken build
    rather than as "this bundle cannot sanitize" — and the fix is to point at a
    bundle that can, not to change anything in the tree.

    :param console: Receives the error line.
    :param cfg: Loaded CLI configuration.
    :param root: The checkout.
    :return: 0 when a runtime is present or the check does not apply, 1 otherwise.
    """
    toolchain = cfg.sycl_toolchain()
    if not cfg.is_windows or not toolchain.uses_llvm_bundle:
        return 0

    bundle = cfg.bundled_llvm_root(root)
    if bundle is None:
        return 0  # the compiler check above owns the "no bundle at all" case

    if any((bundle / "lib" / "clang").glob("*/lib/**/clang_rt.asan*")):
        return 0

    console.error(
        f"The intel/llvm bundle at {bundle} ships no AddressSanitizer runtime "
        f"(no clang_rt.asan* under lib/clang/*/lib).\n"
        f"  - an ASan build cannot link against it, and this is a property of the "
        f"bundle, not of the project.\n"
        f"  - install a bundle that carries compiler-rt with "
        f"`{toolchain.install_advice(PROFILE.program)}`, or point "
        f"llvm_root in cli/config.local.toml at one that does.")
    return 1


def sanitizer_flags(cfg: Config, root: Path, cxx: str) -> str:
    """Return the AddressSanitizer flags of the toolchain *cxx* belongs to.

    A substitute or a pinned compiler takes the flags of its own toolchain.
    """
    toolchain = cfg.registry.of_compiler(cxx, cfg.sycl_toolchain())
    return toolchain.sanitizer_flags(cfg.toolchain_search(root))


def on_build_path(compiler: str, env: dict[str, str]) -> str:
    """Return *compiler* as the PATH of *env* finds it, or unchanged when that PATH lacks it.

    sushicore probes the compiler of a library package from this process, whose PATH need not
    hold what setvars added to *env*, so a bare name is handed over as its full path.
    """
    return shutil.which(compiler, path=env.get("PATH")) or compiler
