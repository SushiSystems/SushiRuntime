# build_trees.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Names the build tree of each build type, feature and toolchain.

See cli/README.md.
"""

from __future__ import annotations

import enum
from pathlib import Path

from sushicore.build_purpose import Purpose, PurposeSwitch
from sushicore.build_tree import K_DEFAULT_BUILD_TYPE
from sushicore.provision.config import K_DEFAULT_TOOLCHAIN
from sushicore.tree_catalog import TreeCatalog, TreeKind
from sushicore.tree_name import TreeName
from sushicore.tree_variants import TreeFeature, TreeVariants


class BuildType(str, enum.Enum):
    """What a tree is built for."""

    release = "release"
    debug = "debug"
    relwithdebinfo = "relwithdebinfo"
    asan = "asan"
    tsan = "tsan"


#: The build type of `sr build`, `test` and `run` when none is named.
K_DEFAULT_TYPE = BuildType(K_DEFAULT_BUILD_TYPE.lower())

#: The build type of `sr bench`: a benchmark measures the build that ships.
K_BENCH_TYPE = BuildType.release

#: The build type of `sr package`: what is given away is optimised.
K_PACKAGE_TYPE = BuildType.release

#: How CMake hears that a build is given away. No library below holds a kernel, so none follows it.
K_PURPOSE_SWITCH = PurposeSwitch("SR_ANY_MACHINE")

#: The word of the tree built with the distributed layer.
K_DISTRIBUTED_WORD = "distributed"

#: The features a tree can be built with; each gives the tree a name of its own.
K_TREE_VARIANTS = TreeVariants((TreeFeature(K_DISTRIBUTED_WORD, "SR_ENABLE_DISTRIBUTED"),
                                K_PURPOSE_SWITCH.feature))

#: What the tree of each build type is built as.
K_TREE_KIND = {
    BuildType.debug: TreeKind("Debug"),
    BuildType.release: TreeKind("Release"),
    BuildType.relwithdebinfo: TreeKind("RelWithDebInfo"),
    BuildType.asan: TreeKind("Release", "asan"),  # ASan stays Release; flags injected manually
    BuildType.tsan: TreeKind("RelWithDebInfo", "tsan"),  # TSan needs the symbols to name a race
}

#: The CMake build type of each build type.
K_CMAKE_BUILD_TYPE = {build_type: kind.build_type for build_type, kind in K_TREE_KIND.items()}

#: The kinds of tree `sr build` makes, from which `sr clean` selects.
K_TREE_CATALOG = TreeCatalog({build_type.value: (kind,) for build_type, kind in K_TREE_KIND.items()},
                             variants=K_TREE_VARIANTS)


def tree_features(distributed: bool, purpose: Purpose = Purpose.THIS_MACHINE) -> tuple[str, ...]:
    """Returns the words of the features a command asked for."""
    words = (K_DISTRIBUTED_WORD,) if distributed else ()
    return (*words, *K_PURPOSE_SWITCH.words(purpose))


def build_tree(root: Path, build_type: BuildType, requested: str | None = None,
               distributed: bool = False, toolchain: str = K_DEFAULT_TOOLCHAIN,
               purpose: Purpose = Purpose.THIS_MACHINE) -> Path:
    """Return the tree of *build_type*: *requested* below *root* when given, else its own.

    The tree is `build/<toolchain>-<type>` with the words of its flags behind it: the sanitizer,
    `distributed` for the distributed layer and `any-machine` for that *purpose*, such as
    `build/sushisycl-release-distributed` and `build/intel-llvm-relwithdebinfo-tsan`.
    """
    if requested:
        return root / requested
    kind = K_TREE_KIND[build_type]
    name = TreeName(toolchain, kind.build_type, kind.sanitizer, tree_features(distributed, purpose))
    return name.directory(root)


def build_command(build_type: BuildType, distributed: bool = False,
                  purpose: Purpose = Purpose.THIS_MACHINE) -> str:
    """Returns the command that makes the tree :func:`build_tree` names for these three."""
    return " ".join(["sr build", "--type", build_type.value,
                     *K_TREE_VARIANTS.build_flags(tree_features(distributed, purpose))])


def clean_command(build_type: BuildType, distributed: bool, toolchain: str,
                  purpose: Purpose = Purpose.THIS_MACHINE) -> str:
    """Returns the command that removes the tree :func:`build_tree` names for these four."""
    return " ".join(["sr clean", "--type", build_type.value, "--toolchain", toolchain,
                     *K_TREE_VARIANTS.clean_flags(tree_features(distributed, purpose)), "--yes"])


def thread_sanitizer_applies(is_windows: bool, build_type: BuildType) -> bool:
    """Report whether cmake/Sanitizers.cmake wires ThreadSanitizer into this build.

    Mirrors that file's `if(NOT (MSVC OR (WIN32 AND Clang)))` guard: every Windows
    toolchain this CLI configures is either MSVC or the Clang-based intel/llvm
    driver, so the guard excludes Windows outright regardless of toolchain. Elsewhere
    only `--type tsan` sets the option; no other build type implies it.
    """
    if is_windows:
        return False
    return build_type == BuildType.tsan
