/**************************************************************************/
/* test_cache_lease.cpp                                                   */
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
 * @file test_cache_lease.cpp
 * @brief Tests CacheLease: who holds the pin, and what the memory answers through it.
 * @see tests/extension/dispatch_executor/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/dispatch_executor/cache_lease.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>
#include <SushiRuntime/task/handle_location.hpp>

#include "support/fake_instance_memory.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;

namespace
{
    /** @brief Holds the memory space every lease is taken in. */
    constexpr MemorySpaceID K_DEVICE = Internal::Graph::device_memory_space(0);

    /** @brief Builds a cache of 1024 bytes that the leases of a case pin memory in. */
    class Small_CacheLease : public ::testing::Test
    {
        protected:
            /** @brief Returns the budget of the cache: any space may use all of it. */
            [[nodiscard]] static CacheBudget budget()
            {
                CacheBudget bytes;
                bytes.total_bytes = 1024;
                bytes.host_bytes = 1024;
                bytes.device_bytes = {1024};
                return bytes;
            }

            /** @brief Returns a lease on new output memory of a buffer. */
            [[nodiscard]] CacheLease pin(const BufferHandle& handle)
            {
                CacheLease lease;
                EXPECT_EQ(cache_.pin_output(handle, K_DEVICE, lease), CacheStatus::Ready);
                return lease;
            }

            /// @brief Serves the cache's memory and copies its bytes.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The clock the cache reads.
            SteadyClock clock_;

            /// @brief The cache the leases belong to.
            WorkerBufferCache cache_{memory_, memory_, budget(), clock_};
    };
} // namespace

/** @brief Tests that a lease that was never set, or was reset, names no memory. */
TEST_F(Small_CacheLease, AnEmptyLeaseNamesNoMemory)
{
    CacheLease lease = pin(handle_of(1, 1, 64));
    lease.reset();

    EXPECT_FALSE(static_cast<bool>(lease));
    EXPECT_EQ(lease.view().data, nullptr);
    EXPECT_EQ(lease.view().size_bytes, 0u);
}

/** @brief Tests that a moved lease carries the pin, and the memory goes with the new one only. */
TEST_F(Small_CacheLease, AMovedLeaseCarriesThePin)
{
    CacheLease first = pin(handle_of(1, 1, 64));
    CacheLease second = std::move(first);

    EXPECT_FALSE(static_cast<bool>(first));
    EXPECT_EQ(second.view().size_bytes, 64u);
    EXPECT_EQ(cache_.bytes(), 64u) << "the move gave the pin back";
    second.reset();
    EXPECT_EQ(cache_.bytes(), 0u);
}

/** @brief Tests that a lease gives its pin back before it takes another. */
TEST_F(Small_CacheLease, AssigningALeaseGivesTheOldPinBack)
{
    CacheLease lease = pin(handle_of(1, 1, 64));
    lease = pin(handle_of(2, 1, 32));

    EXPECT_EQ(cache_.bytes(), 32u);
    EXPECT_EQ(lease.view().size_bytes, 32u);
}

/** @brief Tests that read() brings back the bytes a device holds, from the offset asked for. */
TEST_F(Small_CacheLease, ReadBringsBackTheBytesADeviceHolds)
{
    const std::vector<std::byte> bytes = counting_bytes(8, 1);
    const CacheLease lease = pin(handle_of(1, 1, 8));
    ASSERT_TRUE(static_cast<bool>(memory_.write(0, lease.view().data, bytes.data(), bytes.size())));

    std::vector<std::byte> back(4);
    ASSERT_TRUE(static_cast<bool>(lease.read(4, span<std::byte>(back.data(), back.size()))));

    EXPECT_EQ(back, counting_bytes(4, 5));
}

/** @brief Tests that a copy the memory refuses comes back as an error. */
TEST_F(Small_CacheLease, AReadThatFailsReturnsWhy)
{
    const CacheLease lease = pin(handle_of(1, 1, 8));
    memory_.refuse_copies();

    std::vector<std::byte> back(8);
    const Result<void> read = lease.read(0, span<std::byte>(back.data(), back.size()));

    ASSERT_FALSE(static_cast<bool>(read));
    EXPECT_NE(read.error().message.find("refuses copies"), std::string::npos);
}

/** @brief Tests that a commit after clear() puts nothing back into the cache. */
TEST_F(Small_CacheLease, ACommitAfterTheCacheWasClearedKeepsNothing)
{
    const BufferHandle handle = handle_of(1, 1, 8);
    CacheLease lease = pin(handle);
    cache_.clear();

    lease.commit(handle.version);
    lease.reset();

    EXPECT_EQ(cache_.bytes(), 0u);
}
