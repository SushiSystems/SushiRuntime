/**************************************************************************/
/* test_cache_budget.cpp                                                  */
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
 * @file test_cache_budget.cpp
 * @brief Tests plan_cache_budget() and CacheBudget: what each memory space gives, asked for or not.
 * @see tests/extension/dispatch_executor/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/dispatch_executor/cache_budget.hpp>

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/task/handle_location.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Holds a host with more memory than any case asks for. */
    constexpr std::uint64_t K_LARGE_HOST = 1ull << 40;

    /** @brief Returns the budget planned for devices of these sizes. */
    CacheBudget plan(std::uint64_t requested, const std::vector<std::uint64_t>& devices,
                     std::uint64_t host = K_LARGE_HOST)
    {
        return plan_cache_budget(requested,
                                 span<const std::uint64_t>(devices.data(), devices.size()), host);
    }
} // namespace

/**
 * @brief Tests that with no request each device gives half its memory and the total is their sum.
 */
TEST(Small_CacheBudget, WithNoRequestEachDeviceGivesHalfItsMemory)
{
    const CacheBudget budget = plan(0, {800, 200});

    EXPECT_EQ(budget.device_bytes, (std::vector<std::uint64_t>{400, 100}));
    EXPECT_EQ(budget.total_bytes, 500u);
}

/** @brief Tests that a device of unknown size gives the fixed amount for it. */
TEST(Small_CacheBudget, ADeviceThatReportsNoSizeGivesTheFixedAmount)
{
    const CacheBudget budget = plan(0, {0});

    EXPECT_EQ(budget.device_bytes, std::vector<std::uint64_t>{K_UNSIZED_DEVICE_CACHE_BYTES});
    EXPECT_EQ(budget.total_bytes, K_UNSIZED_DEVICE_CACHE_BYTES);
}

/** @brief Tests that a request is the total, and any one device may hold all of it. */
TEST(Small_CacheBudget, ARequestIsTheTotalAndEveryDeviceMayHoldAllOfIt)
{
    const CacheBudget budget = plan(300, {800, 200});

    EXPECT_EQ(budget.total_bytes, 300u);
    EXPECT_EQ(budget.device_bytes, (std::vector<std::uint64_t>{300, 300}));
}

/** @brief Tests that host memory, which is pinned, gives no more than half of itself. */
TEST(Small_CacheBudget, HostMemoryGivesAtMostHalfOfItself)
{
    EXPECT_EQ(plan(0, {800}, 600).host_bytes, 300u);
    EXPECT_EQ(plan(0, {800}, 6000).host_bytes, 400u) << "the host's share passed the total";
}

/** @brief Tests that a host whose size is not known may hold the whole total. */
TEST(Small_CacheBudget, AHostOfUnknownSizeMayHoldTheTotal)
{
    EXPECT_EQ(plan(300, {800}, 0).host_bytes, 300u);
}

/** @brief Tests that a memory space answers its own share, and a device not named none. */
TEST(Small_CacheBudget, ASpaceAnswersItsOwnShare)
{
    CacheBudget budget;
    budget.total_bytes = 60;
    budget.host_bytes = 10;
    budget.device_bytes = {20, 30};

    EXPECT_EQ(budget.in_space(Internal::Graph::host_memory_space()), 10u);
    EXPECT_EQ(budget.in_space(Internal::Graph::device_memory_space(1)), 30u);
    EXPECT_EQ(budget.in_space(Internal::Graph::device_memory_space(2)), 0u);
}
