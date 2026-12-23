/**************************************************************************/
/* test_worker_buffer_cache.cpp                                           */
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
 * @file test_worker_buffer_cache.cpp
 * @brief Tests WorkerBufferCache: pulls, copies between spaces, leases, budgets and eviction.
 * @see tests/extension/dispatch_executor/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/task/handle_location.hpp>

#include "support/fake_instance_memory.hpp"
#include "support/made_up_handle.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;

namespace
{
    /** @brief Holds the budget of the cache most cases build: three 100-byte buffers. */
    constexpr std::uint64_t K_BUDGET = 300;

    /** @brief Ends a wait for a pull whose outcome should be set already. */
    constexpr std::chrono::milliseconds K_NO_WAIT{1};

    /** @brief Holds the idle timeout of the cases in which a pull runs out of time. */
    constexpr std::chrono::milliseconds K_IDLE{2};

    /** @brief Holds the memory space of host kernels. */
    constexpr MemorySpaceID K_HOST = Internal::Graph::host_memory_space();

    /** @brief Holds the memory space most cases keep their buffers in. */
    constexpr MemorySpaceID K_DEVICE = Internal::Graph::device_memory_space(0);

    /** @brief Holds the memory space of a second device. */
    constexpr MemorySpaceID K_OTHER_DEVICE = Internal::Graph::device_memory_space(1);

    /** @brief Returns a budget of a total that every space may use up. */
    CacheBudget budget_of(std::uint64_t total_bytes)
    {
        CacheBudget budget;
        budget.total_bytes = total_bytes;
        budget.host_bytes = total_bytes;
        budget.device_bytes = {total_bytes, total_bytes};
        return budget;
    }

    /** @brief Builds a cache of K_BUDGET bytes on a fake memory. */
    class Small_WorkerBufferCache : public ::testing::Test
    {
        protected:
            /**
             * @brief Builds the cache with a budget, K_BUDGET in every space unless a case says
             *        other.
             */
            explicit Small_WorkerBufferCache(CacheBudget budget = budget_of(K_BUDGET))
                : cache_(memory_, memory_, std::move(budget), clock_)
            {

            }

            /** @brief Makes an output of a handle valid in a space and unpinned. */
            void store(const BufferHandle& handle, MemorySpaceID space = K_DEVICE)
            {
                CacheLease lease;
                ASSERT_EQ(cache_.pin_output(handle, space, lease), CacheStatus::Ready);
                lease.commit(handle.version);
            }

            /** @brief Returns what begin_input() answers; the lease goes at once. */
            CacheStatus ask(const BufferHandle& handle, MemorySpaceID space = K_DEVICE)
            {
                CacheLease lease;
                return cache_.begin_input(handle, space, lease);
            }

            /**
             * @brief Pulls a buffer into a space, its bytes in one chunk, and returns the lease on
             *        it.
             */
            [[nodiscard]] CacheLease pull(const BufferHandle& handle,
                                          const std::vector<std::byte>& bytes,
                                          MemorySpaceID space = K_DEVICE)
            {
                CacheLease lease;
                EXPECT_EQ(cache_.begin_input(handle, space, lease), CacheStatus::NeedsPull);
                cache_.accept_chunk(pull_chunk(handle, 0, bytes.size(), bytes), true);
                EXPECT_EQ(cache_.wait_input(space, K_NO_WAIT, lease), CacheStatus::Ready);
                return lease;
            }

            /// @brief Serves the cache's memory and copies its bytes.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The clock the cache reads.
            SteadyClock clock_;

            /// @brief The cache under test.
            WorkerBufferCache cache_;
    };

    /** @brief Moves a millisecond on at each reading, so a wait on it ends on one thread. */
    class SteppingClock final : public Clock
    {
        public:
            /** @brief Returns the time and moves it on. */
            [[nodiscard]] std::uint64_t now_ns() const noexcept override
            {
                const std::uint64_t now = clock_.now_ns();
                advance(std::chrono::milliseconds(1));
                return now;
            }

            /** @brief Returns the time and leaves it where it is. */
            [[nodiscard]] std::chrono::steady_clock::time_point time() const noexcept
            {
                return steady_time(clock_);
            }

            /** @brief Moves the time on. */
            void advance(std::chrono::nanoseconds step) const noexcept
            {
                clock_.advance(static_cast<std::uint64_t>(step.count()));
            }

        private:
            /// @brief Holds the time; it starts one second after the epoch.
            mutable ManualClock clock_{1000000000};
    };

    /** @brief Builds a cache that times its pulls on a SteppingClock. */
    class Small_WorkerBufferCacheIdleTime : public ::testing::Test
    {
        protected:
            /// @brief Serves the cache's memory and copies its bytes.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The clock the cache reads.
            SteppingClock clock_;

            /// @brief The cache under test.
            WorkerBufferCache cache_{memory_, memory_, budget_of(K_BUDGET), clock_};
    };

    /** @brief Builds a cache whose host share holds one 100-byte buffer. */
    class Small_WorkerBufferCacheHostShare : public Small_WorkerBufferCache
    {
        protected:
            /** @brief Builds the cache with a host share of 100 bytes. */
            Small_WorkerBufferCacheHostShare() : Small_WorkerBufferCache(budget())
            {

            }

        private:
            /** @brief Returns K_BUDGET bytes, 100 of them at most in host memory. */
            [[nodiscard]] static CacheBudget budget()
            {
                CacheBudget bytes = budget_of(K_BUDGET);
                bytes.host_bytes = 100;
                return bytes;
            }
    };

    /** @brief Names two memory spaces a version is copied between. */
    struct Route
    {
        const char* name;   /**< The name of the case. */
        MemorySpaceID from; /**< Where the version is. */
        MemorySpaceID to;   /**< Where a task asks for it. */
    };

    /** @brief Prints a route by its name. */
    void PrintTo(const Route& route, std::ostream* stream)
    {
        *stream << route.name;
    }

    /** @brief Runs a case once per pair of memory spaces. */
    class Small_WorkerBufferCacheRoutes : public Small_WorkerBufferCache,
                                          public ::testing::WithParamInterface<Route>
    {
    };

    /** @brief Describes the first chunk of a pull of 12 bytes that does not fit it. */
    struct BadChunk
    {
        const char* name;            /**< The name of the case. */
        std::uint64_t buffer_bytes;  /**< The size the chunk states for the buffer. */
        std::size_t length;          /**< The bytes the chunk carries. */
        bool last;                   /**< Whether it ends the stream. */
    };

    /** @brief Prints a chunk by its name. */
    void PrintTo(const BadChunk& chunk, std::ostream* stream)
    {
        *stream << chunk.name;
    }

    /** @brief Runs a case once per chunk that does not fit. */
    class Small_WorkerBufferCacheBadChunk : public Small_WorkerBufferCache,
                                            public ::testing::WithParamInterface<BadChunk>
    {
    };

    /** @brief Returns the name of a row, for the name of its case. */
    template <typename Row>
    std::string name_of(const ::testing::TestParamInfo<Row>& row)
    {
        return row.param.name;
    }
} // namespace

/** @brief Tests that releasing an unpinned buffer frees its memory and counts one eviction. */
TEST_F(Small_WorkerBufferCache, ReleaseFreesAnUnpinnedBuffer)
{
    store(handle_of(1, 1, 64));
    ASSERT_EQ(cache_.bytes(), 64u);

    cache_.release(TestSupport::made_up_handle(1));

    EXPECT_EQ(cache_.bytes(), 0u);
    EXPECT_EQ(cache_.evictions(), 1u);
    EXPECT_EQ(memory_.live_blocks(), 0u);
}

/** @brief Tests that releasing a pinned buffer keeps its memory until the last lease goes. */
TEST_F(Small_WorkerBufferCache, ReleaseOfAPinnedBufferFreesItWhenTheLastLeaseGoes)
{
    const BufferHandle handle = handle_of(1, 1, 64);
    CacheLease lease;
    ASSERT_EQ(cache_.pin_output(handle, K_DEVICE, lease), CacheStatus::Ready);
    lease.commit(handle.version);

    cache_.release(handle.id);
    EXPECT_EQ(cache_.evictions(), 1u);
    EXPECT_EQ(cache_.bytes(), 64u) << "the memory of a pinned buffer was freed under its reader";

    lease.reset();
    EXPECT_EQ(cache_.bytes(), 0u);
    EXPECT_EQ(memory_.live_blocks(), 0u);
}

/** @brief Tests that a buffer held in two spaces is released from both and counted once. */
TEST_F(Small_WorkerBufferCache, ReleaseLetsEveryCopyOfABufferGo)
{
    const BufferHandle handle = handle_of(1, 1, 64);
    store(handle, K_DEVICE);
    ASSERT_EQ(ask(handle, K_HOST), CacheStatus::Ready);
    ASSERT_EQ(cache_.bytes(), 128u);

    cache_.release(handle.id);

    EXPECT_EQ(cache_.bytes(), 0u);
    EXPECT_EQ(cache_.evictions(), 1u);
}

/** @brief Tests that a full cache evicts the buffer used longest ago, and keeps the one read. */
TEST_F(Small_WorkerBufferCache, BudgetEvictsTheLeastRecentlyUsedUnpinnedBuffer)
{
    store(handle_of(1, 1, 100));
    store(handle_of(2, 1, 100));
    store(handle_of(3, 1, 100));
    ASSERT_EQ(ask(handle_of(1, 1, 100)), CacheStatus::Ready);

    store(handle_of(4, 1, 100));

    EXPECT_EQ(cache_.evictions(), 1u);
    EXPECT_EQ(cache_.bytes(), K_BUDGET);
    EXPECT_EQ(ask(handle_of(1, 1, 100)), CacheStatus::Ready) << "the buffer used last was evicted";
    EXPECT_EQ(ask(handle_of(2, 1, 100)), CacheStatus::NeedsPull)
        << "the buffer used longest ago stayed";
}

/** @brief Tests that a pinned buffer is never evicted to make room, and the last output fails. */
TEST_F(Small_WorkerBufferCache, PinnedBuffersAreNotEvictedToMakeRoom)
{
    store(handle_of(1, 1, 100));
    CacheLease output;
    ASSERT_EQ(cache_.pin_output(handle_of(3, 1, 100), K_DEVICE, output), CacheStatus::Ready);
    CacheLease input;
    ASSERT_EQ(cache_.begin_input(handle_of(2, 1, 100), K_DEVICE, input), CacheStatus::NeedsPull);
    CacheLease evicting;
    ASSERT_EQ(cache_.pin_output(handle_of(4, 1, 100), K_DEVICE, evicting), CacheStatus::Ready);
    ASSERT_EQ(cache_.evictions(), 1u);

    CacheLease refused;
    EXPECT_EQ(cache_.pin_output(handle_of(5, 1, 100), K_DEVICE, refused),
              CacheStatus::AllocationFailed);
    EXPECT_FALSE(static_cast<bool>(refused));
    EXPECT_EQ(cache_.evictions(), 1u) << "a pinned buffer was evicted to make room";
    EXPECT_EQ(cache_.bytes(), K_BUDGET);
}

/** @brief Tests that an output larger than the whole budget fails and holds nothing. */
TEST_F(Small_WorkerBufferCache, AnOutputPastTheBudgetFailsAndHoldsNothing)
{
    CacheLease lease;

    EXPECT_EQ(cache_.pin_output(handle_of(1, 1, K_BUDGET + 1), K_DEVICE, lease),
              CacheStatus::AllocationFailed);
    EXPECT_EQ(cache_.bytes(), 0u);
}

/**
 * @brief Tests that a full host share evicts a buffer of host memory, not an older one of a device.
 */
TEST_F(Small_WorkerBufferCacheHostShare, AFullSpaceEvictsOnlyItsOwnBuffers)
{
    store(handle_of(1, 1, 100), K_DEVICE);
    store(handle_of(2, 1, 100), K_HOST);

    store(handle_of(3, 1, 100), K_HOST);

    EXPECT_EQ(cache_.evictions(), 1u);
    EXPECT_EQ(ask(handle_of(1, 1, 100), K_DEVICE), CacheStatus::Ready);
    EXPECT_EQ(cache_.bytes(), 200u);
}

/** @brief Tests that an allocator with no room makes room in its own space only. */
TEST_F(Small_WorkerBufferCache, AnAllocatorWithNoRoomEvictsOnlyInItsSpace)
{
    memory_.limit(K_DEVICE, 100);
    store(handle_of(1, 1, 100), K_HOST);
    store(handle_of(2, 1, 100), K_DEVICE);

    store(handle_of(3, 1, 100), K_DEVICE);

    EXPECT_EQ(cache_.evictions(), 1u);
    EXPECT_EQ(ask(handle_of(1, 1, 100), K_HOST), CacheStatus::Ready);
}

/** @brief Tests that an allocator with no room and nothing to evict fails the output. */
TEST_F(Small_WorkerBufferCache, AnAllocatorWithNoRoomFailsTheOutput)
{
    memory_.limit(K_DEVICE, 100);
    CacheLease first;
    ASSERT_EQ(cache_.pin_output(handle_of(1, 1, 100), K_DEVICE, first), CacheStatus::Ready);

    CacheLease second;
    EXPECT_EQ(cache_.pin_output(handle_of(2, 1, 100), K_DEVICE, second),
              CacheStatus::AllocationFailed);
    EXPECT_EQ(cache_.bytes(), 100u);
    EXPECT_EQ(memory_.live_blocks(), 1u);
}

/** @brief Tests that an output of another size than the cached one replaces the old buffer. */
TEST_F(Small_WorkerBufferCache, AnOutputOfAnotherSizeReplacesTheCachedBuffer)
{
    store(handle_of(1, 1, 64));

    CacheLease lease;
    ASSERT_EQ(cache_.pin_output(handle_of(1, 2, 32), K_DEVICE, lease), CacheStatus::Ready);

    EXPECT_EQ(lease.view().size_bytes, 32u);
    EXPECT_EQ(cache_.bytes(), 32u);
    EXPECT_EQ(memory_.live_blocks(), 1u);
}

/**
 * @brief Tests that an output of a buffer its task reads takes the memory, and the bytes, of the
 *        input.
 */
TEST_F(Small_WorkerBufferCache, AnOutputOfABufferItsTaskReadsTakesTheInputsMemory)
{
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    const CacheLease input = pull(handle_of(9, 3, 12), bytes);

    CacheLease output;
    ASSERT_EQ(cache_.pin_output(handle_of(9, 4, 12), K_DEVICE, output), CacheStatus::Ready);

    EXPECT_EQ(output.view().data, input.view().data);
    EXPECT_EQ(memory_.bytes_at(output.view().data), bytes);
}

/** @brief Tests that a committed version sends the older copies in other spaces away. */
TEST_F(Small_WorkerBufferCache, ACommitLetsOlderCopiesInOtherSpacesGo)
{
    store(handle_of(1, 1, 64), K_HOST);

    store(handle_of(1, 2, 64), K_DEVICE);

    EXPECT_EQ(cache_.bytes(), 64u);
    EXPECT_EQ(ask(handle_of(1, 2, 64), K_DEVICE), CacheStatus::Ready);
}

/** @brief Tests that the memory of a discarded output serves no version, and is not an eviction. */
TEST_F(Small_WorkerBufferCache, ADiscardedOutputServesNoVersion)
{
    store(handle_of(1, 1, 64));
    CacheLease lease;
    ASSERT_EQ(cache_.pin_output(handle_of(1, 2, 64), K_DEVICE, lease), CacheStatus::Ready);

    lease.discard();
    lease.reset();

    EXPECT_EQ(cache_.bytes(), 0u);
    EXPECT_EQ(cache_.evictions(), 0u);
}

/** @brief Tests that a pull whose chunks follow each other is kept, byte for byte. */
TEST_F(Small_WorkerBufferCache, AWholePullIsKeptWithTheBytesTheMasterSent)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, lease), CacheStatus::NeedsPull);

    cache_.accept_chunk(pull_chunk(handle, 0, 4, bytes), false);
    cache_.accept_chunk(pull_chunk(handle, 4, 4, bytes), false);
    cache_.accept_chunk(pull_chunk(handle, 8, 4, bytes), true);

    ASSERT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Ready);
    EXPECT_EQ(memory_.bytes_at(lease.view().data), bytes);
    EXPECT_EQ(cache_.bytes(), 12u);
}

/**
 * @brief Tests that the bytes of a chunk go through the device, never through the address of its
 *        memory.
 */
TEST_F(Small_WorkerBufferCache, Regression_AChunkReachesDeviceMemoryThroughTheDevice)
{
    const CacheLease lease = pull(handle_of(9, 3, 12), counting_bytes(12, 40));

    const auto* const address = static_cast<const std::byte*>(lease.view().data);
    EXPECT_EQ(std::vector<std::byte>(address, address + 12), std::vector<std::byte>(12))
        << "the host wrote to memory a running kernel makes unreachable";
    EXPECT_EQ(memory_.bytes_at(address), counting_bytes(12, 40));
}

/**
 * @brief Tests that a newer version is pulled into memory of its own while a task reads the older
 *        one.
 */
TEST_F(Small_WorkerBufferCache, Regression_ANewerVersionLeavesTheBytesOfAPinnedOlderOne)
{
    const CacheLease older = pull(handle_of(9, 3, 12), counting_bytes(12, 1));
    const CacheLease newer = pull(handle_of(9, 4, 12), counting_bytes(12, 100));

    EXPECT_EQ(memory_.bytes_at(older.view().data), counting_bytes(12, 1));
    EXPECT_EQ(memory_.bytes_at(newer.view().data), counting_bytes(12, 100));
}

/**
 * @brief Tests that chunks a pull does not need next, late ones of an earlier request, change
 *        nothing.
 */
TEST_F(Small_WorkerBufferCache, Regression_ChunksOfAnEarlierRequestDoNotEndAPull)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, lease), CacheStatus::NeedsPull);

    cache_.accept_chunk(pull_chunk(handle, 8, 4, bytes), true);
    cache_.accept_chunk(pull_chunk(handle, 0, 4, bytes), false);
    cache_.accept_chunk(pull_chunk(handle, 0, 4, bytes), false);
    cache_.accept_chunk(pull_chunk(handle, 4, 4, bytes), false);
    cache_.accept_chunk(pull_chunk(handle, 8, 4, bytes), true);

    ASSERT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Ready);
    EXPECT_EQ(memory_.bytes_at(lease.view().data), bytes);
}

/** @brief Tests that a chunk that does not fit its buffer ends the pull, which keeps no memory. */
TEST_P(Small_WorkerBufferCacheBadChunk, EndsThePullAndHoldsNothing)
{
    const std::vector<std::byte> bytes = counting_bytes(16, 40);
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle_of(9, 3, 12), K_DEVICE, lease), CacheStatus::NeedsPull);

    cache_.accept_chunk(
        pull_chunk(handle_of(9, 3, GetParam().buffer_bytes), 0, GetParam().length, bytes),
        GetParam().last);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Aborted);
    EXPECT_FALSE(static_cast<bool>(lease));
    EXPECT_EQ(cache_.bytes(), 0u);
}

INSTANTIATE_TEST_SUITE_P(Chunks, Small_WorkerBufferCacheBadChunk,
                         ::testing::Values(BadChunk{"PastTheEnd", 12, 16, false},
                                           BadChunk{"LastBeforeTheEnd", 12, 4, true},
                                           BadChunk{"OfAnotherSize", 16, 4, false}),
                         name_of<BadChunk>);

/** @brief Tests that a chunk the device cannot take ends the pull, which keeps no memory. */
TEST_F(Small_WorkerBufferCache, AChunkTheDeviceRefusesEndsThePull)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, lease), CacheStatus::NeedsPull);
    memory_.refuse_copies();

    cache_.accept_chunk(pull_chunk(handle, 0, 12, counting_bytes(12, 40)), true);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Aborted);
    EXPECT_EQ(cache_.bytes(), 0u);
}

/** @brief Tests that a BUFFER_ABORT ends the pull it names. */
TEST_F(Small_WorkerBufferCache, AnAbortEndsTheOpenPull)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, lease), CacheStatus::NeedsPull);

    cache_.abort_transfer(handle.id, handle.version);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Aborted);
    EXPECT_EQ(cache_.bytes(), 0u);
}

/** @brief Tests that abort_transfers() ends every open pull and keeps the buffers held. */
TEST_F(Small_WorkerBufferCache, AbortingEveryPullKeepsTheBuffersHeld)
{
    store(handle_of(1, 1, 64));
    CacheLease first;
    ASSERT_EQ(cache_.begin_input(handle_of(2, 1, 8), K_DEVICE, first), CacheStatus::NeedsPull);
    CacheLease second;
    ASSERT_EQ(cache_.begin_input(handle_of(3, 1, 8), K_HOST, second), CacheStatus::NeedsPull);

    cache_.abort_transfers();

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, first), CacheStatus::Aborted);
    EXPECT_EQ(cache_.wait_input(K_HOST, K_NO_WAIT, second), CacheStatus::Aborted);
    EXPECT_EQ(cache_.bytes(), 64u);
}

/** @brief Tests that clear() cancels the open pull and frees its memory. */
TEST_F(Small_WorkerBufferCache, ClearCancelsTheOpenPull)
{
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle_of(9, 3, 12), K_DEVICE, lease), CacheStatus::NeedsPull);

    cache_.clear();

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, lease), CacheStatus::Cancelled);
    EXPECT_EQ(cache_.bytes(), 0u);
    EXPECT_EQ(memory_.live_blocks(), 0u);
}

/** @brief Tests that a buffer already pulled for one reader needs no second pull for the next. */
TEST_F(Small_WorkerBufferCache, ASecondReadOfAPulledBufferNeedsNoPull)
{
    const BufferHandle handle = handle_of(3, 1, 8);
    const CacheLease first = pull(handle, counting_bytes(8, 1));

    CacheLease second;
    EXPECT_EQ(cache_.begin_input(handle, K_DEVICE, second), CacheStatus::Ready);
    EXPECT_EQ(second.view().data, first.view().data);
}

/**
 * @brief Tests that a second request for a version on its way joins its pull instead of opening
 *        one.
 */
TEST_F(Small_WorkerBufferCache, ASecondRequestJoinsAnOpenPull)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    CacheLease first;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, first), CacheStatus::NeedsPull);

    CacheLease second;
    EXPECT_EQ(cache_.begin_input(handle, K_DEVICE, second), CacheStatus::PullOpen);
    cache_.accept_chunk(pull_chunk(handle, 0, 12, counting_bytes(12, 40)), true);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_NO_WAIT, second), CacheStatus::Ready);
    EXPECT_EQ(second.view().data, first.view().data);
}

/**
 * @brief Tests that a pull goes on when the task that opened it is gone, and serves the next one.
 */
TEST_F(Small_WorkerBufferCache, APullGoesOnWithoutTheTaskThatOpenedIt)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    ASSERT_EQ(ask(handle), CacheStatus::NeedsPull);

    cache_.accept_chunk(pull_chunk(handle, 0, 12, counting_bytes(12, 40)), true);

    EXPECT_EQ(ask(handle), CacheStatus::Ready);
}

/** @brief Tests that a pull nobody answers ends once the idle timeout has passed, not sooner. */
TEST_F(Small_WorkerBufferCacheIdleTime, APullNobodyAnswersEndsAfterTheTimeout)
{
    const std::chrono::steady_clock::time_point asked_at = clock_.time();
    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle_of(9, 3, 12), K_DEVICE, lease), CacheStatus::NeedsPull);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_IDLE, lease), CacheStatus::TimedOut);

    EXPECT_GE(clock_.time(), asked_at + K_IDLE);
    EXPECT_EQ(cache_.bytes(), 0u);
}

/** @brief Tests that a chunk of any buffer starts the idle timeout of every pull over. */
TEST_F(Small_WorkerBufferCacheIdleTime, AChunkOfAnyBufferStartsTheTimeoutOver)
{
    const BufferHandle served = handle_of(10, 1, 12);
    CacheLease waiting;
    ASSERT_EQ(cache_.begin_input(handle_of(9, 3, 12), K_DEVICE, waiting), CacheStatus::NeedsPull);
    CacheLease serving;
    ASSERT_EQ(cache_.begin_input(served, K_DEVICE, serving), CacheStatus::NeedsPull);
    clock_.advance(K_IDLE);

    const std::chrono::steady_clock::time_point chunk_at = clock_.time();
    cache_.accept_chunk(pull_chunk(served, 0, 4, counting_bytes(12, 40)), false);

    EXPECT_EQ(cache_.wait_input(K_DEVICE, K_IDLE, waiting), CacheStatus::TimedOut);
    EXPECT_GE(clock_.time(), chunk_at + K_IDLE);
}

/**
 * @brief Tests that a version held in one memory space is copied to another one, not pulled again.
 */
TEST_P(Small_WorkerBufferCacheRoutes, AVersionHeldElsewhereIsCopiedNotPulled)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    const CacheLease held = pull(handle, bytes, GetParam().from);

    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, GetParam().to, lease), CacheStatus::Ready);

    EXPECT_EQ(memory_.space_of(lease.view().data), GetParam().to);
    EXPECT_EQ(memory_.bytes_at(lease.view().data), bytes);
}

/**
 * @brief Tests that a task that joins a pull into another memory space gets the bytes in its own.
 */
TEST_P(Small_WorkerBufferCacheRoutes, APullJoinedFromAnotherSpaceIsCopiedOver)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    CacheLease opened;
    ASSERT_EQ(cache_.begin_input(handle, GetParam().from, opened), CacheStatus::NeedsPull);
    CacheLease joined;
    ASSERT_EQ(cache_.begin_input(handle, GetParam().to, joined), CacheStatus::PullOpen);

    cache_.accept_chunk(pull_chunk(handle, 0, 12, bytes), true);

    ASSERT_EQ(cache_.wait_input(GetParam().to, K_NO_WAIT, joined), CacheStatus::Ready);
    EXPECT_EQ(memory_.space_of(joined.view().data), GetParam().to);
    EXPECT_EQ(memory_.bytes_at(joined.view().data), bytes);
}

INSTANTIATE_TEST_SUITE_P(Spaces, Small_WorkerBufferCacheRoutes,
                         ::testing::Values(Route{"HostToDevice", K_HOST, K_DEVICE},
                                           Route{"DeviceToHost", K_DEVICE, K_HOST},
                                           Route{"DeviceToDevice", K_DEVICE, K_OTHER_DEVICE}),
                         name_of<Route>);

/** @brief Tests that a buffer the cache moves in several pieces arrives whole on another device. */
TEST(Small_WorkerBufferCacheLarge, ACopyBetweenDevicesInPiecesKeepsEveryByte)
{
    constexpr std::size_t K_BYTES = 4u * 1024u * 1024u + 3u;
    TestSupport::FakeInstanceMemory memory;
    const SteadyClock clock;
    WorkerBufferCache cache(memory, memory, budget_of(2 * K_BYTES), clock);
    const BufferHandle handle = handle_of(9, 3, K_BYTES);
    const std::vector<std::byte> bytes = counting_bytes(K_BYTES, 1);
    CacheLease held;
    ASSERT_EQ(cache.begin_input(handle, K_DEVICE, held), CacheStatus::NeedsPull);
    cache.accept_chunk(pull_chunk(handle, 0, K_BYTES, bytes), true);

    CacheLease lease;
    ASSERT_EQ(cache.begin_input(handle, K_OTHER_DEVICE, lease), CacheStatus::Ready);

    EXPECT_TRUE(memory.bytes_at(lease.view().data) == bytes);
}

/**
 * @brief Tests that a version that cannot be copied from another space is pulled from the master.
 */
TEST_F(Small_WorkerBufferCache, AVersionThatCannotBeCopiedIsPulled)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const CacheLease held = pull(handle, counting_bytes(12, 40), K_DEVICE);
    memory_.refuse_copies();

    CacheLease lease;
    EXPECT_EQ(cache_.begin_input(handle, K_HOST, lease), CacheStatus::NeedsPull);
    EXPECT_EQ(lease.space(), K_HOST);
}

/**
 * @brief Tests that clear() during a copy between spaces leaves the task its bytes and the cache
 *        none.
 */
TEST_F(Small_WorkerBufferCache, ClearDuringACopyLeavesTheTaskItsBytes)
{
    const BufferHandle handle = handle_of(9, 3, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 40);
    const CacheLease held = pull(handle, bytes, K_HOST);
    memory_.before_next_copy([this]() { cache_.clear(); });

    CacheLease lease;
    ASSERT_EQ(cache_.begin_input(handle, K_DEVICE, lease), CacheStatus::Ready);

    EXPECT_EQ(memory_.bytes_at(lease.view().data), bytes);
    EXPECT_EQ(ask(handle), CacheStatus::NeedsPull) << "a buffer of the cleared session was served";
}
