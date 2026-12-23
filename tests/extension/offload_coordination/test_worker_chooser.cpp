/**************************************************************************/
/* test_worker_chooser.cpp                                                */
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
 * @file test_worker_chooser.cpp
 * @brief Tests what a WorkerOffer tells a chooser about its worker.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstdint>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/offload_coordination/worker_chooser.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names an operation the worker of a test has a kernel for. */
    constexpr OperationID K_KNOWN{101};

    /** @brief Names an operation it has no kernel for. */
    constexpr OperationID K_UNKNOWN{202};

    /** @brief Returns the offer of a worker that runs @p inflight of its @p max_jobs tasks. */
    [[nodiscard]] WorkerOffer busy_offer(std::uint32_t inflight, std::uint32_t max_jobs)
    {
        WorkerOffer offer;
        offer.load.inflight = inflight;
        offer.max_jobs = max_jobs;
        return offer;
    }
} // namespace

/** @brief Tests that a worker below its job limit has room for one more. */
TEST(Small_WorkerOffer, AWorkerBelowItsLimitHasRoom)
{
    EXPECT_TRUE(busy_offer(1, 2).has_room());
}

/** @brief Tests that a worker at its job limit has no room. */
TEST(Small_WorkerOffer, AWorkerAtItsLimitHasNoRoom)
{
    EXPECT_FALSE(busy_offer(2, 2).has_room());
}

/** @brief Tests that a worker that takes no job at a time never has room. */
TEST(Small_WorkerOffer, AWorkerThatTakesNoJobHasNoRoom)
{
    EXPECT_FALSE(busy_offer(0, 0).has_room());
}

/** @brief Tests that a worker runs the operations it listed and no other. */
TEST(Small_WorkerOffer, AWorkerRunsTheOperationsItListed)
{
    const std::array<OperationID, 1> operations = {K_KNOWN};
    WorkerOffer offer;
    offer.operations = span<const OperationID>(operations.data(), operations.size());

    EXPECT_TRUE(offer.runs(K_KNOWN));
    EXPECT_FALSE(offer.runs(K_UNKNOWN));
}
