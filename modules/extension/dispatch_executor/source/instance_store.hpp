/**************************************************************************/
/* instance_store.hpp                                                     */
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
 * @file instance_store.hpp
 * @brief Declares InstanceStore, which owns the cache's memory and keeps it inside the budget.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <optional>
#include <unordered_map>

#include <SushiRuntime/coherence/instance_allocator.hpp>
#include <SushiRuntime/dispatch_executor/cache_budget.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

#include "cached_instance.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds at most one live instance per buffer and memory space, and evicts by last
         *        use.
         *
         * A live instance is one a job can be given; a retired one waits for the leases on it and
         * is then freed. The cache calls it under its mutex; only bytes() and evictions() may be
         * read without it. An instance stays at its address until it is freed.
         */
        class InstanceStore final
        {
            public:
                /** @brief Builds an empty store; @p allocator outlives it. */
                InstanceStore(Internal::Coherence::InstanceAllocator& allocator,
                              CacheBudget budget);

                /** @brief Frees every instance; none may be pinned. */
                ~InstanceStore();

                InstanceStore(const InstanceStore&) = delete;
                InstanceStore& operator=(const InstanceStore&) = delete;
                InstanceStore(InstanceStore&&) = delete;
                InstanceStore& operator=(InstanceStore&&) = delete;

                /** @brief Returns the live instance of a buffer in a space, or null. */
                [[nodiscard]] CachedInstance* find(GlobalHandle id, MemorySpaceID space) noexcept;

                /**
                 * @brief Returns a live instance of a buffer, in any space, with this version and
                 *        content, or null.
                 */
                [[nodiscard]] CachedInstance* find(GlobalHandle id, std::uint32_t version,
                                                   InstanceContent content) noexcept;

                /**
                 * @brief Returns unwritten memory for a buffer in a space, for the caller alone.
                 *
                 * It takes the live instance's memory when nothing pins it and it has the handle's
                 * size; otherwise it retires that instance and allocates, evicting for the room.
                 * @return A live instance to pin at once, or null when there is no room.
                 */
                [[nodiscard]] CachedInstance* claim(const BufferHandle& handle,
                                                    MemorySpaceID space);

                /** @brief Counts one lease on a live instance and marks it used last. */
                void pin(CachedInstance& instance) noexcept;

                /**
                 * @brief Drops one lease; the last one frees a retired instance and one that holds
                 *        no version.
                 *
                 * A pull stays open without a lease, so its chunks are there for the next job.
                 */
                void unpin(CachedInstance& instance) noexcept;

                /**
                 * @brief Takes a live instance out of the store; it is freed now or at its last
                 *        unpin().
                 * @param pull_end What a pull into it ends as.
                 */
                void retire(CachedInstance& instance, InstanceContent pull_end) noexcept;

                /**
                 * @brief Retires every live instance of a buffer; returns whether there was one.
                 */
                bool retire_buffer(GlobalHandle id, InstanceContent pull_end) noexcept;

                /**
                 * @brief Retires the valid instances of a buffer older than the version @p kept
                 *        holds.
                 * @pre kept is live.
                 */
                void retire_older_than(const CachedInstance& kept) noexcept;

                /** @brief Retires every live instance a pull is open on. */
                void retire_pulls(InstanceContent pull_end) noexcept;

                /** @brief Retires every live instance. */
                void retire_all(InstanceContent pull_end) noexcept;

                /** @brief Counts one buffer that left at the master's word as evicted. */
                void count_eviction() noexcept;

                /** @brief Returns the bytes held, retired instances included; reads an atomic. */
                [[nodiscard]] std::uint64_t bytes() const noexcept;

                /**
                 * @brief Returns the instances evicted for room and the buffers counted; reads an
                 *        atomic.
                 */
                [[nodiscard]] std::uint64_t evictions() const noexcept;

                /** @brief Returns the budget the store was built with. */
                [[nodiscard]] const CacheBudget& budget() const noexcept;

            private:
                /**
                 * @brief Evicts the unpinned instance used longest ago, in one space or in any;
                 *        false when none is.
                 */
                [[nodiscard]] bool evict_one(std::optional<MemorySpaceID> space) noexcept;

                /**
                 * @brief Evicts until a size fits the budget of a space and of the whole; false
                 *        when it cannot.
                 */
                [[nodiscard]] bool make_room(std::uint64_t size_bytes,
                                             MemorySpaceID space) noexcept;

                /**
                 * @brief Asks the allocator, evicting in the space while it refuses; null when
                 *        nothing is left to evict.
                 */
                [[nodiscard]] void* allocate(std::uint64_t size_bytes, MemorySpaceID space);

                /**
                 * @brief Adds an unwritten live instance with a handle's id, version and size; null
                 *        without room.
                 */
                [[nodiscard]] CachedInstance* create(const BufferHandle& handle,
                                                     MemorySpaceID space);

                /** @brief Returns a retired instance's memory to the allocator and forgets it. */
                void free(CachedInstance& instance) noexcept;

                /// @brief Makes and frees the memory.
                Internal::Coherence::InstanceAllocator& allocator_;

                /// @brief The most bytes held, in all and per space.
                CacheBudget budget_;

                /// @brief The live instances of each buffer, one per space.
                std::unordered_map<GlobalHandle, std::list<CachedInstance>> live_;

                /// @brief The live instances, used longest ago first.
                std::list<CachedInstance*> recency_;

                /// @brief The instances that wait for their last lease.
                std::list<CachedInstance> retired_;

                /// @brief The bytes held in each space.
                std::unordered_map<MemorySpaceID, std::uint64_t> space_bytes_;

                /// @brief The bytes held in all.
                std::atomic<std::uint64_t> bytes_{0};

                /// @brief The instances evicted for room and the buffers released.
                std::atomic<std::uint64_t> evictions_{0};
        };

    } // namespace Distributed
} // namespace SushiRuntime
