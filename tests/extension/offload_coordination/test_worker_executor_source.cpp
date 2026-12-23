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
 * @brief Tests how WorkerExecutorSource names and prices the devices of the workers.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <chrono>
#include <utility>
#include <vector>

#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>
#include <SushiRuntime/partitioning/partition_problem.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>

#include "support/registered_worker.hpp"
#include "support/shared_buffer_rig.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the worker of these tests. */
    constexpr PeerID K_WORKER{3};

    /** @brief Registers a worker with two devices, the second under ordinal 5. */
    void add_worker(WorkerDirectory& directory)
    {
        Wire::WorkerRegistration registration;
        registration.facts.devices.resize(2);
        registration.facts.devices[1].key.ordinal = 5;
        TestSupport::register_worker(directory, K_WORKER, std::move(registration),
                                     std::chrono::steady_clock::time_point());
    }

    /** @brief Tests that a directory with no worker offers a plan nothing. */
    TEST(Small_WorkerExecutorSource, ADirectoryWithNoWorkerListsNoExecutor)
    {
        const WorkerDirectory directory;
        TestSupport::SharedBufferRig rig;
        const WorkerExecutorSource source(directory, rig.buffers());
        EXPECT_TRUE(source.linked_executors().empty());
    }

    /** @brief Tests that each device is named by worker and key and has a pool of its own. */
    TEST(Small_WorkerExecutorSource, EachDeviceIsNamedByWorkerAndKeyWithAPoolOfItsOwn)
    {
        WorkerDirectory directory;
        TestSupport::SharedBufferRig rig;
        add_worker(directory);

        const std::vector<Internal::Coherence::PartitionDevice> listed =
            WorkerExecutorSource(directory, rig.buffers()).linked_executors();

        ASSERT_EQ(listed.size(), 2u);
        const WorkerDevice* const device = listed[1].executor.worker();
        ASSERT_NE(device, nullptr);
        EXPECT_EQ(device->worker, 3u);
        EXPECT_EQ(device->device.ordinal, 5u);
        EXPECT_EQ(listed[0].pool, K_WORKER_POOL_BASE + 768u);
        EXPECT_EQ(listed[1].pool, K_WORKER_POOL_BASE + 769u);
        EXPECT_NE(listed[1].profile, nullptr);
    }

    /**
     * @brief Tests that a transfer costs half the round trip and its bytes over the bandwidth.
     *
     * Before a transfer the link counts as 1 Gbit/s: 1 250 000 bytes take 10 ms. The transfer
     * then measures 1 000 000 bytes in 2 ms, so the same bytes take 2.5 ms.
     */
    TEST(Small_WorkerExecutorSource, ALinkIsPricedByItsRoundTripAndItsBandwidth)
    {
        WorkerDirectory directory;
        TestSupport::SharedBufferRig rig;
        add_worker(directory);
        directory.note_pong(K_WORKER, 4000, 0);
        const WorkerExecutorSource source(directory, rig.buffers());

        EXPECT_DOUBLE_EQ(source.linked_executors()[0].link->transfer_seconds(1250000), 0.012);

        const std::chrono::steady_clock::time_point start;
        directory.note_output_chunk(K_WORKER, 1, false, start);
        directory.note_output_chunk(K_WORKER, 1000000, true, start + std::chrono::milliseconds(2));
        EXPECT_DOUBLE_EQ(source.linked_executors()[0].link->transfer_seconds(1250000), 0.0045);
    }

    /** @brief Tests that the workers know a buffer from the moment it is shared until it no longer is. */
    TEST(Small_WorkerExecutorSource, TheWorkersKnowABufferWhileItIsShared)
    {
        const WorkerDirectory directory;
        TestSupport::SharedBufferRig rig;
        const WorkerExecutorSource source(directory, rig.buffers());
        std::uint64_t words[2] = {};
        const GlobalHandle handle = rig.handle_of(words);

        EXPECT_FALSE(source.knows(handle));
        static_cast<void>(rig.share(words, sizeof(words)));
        EXPECT_TRUE(source.knows(handle));
        static_cast<void>(rig.unshare(words));
        EXPECT_FALSE(source.knows(handle));
    }

    /** @brief Tests that the generation moves with the workers of the directory. */
    TEST(Small_WorkerExecutorSource, TheGenerationMovesWhenAWorkerRegisters)
    {
        WorkerDirectory directory;
        TestSupport::SharedBufferRig rig;
        const WorkerExecutorSource source(directory, rig.buffers());
        const std::uint64_t before = source.generation();

        add_worker(directory);

        EXPECT_NE(source.generation(), before);
    }
} // namespace
