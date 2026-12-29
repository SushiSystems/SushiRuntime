/**************************************************************************/
/* main.cu                                                                */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file main.cu
 * @brief Runs raw CUDA's side of the graph runtime comparison: one stream, and explicit graphs.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#include <string>
#include <utility>
#include <vector>

#include <cuda_runtime.h>

#include "benchmark_driver.hpp"
#include "contender_catalog.hpp"
#include "cuda_device_name.cuh"
#include "cuda_graph_backend.cuh"
#include "cuda_idle_ends_backend.cuh"
#include "cuda_stream_backend.cuh"
#include "handed_runner.cuh"
#include "program_runners.cuh"

namespace
{
    /** @brief Names the CUDA runtime's version, such as "CUDA runtime 12.6". */
    std::string runtime_version()
    {
        int version = 0;
        if (cudaRuntimeGetVersion(&version) != cudaSuccess)
            return "CUDA runtime unknown";
        return "CUDA runtime " + std::to_string(version / 1000) + "." +
               std::to_string(version % 1000 / 10);
    }
} // namespace

/** @brief Measures the rows the command line selects and appends them to the result file. */
int main(int argc, char** argv)
{
    using namespace GraphRuntimes;
    std::vector<ContenderPath> paths;
    paths.push_back({"stream", &make_step_runner<CudaStreamBackend>, {}});
    paths.push_back(
        {"graph",
         &make_step_runner<CudaGraphBackend>,
         {{RebuildVariant::Reuse, &make_rebuild_runner<CudaGraphBackend, RebuildVariant::Reuse>},
          {RebuildVariant::Update,
           &make_rebuild_runner<CudaGraphBackend, RebuildVariant::Update>},
          {RebuildVariant::Rebuild,
           &make_rebuild_runner<CudaGraphBackend, RebuildVariant::Rebuild>},
          {RebuildVariant::Handed, &make_handed_runner<CudaGraphBackend>}}});
    paths.push_back({"graph_idle_ends", &make_step_runner<CudaIdleEndsBackend>, {}});
    ContenderCatalog catalog("raw_cuda", runtime_version(), std::move(paths), &cuda_device_name);
    const std::vector<std::string> arguments(argv + 1, argv + argc);
    return run_benchmark("raw_cuda_graph_runtimes", arguments, catalog);
}
