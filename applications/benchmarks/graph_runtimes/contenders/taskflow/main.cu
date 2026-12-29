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
 * @brief Runs Taskflow's side of the graph runtime comparison: tf::cudaGraph.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#include <string>
#include <utility>
#include <vector>

#include <taskflow/taskflow.hpp>

#include "benchmark_driver.hpp"
#include "contender_catalog.hpp"
#include "cuda_device_name.cuh"
#include "handed_runner.cuh"
#include "program_runners.cuh"
#include "taskflow_graph_backend.cuh"

/** @brief Measures the rows the command line selects and appends them to the result file. */
int main(int argc, char** argv)
{
    using namespace GraphRuntimes;
    const std::string version = "Taskflow " + std::to_string(TF_VERSION / 100000) + "." +
                                std::to_string(TF_VERSION / 100 % 1000) + "." +
                                std::to_string(TF_VERSION % 100);
    std::vector<ContenderPath> paths;
    paths.push_back(
        {"graph",
         &make_step_runner<TaskflowGraphBackend>,
         {{RebuildVariant::Rebuild,
           &make_rebuild_runner<TaskflowGraphBackend, RebuildVariant::Rebuild>},
          {RebuildVariant::Handed, &make_handed_runner<TaskflowGraphBackend>}}});
    ContenderCatalog catalog("taskflow", version, std::move(paths), &cuda_device_name);
    const std::vector<std::string> arguments(argv + 1, argv + argc);
    return run_benchmark("taskflow_graph_runtimes", arguments, catalog);
}
