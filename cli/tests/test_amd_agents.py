# test_amd_agents.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that the AMD GPUs a ROCm toolkit reports become the devices a build compiles for.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

import pytest
from cmake_runs import run_script

pytestmark = pytest.mark.medium

K_GPU_DIR = Path(__file__).resolve().parents[2] / "cmake" / "gpu"

#: Two cards and the GPU of a processor, as hipInfo of ROCm 10.1 prints them.
K_HIPINFO = """\
--------------------------------------------------------------------------------
device#                           0
Name:                             AMD Radeon RX 7900 XTX
isIntegrated:                     0
gcnArchName:                      gfx1100
peers:
non-peers:                        device#1 device#2

device#                           1
Name:                             AMD Radeon RX 7900 XT
isIntegrated:                     0
gcnArchName:                      gfx1100
non-peers:                        device#0 device#2

device#                           2
Name:                             AMD Radeon(TM) Graphics
isIntegrated:                     1
gcnArchName:                      gfx1036
non-peers:                        device#0 device#1
"""

#: The processor, its GPU and a card, as rocminfo prints them.
K_ROCMINFO = """\
==========
HSA Agents
==========
*******
Agent 1
*******
  Name:                    AMD Ryzen 7 7840U w/ Radeon 780M Graphics
  Memory Properties:
*******
Agent 2
*******
  Name:                    gfx1103
  Marketing Name:          AMD Radeon 780M
  Memory Properties:       APU
  ISA Info:
    ISA 1
      Name:                    amdgcn-amd-amdhsa--gfx1103
*******
Agent 3
*******
  Name:                    gfx90a
  Marketing Name:          AMD Instinct MI210
  Memory Properties:
  ISA Info:
    ISA 1
      Name:                    amdgcn-amd-amdhsa--gfx90a:sramecc+:xnack-
"""

K_ENUMERATOR = "gfx000\ngfx1030\ngfx1030\ngfx90a\n"


def _answers(folder: Path, body: str) -> dict[str, str]:
    """Runs *body* after AmdAgents.cmake and returns the NAME=value lines it prints."""
    script = folder / "probe.cmake"
    script.write_text(f'include("{(K_GPU_DIR / "AmdAgents.cmake").as_posix()}")\n{body}',
                      encoding="utf-8")
    result = run_script(script)
    assert result.returncode == 0, result.stderr
    pairs = (line.removeprefix("-- ").partition("=") for line in result.stdout.splitlines())
    return {name: value for name, _, value in pairs}


@pytest.mark.parametrize("tool, report, cards, integrated", [
    ("hipInfo", K_HIPINFO, "gfx1100", "gfx1036"),
    ("rocminfo", K_ROCMINFO, "gfx90a", "gfx1103"),
    ("rocm_agent_enumerator", K_ENUMERATOR, "gfx1030;gfx90a", ""),
    ("hipInfo", "", "", ""),
], ids=["hipInfo", "rocminfo", "enumerator", "nothing"])
def test_a_report_tells_the_cards_from_the_gpu_of_a_processor(tmp_path, tool, report, cards,
                                                              integrated):
    """Each distinct ISA is one device, and the processor itself is none."""
    (tmp_path / "report.txt").write_text(report, encoding="utf-8")

    values = _answers(tmp_path, (
        f'file(READ "{(tmp_path / "report.txt").as_posix()}" report)\n'
        f'sushiruntime_gpu_parse_{tool}(cards integrated "${{report}}")\n'
        'message(STATUS "cards=${cards}")\n'
        'message(STATUS "integrated=${integrated}")\n'))

    assert (values["cards"], values["integrated"]) == (cards, integrated)


#: Reports a fixed set of GPUs in place of a toolkit, and prints what gpu/Rocm.cmake declares.
K_CHOICE = """\
include("{gpu}/GpuBackend.cmake")
function(sushi_sycl_takes_driver_options out)
    set(${{out}} FALSE PARENT_SCOPE)
endfunction()
function(sushi_sycl_takes_device out device)
    set(${{out}} TRUE PARENT_SCOPE)
endfunction()
function(sushiruntime_gpu_read_amd_agents out_cards out_integrated toolkit_root)
    set(${{out_cards}} "{cards}" PARENT_SCOPE)
    set(${{out_integrated}} "gfx1036" PARENT_SCOPE)
endfunction()
set(SR_GPU_DEVICES "")
set(SR_GPU_BACKEND_EXPLICIT {named})
set(SR_GPU_SKIP_INTEGRATED {skip})
set(SR_GPU_HAS_DISCRETE {beside_nvidia})
set(SR_GPU_BACKEND_DECLINED FALSE)
include("{gpu}/Rocm.cmake")
message(STATUS "devices=${{SR_GPU_DEVICES}}")
message(STATUS "declined=${{SR_GPU_BACKEND_DECLINED}}")
"""


@pytest.mark.parametrize("cards, beside_nvidia, named, skip, devices", [
    ("", False, False, True, "amd_gpu_gfx1036"),
    ("", True, False, True, ""),
    ("gfx1100", False, False, True, "amd_gpu_gfx1100"),
    ("gfx1100", False, False, False, "amd_gpu_gfx1100;amd_gpu_gfx1036"),
    ("gfx1100", True, True, True, "amd_gpu_gfx1100;amd_gpu_gfx1036"),
], ids=["alone", "beside_an_nvidia_card", "beside_an_amd_card", "not_skipped", "rocm_named"])
def test_the_gpu_of_a_processor_is_compiled_for_where_no_card_is(tmp_path, cards, beside_nvidia,
                                                                 named, skip, devices):
    """It is the machine's display adapter beside a card, and its only GPU without one."""
    values = _answers(tmp_path, K_CHOICE.format(
        gpu=K_GPU_DIR.as_posix(), cards=cards, beside_nvidia=beside_nvidia, named=named,
        skip=skip))

    assert values["devices"] == devices
    assert values["declined"] == ("FALSE" if devices else "TRUE")


def test_the_toolkit_rocm_path_names_is_taken_on_every_system(tmp_path):
    """sushicore installs one release and names it, on Windows as on Linux."""
    toolkit = tmp_path / "rocm" / "10.1.0"
    header = toolkit / "include" / "hip" / "hip_runtime.h"
    header.parent.mkdir(parents=True)
    header.write_text("", encoding="utf-8")

    values = _answers(tmp_path, (
        f'include("{(K_GPU_DIR / "locate" / "RocmToolkit.cmake").as_posix()}")\n'
        f'set(ENV{{ROCM_PATH}} "{toolkit.as_posix()}")\n'
        "sushiruntime_gpu_locate_rocm_toolkit(root searched)\n"
        'message(STATUS "root=${root}")\n'))

    assert values["root"] == toolkit.as_posix()
