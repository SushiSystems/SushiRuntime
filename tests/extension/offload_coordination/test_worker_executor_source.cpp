/**************************************************************************/
/* test_worker_executor_source.cpp                                        */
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
 * @file test_worker_executor_source.cpp
 * @brief Tests that WorkerExecutorSource lists nothing over a directory with no worker.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <vector>

#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    TEST(Small_WorkerExecutorSource, ADirectoryWithNoWorkerListsNoExecutor)
    {
        const std::vector<std::uint8_t> secret(32, 1);
        const WorkerDirectory directory(span<const std::uint8_t>(secret.data(), secret.size()),
                                        std::make_shared<LeastLoadedOffloadPolicy>(512));
        const WorkerExecutorSource source(directory);
        EXPECT_TRUE(source.linked_executors().empty());
    }
} // namespace
