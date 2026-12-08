/**************************************************************************/
/* test_part_delivery.cpp                                                 */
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
 * @file test_part_delivery.cpp
 * @brief Tests deliver_part_records(): one part observation and one launch latency per part.
 * @see tests/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/device_profile/dispatch_observation.hpp>
#include <SushiRuntime/partition_session/part_delivery.hpp>
#include <SushiRuntime/partition_session/profile_store.hpp>
#include <SushiRuntime/report/clock_pairing.hpp>
#include <SushiRuntime/task/part_record.hpp>

#include <SushiRuntime/device_profile/profile_fold.hpp>
#include <SushiRuntime/partition_session/partition_session.hpp>

#include "support/fake_profile_probe.hpp"
#include "support/partition_problem_builder.hpp"
#include "rebalancing_parts.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;
using SushiRuntime::Internal::Graph::PartRecord;

namespace
{
    /** @brief Returns the record of a part on @p device of @p operations that started 2 ms after its submit and ran 5 ms. */
    PartRecord part_on(std::uint32_t device, std::uint64_t operations)
    {
        PartRecord record;
        record.device_index = device;
        record.kind = OperationKinds::K_GENERIC;
        record.operations = operations;
        record.submit_ns = 1'000'000;
        record.start_ns = 3'000'000;
        record.end_ns = 8'000'000;
        return record;
    }

    /** @brief Returns a pairing whose event clock reads the steady clock as is, for each of @p count devices. */
    std::vector<DeviceClock> identity_clocks(std::uint32_t count)
    {
        std::vector<DeviceClock> clocks;
        for (std::uint32_t device = 0; device < count; ++device)
            clocks.push_back(DeviceClock{device, ClockPairing{0, 0, 0}});
        return clocks;
    }

    /** @brief Tests that N part records give N part observations with their costs and N launch latencies. */
    TEST(Small_PartDelivery, EachPartGivesOnePartObservationWithItsCostAndOneLaunchLatency)
    {
        ProfileStore store(nullptr);
        DeviceKeyTable devices;
        devices.by_index = {host_key(1), host_key(2)};
        const std::vector<PartRecord> records = {part_on(0, 300), part_on(1, 700)};

        const std::vector<DispatchObservation> observed =
            deliver_part_records(records, identity_clocks(2), devices, store);

        ASSERT_EQ(observed.size(), 2U);
        EXPECT_TRUE(observed[0].is_part);
        EXPECT_TRUE(observed[1].is_part);
        EXPECT_EQ(observed[0].device, host_key(1));
        EXPECT_EQ(observed[1].device, host_key(2));
        EXPECT_EQ(observed[0].cost.operations, 300U);
        EXPECT_EQ(observed[1].cost.operations, 700U);
        EXPECT_DOUBLE_EQ(observed[0].seconds, 0.005);
        EXPECT_DOUBLE_EQ(store.launch_seconds(host_key(1)), 0.002);
        EXPECT_DOUBLE_EQ(store.launch_seconds(host_key(2)), 0.002);
    }

    /** @brief Tests that a part whose device ran no paired dispatch gives its observation and no launch latency. */
    TEST(Small_PartDelivery, APartWithoutAClockPairingGivesNoLaunchLatency)
    {
        ProfileStore store(nullptr);
        DeviceKeyTable devices;
        devices.by_index = {host_key(1)};

        const std::vector<DispatchObservation> observed = deliver_part_records({part_on(0, 300)}, {}, devices, store);

        EXPECT_EQ(observed.size(), 1U);
        EXPECT_DOUBLE_EQ(store.launch_seconds(host_key(1)), 0.0);
    }

    /** @brief Returns one node of 1200 operations that writes 1200 bytes, more than one pool holds, cut along 12. */
    PartitionProblem wide_node()
    {
        PartitionProblem problem;
        add_devices(problem, 2);
        PartitionNode node;
        node.cost.operations = 1200;
        node.reads.push_back(add_buffer(problem, 100));
        node.writes.push_back(add_buffer(problem, 1200));
        problem.nodes.push_back(node);
        problem.nodes[0].split = sliced_split(problem, 0, 0, 12);
        return problem;
    }

    /** @brief Returns the length of the part the answer of @p session places on @p device, or 0 when none. */
    std::uint64_t share_of(const PartitionSession& session, const DeviceKey& device)
    {
        for (const PlannedSplitPart& part : session.answer().value().splits.at(0).parts)
            if (part.executor == PlannedExecutor(LocalDevice{device}))
                return part.part.end - part.part.begin;
        return 0;
    }

    /** @brief Tests that part times delivered through a session move the next plan's shares away from a slow device. */
    TEST(Small_PartDelivery, PartTimesThroughTheSessionShrinkTheSlowDevicesShareInTheNextPlan)
    {
        const std::shared_ptr<ProfileStore> store = speed_store({1.0, 1.0});
        PartitionSession session = live_session(store, 2);
        ASSERT_TRUE(session.partition(wide_node()).has_value());
        const std::uint64_t before = share_of(session, host_key(2));
        ASSERT_GT(before, 0U);
        NodeCost cost;
        cost.operations = 600;
        const std::optional<double> modelled = store->dispatch_seconds(host_key(1), cost);
        ASSERT_TRUE(modelled.has_value());
        const std::uint64_t at_model = static_cast<std::uint64_t>(*modelled * 1.0e9);
        std::vector<PartRecord> records;
        for (std::size_t sample = 0; sample < K_MINIMUM_FOLD_SAMPLES; ++sample)
        {
            PartRecord fast = part_on(0, 600);
            fast.end_ns = fast.start_ns + at_model;
            PartRecord slow = part_on(1, 600);
            slow.end_ns = slow.start_ns + 5 * at_model;
            records.push_back(fast);
            records.push_back(slow);
        }
        DeviceKeyTable devices;
        devices.by_index = {host_key(1), host_key(2)};

        const std::vector<DispatchObservation> observed =
            deliver_part_records(records, identity_clocks(2), devices, *store);
        ASSERT_TRUE(session.measure(session.problem_hash(), 1, 5.0 * K_MINIMUM_FOLD_SAMPLES * *modelled, observed));
        static_cast<void>(session.rebalance());

        EXPECT_LT(share_of(session, host_key(2)), before);
    }
} // namespace
