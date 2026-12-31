# Notices

SushiRuntime is Copyright (c) 2026-present Mustafa Garip & Sushi Systems and licensed under the Apache
License 2.0; see `LICENSE`. The material below keeps its own licence.

No third-party source is vendored in this repository and no file is ported from third-party
code. Every component below is fetched or installed at build time.

## Third-party components

| Component | Where | Source | Version | Licence |
| --- | --- | --- | --- | --- |
| hwloc | Linked by the runtime; `cmake/Dependencies.cmake`, `[hwloc]` in `cli/sushistack.deps.toml` | https://github.com/open-mpi/hwloc | Not pinned here; vcpkg port 2.11.2 was read | BSD-3-Clause; read from the vcpkg port's `copyright` file |
| GoogleTest | Tests only, not installed; `find_package(GTest)` in `cmake/SushiRuntimeTests.cmake` | https://github.com/google/googletest | Not pinned here; vcpkg port 1.17.0 was read | BSD-3-Clause, Copyright 2008 Google Inc.; read from the vcpkg port's `copyright` file |
| SushiSYCL | The default compiler driver and SYCL runtime; `[sushisycl]` in `cli/sushistack.deps.toml` | https://github.com/SushiSystems/SushiSYCL | v0.1.0, which sushicore pins | Apache License 2.0, from its `LICENSE` |
| intel/llvm SYCL toolchain | Compiler and SYCL runtime; `[intel-llvm]` in `cli/sushistack.deps.toml`, `.config/docker/Dockerfile` | https://github.com/intel/llvm | v7.2.1, which sushicore pins; `.config/docker/Dockerfile` pins `nightly-2026-06-12` | Apache-2.0 WITH LLVM-exception; read from `sycl/LICENSE.TXT` on the upstream `sycl` branch |
| Unified Runtime | Loaded by the SYCL runtime; ships inside the intel/llvm bundle | https://github.com/intel/llvm, `unified-runtime/` | That of the bundle | Apache-2.0 WITH LLVM-exception; read from `unified-runtime/LICENSE.TXT` at commit `d5f649b7` |
| AdaptiveCpp | Secondary SYCL toolchain; `[adaptivecpp]` in `cli/sushistack.deps.toml`, `.config/docker/Dockerfile` | https://github.com/AdaptiveCpp/AdaptiveCpp | v24.10.0 | BSD-2-Clause, Copyright The AdaptiveCpp Contributors; read from upstream `LICENSE` at the tag |
| Intel OpenCL CPU runtime (`intel-oneapi-runtime-opencl`) | Installed in every Docker image; `.config/docker/Dockerfile` | https://apt.repos.intel.com/oneapi | Not pinned | Intel's end user licence; unverified |
| Intel OpenCL CPU runtime (`intel-opencl-rt`, `intel-cmplr-lic-rt`) | Downloaded from PyPI by `sr setup` on a machine whose processor has no OpenCL driver, for `intel-llvm` or for a oneAPI installed before, and not redistributed; `[intel-opencl-rt]` and `[intel-cmplr-lic-rt]` in `cli/sushistack.deps.toml` | https://pypi.org/project/intel-opencl-rt/ | 2026.3.0 | Intel End User License Agreement for Developer Tools; read from the PyPI metadata |
| oneTBB and the Thread Composability Manager (`tbb`, `tcmlib`) | Downloaded with the row above, which needs them, and not redistributed; `[tbb]` and `[tcmlib]` in `cli/sushistack.deps.toml` | https://pypi.org/project/tbb/, https://pypi.org/project/tcmlib/ | 2023.3.0, 1.7.0 | Intel Simplified Software License; read from the PyPI metadata |
| Intel oneAPI DPC++ compiler (`intel-oneapi-compiler-dpcpp-cpp`) | One of four SYCL toolchains, off by default in the image (`WITH_ONEAPI`); `[oneapi]` in `cli/sushistack.deps.toml`, `.config/docker/Dockerfile` | https://apt.repos.intel.com/oneapi | Not pinned | Intel's end user licence; unverified |
| NVIDIA CUDA toolkit | Optional GPU backend; `[cuda]` in `cli/sushistack.deps.toml`, base image in `.config/docker/Dockerfile` | https://developer.nvidia.com/cuda-toolkit | Image `nvidia/cuda:12.4.1-devel-ubuntu22.04` | NVIDIA's end user licence; unverified |
| NVIDIA's `ptxas`, libdevice and `cuda.h` (`cuda_nvcc`, `cuda_cudart`) | Downloaded by `sr setup` for `sushisycl` on a machine that compiles for an NVIDIA GPU, and not redistributed; sushicore pins both archives | https://developer.download.nvidia.com/compute/cuda/redist/ | 12.9.86, 12.9.79 | NVIDIA's end user licence, which `sr setup` asks for; unverified |
| Kokkos | The graph runtime comparison's contenders only, not linked by the runtime or installed; `applications/benchmarks/graph_runtimes/contenders/` | https://github.com/kokkos/kokkos | Commit `b037a50` (5.3.99) | Apache-2.0 WITH LLVM-exception; read from the checkout's `LICENSE` |
| Taskflow | The graph runtime comparison's contenders only, header-only, not installed; `applications/benchmarks/graph_runtimes/contenders/` | https://github.com/taskflow/taskflow | Commit `4d760c4` (4.1.0) | MIT, Copyright 2018-2026 Dr. Tsung-Wei Huang; read from the checkout's `LICENSE` |
| typer | `sr` command line; `cli/pyproject.toml` | https://pypi.org/project/typer/ | `>=0.12`; 0.26.7 was read | MIT; read from the installed package metadata |
| rich | `sr` command line; `cli/pyproject.toml` | https://pypi.org/project/rich/ | `>=13.0`; 15.0.0 was read | MIT; read from the installed package metadata |
| sushicore | `sr` command line; `cli/pyproject.toml` | https://github.com/SushiSystems/SushiCore | `>=0.34.0` | Apache-2.0; read from the installed package metadata |

The Python packages those three pull in were not read.

## Redistributed binaries

`cmake/SushiRuntimeInstall.cmake` stages these Windows libraries into the install tree under the
component `sushiruntime_redist`. The default install does not carry them.

| Binary | Component | Comes from | Licence |
| --- | --- | --- | --- |
| `hwloc-15.dll` | hwloc | vcpkg `hwloc` | BSD-3-Clause |
| `sushisycl.dll`, `sushisycl_backend_*.dll`, in a build with `sushisycl` | SushiSYCL | The SushiSYCL package | Apache License 2.0 |
| `sycl.dll`, `sycl<N>.dll` | intel/llvm SYCL runtime | The intel/llvm bundle, beside the compiler | Apache-2.0 WITH LLVM-exception |
| `ur_loader.dll`, `ur_adapter_opencl.dll`, `ur_adapter_level_zero.dll`, `ur_adapter_level_zero_v2.dll`, `ur_win_proxy_loader.dll` | Unified Runtime | The intel/llvm bundle, beside the compiler | Apache-2.0 WITH LLVM-exception |

Whether these binaries may be redistributed is still open. The intel/llvm bundle ships no
licence or redistribution file, the licences above were read from the upstream source and not
from the bundle, and what the bundle's binaries link in was not examined. No archive that holds
the `sushiruntime_redist` component leaves the machine until that is settled, and such an
archive must carry the licence texts of the three components.

## Earlier versions

The repository is private. The tags `v0.2.0` (`8f190c1`) and `v0.3.0` (`3218aa8`) carry the
Apache License 2.0 as `docs/LICENSE`; `v0.3.0` is also a release on the private GitHub
repository, with no assets. The commits from `0597255` (2026-09-19) up to the licence change
carried the Apache License 2.0 with LLVM exceptions and were never tagged. Anyone who received
one of those states holds it under the licence it carried. The tag `v0.4.0` and the commits after it up to the move to Apache carry the PolyForm Noncommercial
License 1.0.0 as `LICENSE`; from 2026-11-06 on, those states are also licensed under the Apache
License 2.0, and the commits from that date carry it as `LICENSE`.
