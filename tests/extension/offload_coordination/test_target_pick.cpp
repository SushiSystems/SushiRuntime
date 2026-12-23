/**************************************************************************/
/* test_target_pick.cpp                                                   */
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
 * @file test_target_pick.cpp
 * @brief Tests which worker and device pick_by_target() finds for the target of a rule.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/placement/placement_rule.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/target_pick.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "support/registered_worker.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the first worker of a test. */
    constexpr PeerID K_FIRST{1};

    /** @brief Names the second worker of a test. */
    constexpr PeerID K_SECOND{2};

    /** @brief Names the operation every worker has a kernel for. */
    constexpr OperationID K_OPERATION{202};

    /** @brief Names an operation no worker has a kernel for. */
    constexpr OperationID K_ABSENT_OPERATION{303};

    /** @brief Holds the memory of each worker's GPU in bytes. */
    constexpr std::uint64_t K_GPU_BYTES = 4096;

    /** @brief Returns the target that names a zone and a GPU. */
    PlacementTarget gpu_in_zone(const char* zone)
    {
        PlacementTarget target;
        target.machine_label = NodeLabel{"zone", zone};
        target.device_kind = DeviceKind::GPU;
        return target;
    }

    /** @brief Picks among workers named "gpu-box" that have a CPU and a GPU, in this order. */
    class Small_TargetPick : public ::testing::Test
    {
        protected:
            /** @brief Registers a "gpu-box" in a zone with @p max_jobs slots. */
            void add_worker(PeerID peer, const char* zone, std::uint32_t max_jobs)
            {
                Wire::WorkerRegistration registration;
                registration.facts.name = "gpu-box";
                registration.facts.labels = {NodeLabel{"zone", zone}};
                registration.facts.devices = {
                    DeviceFacts{DeviceKind::CPU, "Test CPU", K_GPU_BYTES / 2, DeviceKey{}},
                    DeviceFacts{DeviceKind::GPU, "Test GPU", K_GPU_BYTES, DeviceKey{}}};
                registration.operations = {K_OPERATION};
                registration.max_jobs = max_jobs;
                TestSupport::register_worker(directory_, peer, std::move(registration),
                                             std::chrono::steady_clock::time_point());
            }

            /// @brief The workers.
            WorkerDirectory directory_;
    };

    /** @brief Tests that the worker with the label and its device of the kind are found. */
    TEST_F(Small_TargetPick, ATargetFindsTheWorkerWithItsLabelAndTheDeviceOfItsKind)
    {
        add_worker(K_FIRST, "a", 4);
        add_worker(K_SECOND, "b", 4);

        const TargetPick pick = pick_by_target(directory_, gpu_in_zone("b"), K_OPERATION);

        ASSERT_EQ(pick.status, TargetStatus::Picked);
        EXPECT_EQ(pick.worker.value, K_SECOND.value);
        EXPECT_EQ(pick.device_index, 1u);
    }

    /** @brief Tests that among matches with room the lowest id takes the node. */
    TEST_F(Small_TargetPick, TheLowestIdWithRoomTakesTheNode)
    {
        add_worker(K_FIRST, "a", 1);
        add_worker(K_SECOND, "a", 1);

        const TargetPick first = pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION);
        const TargetPick second = pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION);

        ASSERT_EQ(first.status, TargetStatus::Picked);
        EXPECT_EQ(first.worker.value, K_FIRST.value);
        ASSERT_EQ(second.status, TargetStatus::Picked);
        EXPECT_EQ(second.worker.value, K_SECOND.value);
    }

    /** @brief Tests that a target whose every match is full is busy until a slot frees. */
    TEST_F(Small_TargetPick, ATargetWhoseWorkerHasNoFreeSlotIsBusy)
    {
        add_worker(K_FIRST, "a", 1);
        ASSERT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Picked);

        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Busy);

        directory_.free_slot(K_FIRST);
        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Picked);
    }

    /** @brief Tests that a worker that takes no task at all is absent: no slot of it ever frees. */
    TEST_F(Small_TargetPick, Regression_ATargetWhoseWorkerTakesNoTaskIsAbsent)
    {
        add_worker(K_FIRST, "a", 0);

        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Absent);
    }

    /** @brief Tests that a target needs its machine, its device and a kernel for the node. */
    TEST_F(Small_TargetPick, ATargetWithoutItsMachineItsDeviceOrTheKernelIsAbsent)
    {
        add_worker(K_FIRST, "a", 4);
        PlacementTarget larger = gpu_in_zone("a");
        larger.device_kind.reset();
        larger.device_min_memory = K_GPU_BYTES + 1;

        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("b"), K_OPERATION).status,
                  TargetStatus::Absent)
            << "no worker is in zone b";
        EXPECT_EQ(pick_by_target(directory_, larger, K_OPERATION).status, TargetStatus::Absent)
            << "no device has that much memory";
        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_ABSENT_OPERATION).status,
                  TargetStatus::Absent)
            << "no worker has the kernel";
    }

    /** @brief Tests that a worker that reconnects is found by the facts of its new registration. */
    TEST_F(Small_TargetPick, AWorkerThatReconnectsIsFoundByItsNewFacts)
    {
        add_worker(K_FIRST, "a", 4);
        ASSERT_TRUE(directory_.remove_peer(K_FIRST).registered);
        add_worker(K_SECOND, "b", 4);

        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Absent);
        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("b"), K_OPERATION).status,
                  TargetStatus::Picked);
    }

    /** @brief Tests that a second worker of one name leaves the first one's facts alone. */
    TEST_F(Small_TargetPick, Regression_TwoWorkersOfOneNameKeepTheirOwnFacts)
    {
        add_worker(K_FIRST, "a", 4);
        add_worker(K_SECOND, "b", 4);

        const TargetPick pick = pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION);

        ASSERT_EQ(pick.status, TargetStatus::Picked);
        EXPECT_EQ(pick.worker.value, K_FIRST.value);
    }

    /** @brief Tests that a closed directory answers that the target is absent, not busy. */
    TEST_F(Small_TargetPick, AClosedDirectoryAnswersAbsent)
    {
        add_worker(K_FIRST, "a", 4);
        directory_.close();

        EXPECT_EQ(pick_by_target(directory_, gpu_in_zone("a"), K_OPERATION).status,
                  TargetStatus::Absent);
    }
} // namespace
