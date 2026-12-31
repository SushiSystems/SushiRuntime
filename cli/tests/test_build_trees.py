# test_build_trees.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that Debug is the default tree of every command and that a build runs behind the memory
gate."""

from __future__ import annotations

import os
from pathlib import Path

import pytest
from sushicore.build_purpose import Purpose
from typer.testing import CliRunner

from sushiruntime import cli
from sushiruntime.config import Config
from sushiruntime.services import build, cmake_arguments, packaging, testing
from sushiruntime.services.build_trees import BuildType, build_tree

pytestmark = pytest.mark.medium


def _words(rig) -> list[str]:
    """Returns every word of every command the rig recorded, in order."""
    return [word for command in rig.runner.commands for word in command.argv]


def _executable(folder: Path, name: str) -> None:
    """Writes an empty executable called *name* into *folder*."""
    folder.mkdir(parents=True, exist_ok=True)
    program = folder / (name + (".exe" if os.name == "nt" else ""))
    program.write_text("", encoding="utf-8")
    program.chmod(0o755)


def _configured_tree(rig, name: str) -> Path:
    """Makes a configured tree below the rig checkout and returns it."""
    tree = rig.root / "build" / name
    tree.mkdir(parents=True)
    (tree / "CMakeCache.txt").write_text("", encoding="utf-8")
    return tree


@pytest.mark.parametrize("command, folder", [
    (["build"], "intel-llvm-debug"),
    (["build", "--type", "release"], "intel-llvm-release"),
    (["build", "--type", "release", "--runs-on", "any-machine"], "intel-llvm-release-any-machine"),
])
def test_the_build_command_defaults_to_debug(command, folder, rig):
    """`sr build` configures and compiles the Debug tree unless another type is named."""
    built = rig()
    assert CliRunner().invoke(cli.app, command, obj=built.surroundings).exit_code == 0
    assert str(built.root / "build" / folder) in built.shown[0]
    assert str(built.root / "build" / folder) in built.shown[1]


@pytest.mark.parametrize("command, folder", [
    (["test"], "intel-llvm-debug"),
    (["run"], "intel-llvm-debug"),
    (["bench"], "intel-llvm-release"),
    (["package"], "intel-llvm-release-any-machine"),
    (["package", "--runs-on", "this-machine"], "intel-llvm-release"),
    (["test", "--runs-on", "any-machine"], "intel-llvm-debug-any-machine"),
])
def test_each_tree_command_finds_the_tree_of_its_purpose(command, folder, rig):
    """`sr test` and `sr run` find the Debug tree, `sr bench` the Release one, `sr package` what is
    given away."""
    built = rig()
    tree = _configured_tree(built, folder)
    _executable(tree, "sr_surface_tests")
    _executable(tree / "tests", "sr_api_benchmarks")
    assert CliRunner().invoke(cli.app, command, obj=built.surroundings).exit_code == 0
    assert any(str(tree) in word for word in _words(built))


@pytest.mark.parametrize("flag", [["--asan"], ["--type", "asan"]])
def test_asan_selects_the_sanitizer_tree_in_the_tree_commands(flag, rig):
    """`--asan` and `--type asan` name the same tree."""
    built = rig()
    tree = _configured_tree(built, "intel-llvm-release-asan")
    assert CliRunner().invoke(cli.app, ["test", *flag], obj=built.surroundings).exit_code == 0
    assert str(tree) in built.argv(0)


def test_a_build_configures_and_compiles_in_the_tree_of_its_type(rig):
    """The configure and the compile both name build/intel-llvm-release for a Release build."""
    built = rig()
    assert build.build(BuildType.release, surroundings=built.surroundings) == 0
    tree = str(built.root / "build" / "intel-llvm-release")
    assert tree in built.shown[0]
    assert built.shown[1][1:3] == ["--build", tree]


def test_the_packages_get_the_compiler_the_build_path_finds(rig):
    """A compiler found on the build PATH reaches the package resolver as its full path."""
    built = rig()
    assert build.build(BuildType.release, surroundings=built.surroundings) == 0
    assert Path(built.packages.asked[0]["compiler"]).parent == Path(
        os.environ["PATH"].split(os.pathsep)[0])


def test_a_tree_of_another_build_type_is_refused(rig):
    """Configuring Release into a tree cached as Debug stops before cmake runs."""
    built = rig()
    tree = built.root / "build" / "x"
    tree.mkdir(parents=True)
    (tree / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Debug\n", encoding="utf-8")
    assert build.build(BuildType.release, build_dir="build/x",
                       surroundings=built.surroundings) == 1
    assert built.runner.commands == []
    assert len(built.console.texts("error")) == 1
    assert "Debug tree" in built.console.texts("error")[0]


def test_a_tree_of_another_generator_is_refused_and_kept(rig):
    """A build never removes a tree: another generator stops it, the tree stays, `sr clean` is named."""
    built = rig()
    tree = built.root / "build" / "intel-llvm-debug"
    tree.mkdir(parents=True)
    (tree / "CMakeCache.txt").write_text("CMAKE_GENERATOR:INTERNAL=Another Generator\n",
                                         encoding="utf-8")
    (tree / "object.o").write_text("", encoding="utf-8")

    assert build.build(BuildType.debug, surroundings=built.surroundings) == 1

    assert "`sr clean`" in built.console.texts("error")[0]
    assert built.runner.commands == []
    assert (tree / "object.o").is_file()


def test_a_configure_keeps_the_files_of_the_tree_it_configures_again(rig):
    """A tree with no stamp is configured in place: the objects it holds stay."""
    built = rig()
    tree = _configured_tree(built, "intel-llvm-debug")
    (tree / "object.o").write_text("", encoding="utf-8")

    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0

    assert (tree / "object.o").is_file()


def test_another_compiler_configures_the_tree_again(rig, tmp_path):
    """The tree kept the first compiler when a newer bundle or the build above named another."""
    built = rig()
    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0
    (built.root / "build" / "intel-llvm-debug" / "build.ninja").write_text("", encoding="utf-8")
    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0
    _executable(tmp_path / "newer", "clang++")
    other = next((tmp_path / "newer").iterdir())
    handed = rig(cfg=Config(platform="linux", generator="Ninja", cxx="clang++",
                            toolchain="intel-llvm", stack_cxx=str(other)))

    assert build.build(BuildType.debug, surroundings=handed.surroundings) == 0

    assert len(built.shown) == 3
    assert f"-DCMAKE_CXX_COMPILER={other}" in handed.shown[0]


def _sushisycl(rig, folder: Path):
    """Returns surroundings whose settings choose the SushiSYCL installed in *folder*."""
    package = folder / "lib" / "cmake" / "SushiSYCL"
    package.mkdir(parents=True)
    (package / "SushiSYCLConfig.cmake").write_text("", encoding="utf-8")
    return rig(cfg=Config(platform="linux", generator="Ninja", cxx="clang++",
                          toolchain="sushisycl", sushisycl_root=str(folder)))


def test_the_chosen_toolchain_reaches_cmake_in_a_tree_of_its_own(rig, tmp_path):
    """The configure names the toolchain and the package only it needs."""
    built = _sushisycl(rig, tmp_path / "package")

    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0

    configure = built.shown[0]
    assert str(built.root / "build" / "sushisycl-debug") in configure
    assert "-DSUSHI_SYCL_TOOLCHAIN=sushisycl" in configure
    assert f"-DSushiSYCL_DIR={(tmp_path / 'package').as_posix()}/lib/cmake/SushiSYCL" in configure


@pytest.mark.parametrize("command", [
    lambda surroundings: build.build(BuildType.debug, build_dir="build/x", surroundings=surroundings),
    lambda surroundings: testing.test(None, build_dir="build/x", surroundings=surroundings),
    lambda surroundings: packaging.package(build_dir="build/x", surroundings=surroundings),
], ids=["build", "test", "package"])
def test_a_named_tree_of_another_toolchain_is_refused(rig, tmp_path, command):
    """A build would change every object of it; a test or a package would take another runtime."""
    built = _sushisycl(rig, tmp_path / "package")
    tree = _configured_tree(built, "x")
    (tree / "CMakeCache.txt").write_text("SUSHI_SYCL_TOOLCHAIN:STRING=intel-llvm\n",
                                         encoding="utf-8")

    assert command(built.surroundings) == 1

    assert built.runner.commands == []
    assert "built with the intel-llvm toolchain" in built.console.texts("error")[0]


def test_clean_without_a_filter_names_the_trees_of_every_toolchain(rig):
    """A tree of the toolchain used last week is as large as the one of today."""
    built = rig()
    trees = [_configured_tree(built, name) for name in ("intel-llvm-debug", "sushisycl-debug")]

    assert _clean(built, "--yes").exit_code == 0

    assert not any(tree.exists() for tree in trees)


def test_a_stopped_gate_refuses_the_build(rig):
    """While the gate stop file exists, no configure and no compile starts."""
    built = rig()
    stop = built.root / "build" / "build_gate" / "stop"
    stop.parent.mkdir(parents=True)
    stop.write_text("", encoding="utf-8")
    assert build.build(BuildType.debug, surroundings=built.surroundings) == 1
    assert built.runner.commands == []
    assert "memory gate" in built.console.texts("error")[0]


def test_the_configure_carries_both_launcher_entries(rig):
    """The compile and the link launcher reach the cache through the gate script."""
    built = rig()
    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0
    arguments = built.shown[0]
    compile_entries = [a for a in arguments if a.startswith("-DCMAKE_CXX_COMPILER_LAUNCHER=")]
    link_entries = [a for a in arguments if a.startswith("-DCMAKE_CXX_LINKER_LAUNCHER=")]
    assert len(compile_entries) == 1 and len(link_entries) == 1
    assert "build_gate.py" in compile_entries[0]
    assert compile_entries[0].split("=", 1)[1] == link_entries[0].split("=", 1)[1]


def test_the_tsan_type_asks_for_thread_sanitizer_in_its_own_tree(rig):
    """`--type tsan` configures RelWithDebInfo with the option, in build/intel-llvm-relwithdebinfo-tsan."""
    built = rig()
    assert build.build(BuildType.tsan, surroundings=built.surroundings) == 0
    arguments = built.shown[0]
    assert cmake_arguments.K_THREAD_SANITIZER_OPTION in arguments
    assert "-DCMAKE_BUILD_TYPE=RelWithDebInfo" in arguments
    assert str(built.root / "build" / "intel-llvm-relwithdebinfo-tsan") in built.shown[1]


def test_the_report_is_written_after_the_compile(rig):
    """--report writes build_report.json into the tree and says where."""
    built = rig()
    assert build.build(BuildType.debug, report=True, surroundings=built.surroundings) == 0
    written = built.root / "build" / "intel-llvm-debug" / "build_report.json"
    assert written.is_file()
    assert f"Report: {written}" in built.console.texts("info")


def test_no_report_is_written_without_the_flag(rig):
    """Without --report the log is not summarised and no report file exists."""
    built = rig()
    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0
    assert not (built.root / "build" / "intel-llvm-debug" / "build_report.json").exists()


def _three_trees(built) -> dict[str, Path]:
    """Makes the Debug, Release and ASan trees of the rig checkout, by folder name."""
    return {name: _configured_tree(built, name)
            for name in ("intel-llvm-debug", "intel-llvm-release", "intel-llvm-release-asan")}


def _clean(built, *arguments: str):
    """Runs `sr clean` with *arguments* on the rig checkout."""
    return CliRunner().invoke(cli.app, ["clean", *arguments], obj=built.surroundings)


def test_clean_without_yes_lists_the_trees_and_removes_none(rig):
    """`sr clean` alone exits 2 and every tree stays, so no tree goes by a stray command."""
    built = rig()
    trees = _three_trees(built)

    assert _clean(built).exit_code == 2

    assert all(tree.is_dir() for tree in trees.values())


def test_clean_with_a_type_and_yes_removes_that_tree_only(rig):
    """`sr clean --type debug --yes` removes the Debug tree and leaves the Release and ASan ones."""
    built = rig()
    trees = _three_trees(built)

    assert _clean(built, "--type", "debug", "--yes").exit_code == 0

    assert [name for name, tree in trees.items() if tree.exists()] == [
        "intel-llvm-release", "intel-llvm-release-asan"]


def test_clean_with_type_asan_and_yes_removes_the_asan_tree_only(rig):
    """`sr clean --type asan --yes` removes the ASan tree and no plain tree."""
    built = rig()
    trees = _three_trees(built)

    assert _clean(built, "--type", "asan", "--yes").exit_code == 0

    assert [name for name, tree in trees.items() if tree.exists()] == [
        "intel-llvm-debug", "intel-llvm-release"]


def test_clean_with_yes_alone_removes_every_tree(rig):
    """`sr clean --yes` removes every build tree, the sanitizer one included."""
    built = rig()
    trees = _three_trees(built)

    assert _clean(built, "--yes").exit_code == 0

    assert not any(tree.exists() for tree in trees.values())


def test_build_no_longer_deletes_a_tree(rig):
    """`sr build --clean` is gone: a build never removes the tree it configures."""
    built = rig()
    tree = _configured_tree(built, "intel-llvm-debug")

    result = CliRunner().invoke(cli.app, ["build", "--clean"], obj=built.surroundings)

    assert result.exit_code == 2
    assert tree.is_dir()


@pytest.mark.parametrize("command, folder", [
    (["build", "--distributed"], "intel-llvm-debug-distributed"),
    (["build", "--type", "release", "--distributed"], "intel-llvm-release-distributed"),
    (["build", "--type", "asan", "--distributed"], "intel-llvm-release-asan-distributed"),
])
def test_a_distributed_build_compiles_in_a_tree_of_its_own(command, folder, rig):
    """`--distributed` configures and compiles beside the plain tree, not in it."""
    built = rig()
    assert CliRunner().invoke(cli.app, command, obj=built.surroundings).exit_code == 0
    assert str(built.root / "build" / folder) in built.shown[0]
    assert str(built.root / "build" / folder) in built.shown[1]


@pytest.mark.parametrize("command, folder", [
    (["test", "--distributed"], "intel-llvm-debug-distributed"),
    (["run", "--distributed"], "intel-llvm-debug-distributed"),
    (["bench", "--distributed"], "intel-llvm-release-distributed"),
    (["package", "--distributed"], "intel-llvm-release-distributed-any-machine"),
])
def test_the_distributed_flag_selects_the_distributed_tree(command, folder, rig):
    """Every command that reads a tree finds the distributed one under `--distributed`."""
    built = rig()
    tree = _configured_tree(built, folder)
    _executable(tree, "sr_surface_tests")
    _executable(tree / "tests", "sr_api_benchmarks")
    assert CliRunner().invoke(cli.app, command, obj=built.surroundings).exit_code == 0
    assert any(str(tree) in word for word in _words(built))


def test_a_default_tree_configured_as_distributed_is_refused_and_kept(rig):
    """A plain build stops before cmake runs and names the command that removes the tree."""
    built = rig()
    tree = _configured_tree(built, "intel-llvm-release")
    (tree / "CMakeCache.txt").write_text("SR_ENABLE_DISTRIBUTED:BOOL=ON\n", encoding="utf-8")

    assert build.build(BuildType.release, surroundings=built.surroundings) == 1

    assert built.runner.commands == []
    assert "`sr clean --type release --toolchain intel-llvm --yes`" in built.console.texts("error")[0]
    assert tree.is_dir()


def test_clean_with_the_distributed_flag_removes_the_distributed_tree_only(rig):
    """`sr clean --type release --distributed --yes` leaves the plain Release tree."""
    built = rig()
    plain = _configured_tree(built, "intel-llvm-release")
    distributed = _configured_tree(built, "intel-llvm-release-distributed")

    assert _clean(built, "--type", "release", "--distributed", "--yes").exit_code == 0

    assert plain.is_dir() and not distributed.exists()


def test_a_build_for_any_machine_tells_cmake_and_reads_no_card_of_this_one(rig, monkeypatch):
    """The ISAs a person set for the own cards would replace the list of the toolchain."""
    monkeypatch.setenv("SR_AMD_ARCH", "gfx1036")
    built = rig(cfg=Config(platform="linux", generator="Ninja", cxx="clang++",
                           toolchain="intel-llvm", stack_gpus="nvidia:sm_86"))

    assert build.build(BuildType.release, runs_on=Purpose.ANY_MACHINE,
                       surroundings=built.surroundings) == 0

    assert "-DSR_ANY_MACHINE=ON" in built.shown[0]
    assert not [word for word in built.shown[0] if word.startswith("-DSR_AMD_ARCH=")]
    assert "-DSR_MACHINE_CUDA_ARCH=" in built.shown[0]


def test_the_settings_choose_the_purpose_a_command_leaves_open(rig):
    """The option of one command outranks them."""
    built = rig(cfg=Config(platform="linux", generator="Ninja", cxx="clang++",
                           toolchain="intel-llvm", runs_on="any-machine"))

    assert build.build(BuildType.debug, surroundings=built.surroundings) == 0
    assert build.build(BuildType.debug, runs_on=Purpose.THIS_MACHINE,
                       surroundings=built.surroundings) == 0

    configures = [words for words in built.shown if "-G" in words]
    assert str(built.root / "build" / "intel-llvm-debug-any-machine") in configures[0]
    assert str(built.root / "build" / "intel-llvm-debug") in configures[1]


def test_a_missing_tree_names_the_command_that_builds_it(rig):
    """`sr package` packs the tree for any machine, which a plain `sr build` does not make."""
    built = rig()

    assert packaging.package(surroundings=built.surroundings) == 1

    assert "`sr build --type release --runs-on any-machine`" in built.console.texts("error")[0]


@pytest.mark.parametrize(("flags", "keeps_going"), [((), False), (("--keep-going",), True)])
def test_build_goes_on_after_an_error_only_when_asked(rig, flags, keeps_going):
    """`sr build --keep-going` hands the wish to the compile, and a plain build does not."""
    built = rig()
    tree = _configured_tree(built, "intel-llvm-debug")
    (tree / "CMakeCache.txt").write_text("CMAKE_GENERATOR:INTERNAL=Ninja\n", encoding="utf-8")

    result = CliRunner().invoke(cli.app, ["build", *flags], obj=built.surroundings)

    assert result.exit_code == 0, result.output
    assert (built.shown[-1][-3:] == ["--", "-k", "0"]) is keeps_going


@pytest.mark.parametrize("toolchain, distributed, former", [
    ("intel-llvm", False, "default-debug"),
    ("sushisycl", True, "sushisycl-distributed-debug"),
])
def test_a_tree_configured_under_its_former_name_is_used_on(tmp_path, toolchain, distributed,
                                                            former):
    """A tree of an earlier release keeps its objects and is not made again for its name."""
    tree = tmp_path / "build" / former
    tree.mkdir(parents=True)
    (tree / "CMakeCache.txt").write_text("CMAKE_HOME_DIRECTORY:INTERNAL=x\n", encoding="utf-8")
    assert build_tree(tmp_path, BuildType.debug, distributed=distributed,
                      toolchain=toolchain) == tree
