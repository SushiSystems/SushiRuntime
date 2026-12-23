/**************************************************************************/
/* test_transfer_case.cpp                                                 */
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
 * @file test_transfer_case.cpp
 * @brief Tests that a case of the cluster_transfer benchmark times tasks a worker ran.
 * @see tests/applications/benchmarks/cluster_transfer/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <memory>
#include <utility>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>

#include "increment_kernel.hpp"
#include "support/runtime_environment.hpp"
#include "transfer_case.hpp"

using namespace ClusterTransfer;
using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Counts the floats of each buffer: more than one chunk of the wire. */
    constexpr std::size_t K_ELEMENTS = 100000;

    /** @brief Bounds the wait for the worker. */
    constexpr std::chrono::seconds K_WAIT{5};
} // namespace

/** @brief Holds a master and one worker on a runtime of its own, joined in this process. */
class Medium_ClusterTransferCase : public TestSupport::RuntimeTest
{
    protected:
        /** @brief Attaches the master with a policy that sends every task out. */
        void SetUp() override
        {
            ClusterOptions options;
            options.policy = std::make_shared<LeastLoadedOffloadPolicy>(0);
            Result<Cluster> attached = Cluster::attach(
                runtime(), InProcessTransport::make_master(fabric_), std::move(options));
            ASSERT_TRUE(attached.has_value());
            cluster_ = std::make_unique<Cluster>(std::move(*attached));
        }

        /** @brief Starts the worker and waits until the master knows it. */
        [[nodiscard]] bool start_worker()
        {
            auto kernels = make_sushi<KernelRegistry>();
            register_kernels(*kernels);
            worker_ = std::make_unique<WorkerAgent>(
                worker_runtime(), InProcessTransport::make_worker(fabric_), std::move(kernels));
            return worker_->start().is_ok() && cluster_->wait_for_workers(1, K_WAIT);
        }

        /** @brief Returns the program's second runtime, which the worker runs on. */
        [[nodiscard]] static Runtime& worker_runtime()
        {
            TestSupport::RuntimeShape shape;
            shape.instance = 1;
            return TestSupport::RuntimeEnvironment::runtime(shape);
        }

        InProcessFabric fabric_;
        std::unique_ptr<Cluster> cluster_;
        std::unique_ptr<WorkerAgent> worker_;
};

/** @brief Tests that a case with a new input each time has one time per timed sample. */
TEST_F(Medium_ClusterTransferCase, ANewInputTravelsForEachSample)
{
    ASSERT_TRUE(start_worker());
    TransferCase transfer(runtime(), *cluster_, K_ELEMENTS, Residency::Device);
    const std::uint64_t chunks_before = cluster_->statistics().chunks_sent;

    const CaseResult result = transfer.run(Traffic::BothWays, 1, 2);

    EXPECT_EQ(result.failure, "");
    EXPECT_EQ(result.milliseconds.size(), 2u);
    // One run before the samples and three samples pull two chunks each.
    EXPECT_EQ(cluster_->statistics().chunks_sent - chunks_before, 8u);
}

/** @brief Tests that a case that keeps its input sends it to the worker once. */
TEST_F(Medium_ClusterTransferCase, AKeptInputTravelsOnce)
{
    ASSERT_TRUE(start_worker());
    TransferCase transfer(runtime(), *cluster_, K_ELEMENTS, Residency::Device);
    const std::uint64_t chunks_before = cluster_->statistics().chunks_sent;

    const CaseResult result = transfer.run(Traffic::OutputOnly, 1, 2);

    EXPECT_EQ(result.failure, "");
    EXPECT_EQ(result.milliseconds.size(), 2u);
    EXPECT_EQ(cluster_->statistics().chunks_sent - chunks_before, 2u);
}

/** @brief Tests that a task the master runs itself gives the case no time. */
TEST_F(Medium_ClusterTransferCase, ATaskTheMasterRanItselfFailsTheCase)
{
    TransferCase transfer(runtime(), *cluster_, K_ELEMENTS, Residency::Device);

    const CaseResult result = transfer.run(Traffic::BothWays, 0, 1);

    EXPECT_NE(result.failure, "");
}
