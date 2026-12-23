/**************************************************************************/
/* test_linked_executor_source.cpp                                        */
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
 * @file test_linked_executor_source.cpp
 * @brief Tests how PartitionSessions reads a LinkedExecutorSource: its executors, its generation and the sharing switch.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <SushiRuntime/partition_session/linked_executor_source.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/partition_session/planning_executors.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>

#include "rebalancing_parts.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Lists one device of worker 4 behind a measured link, or none, under generation 7. */
    class OneWorkerDevice final : public LinkedExecutorSource
    {
        public:
            /** @brief Builds a source whose worker is there or gone. */
            explicit OneWorkerDevice(bool is_there = true) noexcept : is_there_(is_there)
            {

            }

            [[nodiscard]] std::vector<PartitionDevice> linked_executors() const override
            {
                if (!is_there_)
                    return {};
                PartitionDevice device;
                device.executor = PlannedExecutor(WorkerDevice{4, DeviceKey{}});
                device.pool = 0x80000400U;
                device.link = std::make_shared<const MeasuredLink>(0.0, 1.0e9);
                return {device};
            }

            [[nodiscard]] bool knows(GlobalHandle) const override
            {
                return true;
            }

            [[nodiscard]] std::uint64_t generation() const noexcept override
            {
                return 7;
            }

        private:
            /// @brief Whether the worker is listed.
            bool is_there_;
    };

    TEST(Small_LinkedExecutorSource, SharingOffPlansOverLocalDevicesOnlyAndSharingOnAddsTheWorker)
    {
        PartitionSessions sessions(registry_parts({1.0, 1.0}));
        sessions.set_linked_executors(std::make_shared<const OneWorkerDevice>());

        sessions.set_sharing(WorkSharing::Off);
        const PlanningExecutors off = sessions.planning_executors();
        EXPECT_EQ(off.linked, nullptr);
        for (const PartitionDevice& device : off.devices)
            EXPECT_EQ(device.executor.worker(), nullptr);

        sessions.set_sharing(WorkSharing::Time);
        const PlanningExecutors on = sessions.planning_executors();
        EXPECT_NE(on.linked, nullptr);
        ASSERT_EQ(on.devices.size(), off.devices.size() + 1);
        ASSERT_NE(on.devices.back().executor.worker(), nullptr);
        EXPECT_EQ(on.devices.back().executor.worker()->worker, 4u);
    }

    /** @brief Tests that the generation is the source's while sharing is on, and zero without sharing or a source. */
    TEST(Small_LinkedExecutorSource, TheGenerationIsTheSourcesOnlyWhileSharingIsOn)
    {
        PartitionSessions sessions(registry_parts({1.0, 1.0}));
        sessions.set_sharing(WorkSharing::Time);
        EXPECT_EQ(sessions.linked_generation(), 0u);

        sessions.set_linked_executors(std::make_shared<const OneWorkerDevice>());
        EXPECT_EQ(sessions.linked_generation(), 7u);
        EXPECT_EQ(sessions.planning_executors().linked_generation, 7u);

        sessions.set_sharing(WorkSharing::Off);
        EXPECT_EQ(sessions.linked_generation(), 0u);
        EXPECT_EQ(sessions.planning_executors().linked_generation, 0u);
    }

    /** @brief Tests that a source with no executor leaves the plan without one and still gives its generation. */
    TEST(Small_LinkedExecutorSource, ASourceThatListsNothingLeavesThePlanWithoutOne)
    {
        PartitionSessions sessions(registry_parts({1.0, 1.0}));
        sessions.set_sharing(WorkSharing::Time);
        sessions.set_linked_executors(std::make_shared<const OneWorkerDevice>(false));

        const PlanningExecutors executors = sessions.planning_executors();

        EXPECT_EQ(executors.linked, nullptr);
        EXPECT_EQ(executors.linked_generation, 7u);
        EXPECT_EQ(executors.devices.size(), sessions.devices().size());
    }
} // namespace
