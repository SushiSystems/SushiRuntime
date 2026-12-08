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
 * @brief Tests that PartitionSessions plans over the executors a LinkedExecutorSource lists only while sharing is on.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <memory>
#include <utility>
#include <vector>

#include <SushiRuntime/partition_session/linked_executor_source.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>

#include "rebalancing_parts.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Lists one device of worker 4 behind a measured link. */
    class OneWorkerDevice final : public LinkedExecutorSource
    {
        public:
            [[nodiscard]] std::vector<PartitionDevice> linked_executors() const override
            {
                PartitionDevice device;
                device.executor = PlannedExecutor(WorkerDevice{4, DeviceKey{}});
                device.pool = 0x80000400U;
                device.link = std::make_shared<const MeasuredLink>(0.0, 1.0e9);
                return {device};
            }
    };

    TEST(Small_LinkedExecutorSource, SharingOffPlansOverLocalDevicesOnlyAndSharingOnAddsTheWorker)
    {
        PartitionSessions sessions(registry_parts({1.0, 1.0}));
        sessions.set_linked_executors(std::make_shared<const OneWorkerDevice>());

        sessions.set_sharing(WorkSharing::Off);
        const std::vector<PartitionDevice> off = sessions.planning_devices();
        for (const PartitionDevice& device : off)
            EXPECT_EQ(device.executor.worker(), nullptr);

        sessions.set_sharing(WorkSharing::Time);
        const std::vector<PartitionDevice> on = sessions.planning_devices();
        ASSERT_EQ(on.size(), off.size() + 1);
        ASSERT_NE(on.back().executor.worker(), nullptr);
        EXPECT_EQ(on.back().executor.worker()->worker, 4u);
    }
} // namespace
