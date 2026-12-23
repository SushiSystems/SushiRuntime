/**************************************************************************/
/* worker.cpp                                                             */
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
 * @file worker.cpp
 * @brief Runs the worker process of the cluster_transfer benchmark.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_main.hpp>

#include "increment_kernel.hpp"

/** @brief Serves the master named on the command line and returns run_worker()'s exit code. */
int main(int argc, char** argv)
{
    auto kernels = SushiRuntime::make_sushi<SushiRuntime::Distributed::KernelRegistry>();
    ClusterTransfer::register_kernels(*kernels);
    return SushiRuntime::Distributed::run_worker(argc, argv, kernels);
}
