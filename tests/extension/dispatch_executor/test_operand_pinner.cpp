/**************************************************************************/
/* test_operand_pinner.cpp                                                */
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
 * @file test_operand_pinner.cpp
 * @brief Tests OperandPinner: what it asks for, the memory it pins and the buffer a failure names.
 * @see tests/extension/dispatch_executor/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/dispatch_executor/operand_pinner.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/transport/message_type.hpp>

#include "support/executor_fabric.hpp"
#include "support/fake_instance_memory.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;

namespace
{
    /** @brief Holds the bytes the cache keeps in all. */
    constexpr std::uint64_t K_BUDGET = 64;

    /** @brief Holds the memory space every job is pinned in. */
    constexpr MemorySpaceID K_DEVICE = Internal::Graph::device_memory_space(0);

    /**
     * @brief Pins jobs of a master at the other end of an ExecutorFabric; no thread answers a
     *        request.
     */
    class OperandPinnerFixture : public ::testing::Test
    {
        protected:
            /** @brief Connects the master and the worker endpoints of the fabric. */
            void SetUp() override
            {
                fabric_.start_master();
                fabric_.start_worker_recording();
                ASSERT_FALSE(fabric_.worker_events().connected().empty());
                master_peer_ = fabric_.worker_events().connected().back();
            }

            /** @brief Returns a budget of K_BUDGET bytes on one device. */
            [[nodiscard]] static CacheBudget budget()
            {
                CacheBudget bytes;
                bytes.total_bytes = K_BUDGET;
                bytes.host_bytes = K_BUDGET;
                bytes.device_bytes = {K_BUDGET};
                return bytes;
            }

            /** @brief Returns a job of the connected master. */
            [[nodiscard]] DispatchJob job_of(std::vector<BufferHandle> inputs,
                                             std::vector<BufferHandle> outputs) const
            {
                DispatchJob job;
                job.from = master_peer_;
                job.dispatch =
                    dispatch_of(1, OperationID(30), std::move(inputs), std::move(outputs));
                return job;
            }

            /** @brief Makes a buffer valid in the cache and unpinned. */
            void store(const BufferHandle& handle)
            {
                CacheLease lease;
                ASSERT_EQ(cache_.pin_output(handle, K_DEVICE, lease), CacheStatus::Ready);
                lease.commit(handle.version);
            }

            /// @brief Serves the cache's memory and copies its bytes.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The two endpoints and the clock they read.
            TestSupport::ExecutorFabric fabric_;

            /// @brief The clock the cache reads.
            SteadyClock clock_;

            /// @brief The buffers of the jobs.
            WorkerBufferCache cache_{memory_, memory_, budget(), clock_};

            /// @brief The pinner under test; a wait ends after a millisecond with no chunk.
            OperandPinner pinner_{cache_, *fabric_.worker(), std::chrono::milliseconds(1)};

            /// @brief The name the worker endpoint gives its connection to the master.
            PeerID master_peer_;
    };

    /** @brief Runs the cases in which no input is waited for. */
    class Small_OperandPinner : public OperandPinnerFixture
    {
    };

    /** @brief Runs the case that waits a millisecond for inputs nobody sends. */
    class Medium_OperandPinner : public OperandPinnerFixture
    {
    };
} // namespace

/** @brief Tests that a buffer a job reads and writes has one address in both lists. */
TEST_F(Small_OperandPinner, ABufferReadAndWrittenHasOneAddress)
{
    store(handle_of(1, 1, 16));

    const Result<PinnedOperands, PinFailure> pinned =
        pinner_.pin(job_of({handle_of(1, 1, 16)}, {handle_of(2, 1, 16), handle_of(1, 2, 16)}),
                    K_DEVICE);

    ASSERT_TRUE(static_cast<bool>(pinned));
    EXPECT_EQ(pinned->outputs[1].view().data, pinned->inputs[0].view().data);
    EXPECT_NE(pinned->outputs[0].view().data, pinned->inputs[0].view().data);
}

/**
 * @brief Tests that an output the cache has no room for is named, with what the task is reported
 *        as.
 */
TEST_F(Small_OperandPinner, AnOutputWithoutRoomIsNamed)
{
    const Result<PinnedOperands, PinFailure> pinned =
        pinner_.pin(job_of({}, {handle_of(1, 1, 32), handle_of(2, 1, 48)}), K_DEVICE);

    ASSERT_FALSE(static_cast<bool>(pinned));
    EXPECT_EQ(pinned.error().buffer.id, handle_of(2, 1, 48).id);
    EXPECT_EQ(pinned.error().cause, CacheStatus::AllocationFailed);
    EXPECT_EQ(pinned.error().report, Wire::TaskResultStatus::OutputAllocationFailed);
    EXPECT_EQ(cache_.bytes(), 0u) << "the output that did fit stayed pinned";
}

/** @brief Tests that an input asked of a master that is gone fails at once instead of waiting. */
TEST_F(Small_OperandPinner, AnInputOfALostMasterFailsAtOnce)
{
    const DispatchJob job = job_of({handle_of(1, 1, 16)}, {});
    fabric_.lose();

    const Result<PinnedOperands, PinFailure> pinned = pinner_.pin(job, K_DEVICE);

    ASSERT_FALSE(static_cast<bool>(pinned));
    EXPECT_EQ(pinned.error().cause, CacheStatus::Aborted);
    EXPECT_EQ(pinned.error().report, Wire::TaskResultStatus::InputUnavailable);
}

/** @brief Tests that every missing input is asked for before the first one is waited for. */
TEST_F(Medium_OperandPinner, EveryInputIsAskedForBeforeTheFirstIsWaitedFor)
{
    const Result<PinnedOperands, PinFailure> pinned =
        pinner_.pin(job_of({handle_of(1, 1, 16), handle_of(2, 1, 16)}, {}), K_DEVICE);
    fabric_.settle();

    ASSERT_FALSE(static_cast<bool>(pinned));
    EXPECT_EQ(pinned.error().cause, CacheStatus::TimedOut);
    EXPECT_EQ(fabric_.master_events().frames_of(MessageType::BufferRequest).size(), 2u);
}
