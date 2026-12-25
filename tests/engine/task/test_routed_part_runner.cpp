/**************************************************************************/
/* test_routed_part_runner.cpp                                            */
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
 * @file test_routed_part_runner.cpp
 * @brief Tests RoutedPartRunner, which hands each part to the runner of its place.
 * @see tests/engine/task/README.md
 * @author Mustafa Garip
 */

#include <cstddef>

#include <gtest/gtest.h>

#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/task/routed_part_runner.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Records the orders it is handed and answers a counted start. */
    class CountingRunner final : public PartRunner
    {
        public:
            [[nodiscard]] Result<void> reaches(const PartExecutor&) const override
            {
                return {};
            }

            [[nodiscard]] Result<PartStart> run(const PartOrder&) override
            {
                ++runs;
                return PartStart::counted();
            }

            [[nodiscard]] Result<sycl::event> join(const PartExecutor&, span<const sycl::event>) override
            {
                ++joins;
                return sycl::event();
            }

            std::size_t runs = 0;  /**< The calls to run(). */
            std::size_t joins = 0; /**< The calls to join(). */
    };

    TEST(Small_RoutedPartRunner, AWorkersPartGoesToTheRemoteRunnerAndALocalPartToTheLocalOne)
    {
        CountingRunner local;
        CountingRunner remote;
        RoutedPartRunner routed(local, &remote);
        PartOrder order;

        order.executor = PartExecutor(WorkerDevice{1, DeviceKey{}});
        ASSERT_TRUE(routed.run(order).has_value());
        order.executor = PartExecutor(LocalQueue{0});
        ASSERT_TRUE(routed.run(order).has_value());

        EXPECT_EQ(remote.runs, 1u);
        EXPECT_EQ(local.runs, 1u);
    }

    TEST(Small_RoutedPartRunner, WithSharingOffNoPartReachesAWorker)
    {
        CountingRunner local;
        RoutedPartRunner routed(local, nullptr);
        PartOrder order;
        order.executor = PartExecutor(WorkerDevice{1, DeviceKey{}});

        EXPECT_FALSE(routed.reaches(order.executor).has_value());
        EXPECT_FALSE(routed.run(order).has_value());
        EXPECT_EQ(local.runs, 0u);
    }
} // namespace
