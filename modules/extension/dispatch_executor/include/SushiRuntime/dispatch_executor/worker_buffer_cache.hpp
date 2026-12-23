/**************************************************************************/
/* worker_buffer_cache.hpp                                                */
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
 * @file worker_buffer_cache.hpp
 * @brief Declares WorkerBufferCache, the worker's copies of the master's shared buffers.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/dispatch_executor/cache_budget.hpp>
#include <SushiRuntime/dispatch_executor/cache_lease.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    class Clock;

    namespace Internal::Coherence
    {
        class InstanceAllocator;
    } // namespace Internal::Coherence

    namespace Internal::Memory
    {
        class HostAccess;
    } // namespace Internal::Memory

    namespace Distributed
    {
        class InstanceStore;

        /**
         * @brief Names what the cache answers when a task asks for a buffer.
         */
        enum class CacheStatus : std::uint8_t
        {
            Ready,            /**< The lease pins memory with what was asked for. */
            NeedsPull,        /**< A new pull is leased: send BUFFER_REQUEST, then wait_input(). */
            PullOpen,         /**< A pull already asked for is leased: only wait_input() is left. */
            AllocationFailed, /**< The budget or the allocator has no room; the lease is empty. */
            TimedOut,         /**< No chunk came for the idle timeout; the pull is over. */
            Aborted,          /**< BUFFER_ABORT came, a chunk did not fit, or a copy failed. */
            Cancelled,        /**< clear() ended the pull. */
        };

        /**
         * @brief Holds the buffers of a worker's tasks, each in the memory space its kernel uses.
         *
         * It assembles pulled chunks, copies a version it holds in another space instead of pulling
         * it again, and evicts what no lease pins. The bytes of a buffer move only through the
         * HostAccess, never through their address. Any thread may call it.
         * @see modules/extension/dispatch_executor/README.md
         */
        class SUSHIRUNTIME_API WorkerBufferCache final
        {
            public:
                /**
                 * @brief Builds an empty cache.
                 * @param allocator Makes the memory of each space.
                 * @param access Copies the bytes in and out.
                 * @param clock Times the idle limit of a pull. All three outlive the cache.
                 */
                WorkerBufferCache(Internal::Coherence::InstanceAllocator& allocator,
                                  Internal::Memory::HostAccess& access, CacheBudget budget,
                                  const Clock& clock);

                /** @brief Frees every buffer; no lease may be left. */
                ~WorkerBufferCache();

                WorkerBufferCache(const WorkerBufferCache&) = delete;
                WorkerBufferCache& operator=(const WorkerBufferCache&) = delete;
                WorkerBufferCache(WorkerBufferCache&&) = delete;
                WorkerBufferCache& operator=(WorkerBufferCache&&) = delete;

                /**
                 * @brief Asks for an input in a space, at exactly the handle's version.
                 *
                 * The version is found there, copied from another space, or pulled.
                 * @param lease Reset first; set unless the answer is AllocationFailed.
                 * @return Ready, NeedsPull, PullOpen or AllocationFailed.
                 */
                [[nodiscard]] CacheStatus begin_input(const BufferHandle& handle,
                                                      MemorySpaceID space, CacheLease& lease);

                /**
                 * @brief Waits until an input begin_input() answered for is in its space.
                 * @param idle_timeout Ends the pull once the last one opened and the last chunk
                 *        taken, of any buffer, are this long ago; not positive sets no limit.
                 * @param lease The one begin_input() set; it is reset unless the answer is Ready.
                 * @return Ready, AllocationFailed, TimedOut, Aborted or Cancelled.
                 */
                [[nodiscard]] CacheStatus wait_input(MemorySpaceID space,
                                                     std::chrono::milliseconds idle_timeout,
                                                     CacheLease& lease);

                /**
                 * @brief Copies one pull-reply chunk into its buffer; called per BUFFER_CHUNK.
                 *
                 * It takes the chunk an open pull at that version needs next and ignores every
                 * other one, so the streams of two requests fill one pull. A chunk that does not
                 * fit the buffer ends the pull as Aborted; the last chunk completes it.
                 */
                void accept_chunk(const Wire::BufferChunkMessage& chunk, bool last_chunk);

                /** @brief Ends the open pull of a version, if any, as Aborted. */
                void abort_transfer(GlobalHandle id, std::uint32_t version);

                /**
                 * @brief Ends every open pull as Aborted; the peer that would answer them is gone.
                 */
                void abort_transfers();

                /**
                 * @brief Pins memory in a space for an output: what the buffer has there, else new.
                 *
                 * A task that also reads the buffer gets one address for both when it asked for the
                 * input first. No input is asked for until the lease commits or discards.
                 * @param lease Reset first; set when the answer is Ready.
                 * @return Ready or AllocationFailed.
                 */
                [[nodiscard]] CacheStatus pin_output(const BufferHandle& handle,
                                                     MemorySpaceID space, CacheLease& lease);

                /**
                 * @brief Lets a buffer go for BUFFER_RELEASE; pinned memory goes with its last
                 *        lease.
                 */
                void release(GlobalHandle id);

                /**
                 * @brief Empties the cache for a new master session and ends every open pull as
                 *        Cancelled; pinned memory goes with its last lease.
                 */
                void clear();

                /** @brief Returns the bytes held in every space; reads an atomic. */
                [[nodiscard]] std::uint64_t bytes() const noexcept;

                /** @brief Returns the most bytes held in every space together. */
                [[nodiscard]] std::uint64_t budget() const noexcept;

                /**
                 * @brief Returns the copies evicted for room and the buffers released; reads an
                 *        atomic.
                 */
                [[nodiscard]] std::uint64_t evictions() const noexcept;

            private:
                friend class CacheLease;

                /** @brief Pins an instance for a new lease; called under the mutex. */
                [[nodiscard]] CacheLease lease_of(CachedInstance& instance) noexcept;

                /**
                 * @brief Joins the open pull of a version or opens one in a space; called under the
                 *        mutex.
                 */
                [[nodiscard]] CacheStatus join_or_open_pull(const BufferHandle& handle,
                                                            MemorySpaceID space, CacheLease& lease);

                /**
                 * @brief Fills new memory in a space from a lease on the same version in another
                 *        one.
                 * @return Ready, AllocationFailed, or Aborted when the copy failed.
                 */
                [[nodiscard]] CacheStatus copy_to_space(const CacheLease& source,
                                                        MemorySpaceID space, CacheLease& lease);

                /** @brief Waits until the pull into an instance ended and returns how. */
                [[nodiscard]] CacheStatus wait_for_pull(CachedInstance& instance,
                                                        std::chrono::milliseconds idle_timeout);

                /**
                 * @brief Copies a chunk into the pull that needs it next and moves the pull on;
                 *        called under the mutex.
                 * @return Nothing, or why the chunk ended the pull.
                 */
                [[nodiscard]] Result<void> take_chunk(CachedInstance& pull,
                                                      const Wire::BufferChunkMessage& chunk,
                                                      bool last_chunk);

                /** @brief Copies bytes of a pinned instance to the host. */
                [[nodiscard]] Result<void>
                read(const CachedInstance& instance, std::uint64_t offset,
                     SushiRuntime::span<std::byte> destination) const noexcept;

                /** @brief Marks a pinned instance valid at a version and lets older copies go. */
                void commit(CachedInstance& instance, std::uint32_t version);

                /** @brief Retires a pinned instance, whose bytes are of no version. */
                void discard(CachedInstance& instance);

                /** @brief Drops one pin. */
                void unpin(CachedInstance& instance) noexcept;

                /// @brief Guards the store and progress_at_.
                mutable std::mutex mutex_;

                /// @brief Wakes wait_input() on a chunk and on the end of a pull.
                std::condition_variable progress_;

                /// @brief Copies bytes between the host and an instance.
                Internal::Memory::HostAccess& access_;

                /// @brief Times the idle limit of a pull.
                const Clock& clock_;

                /// @brief Owns the memory and keeps it inside the budget.
                std::unique_ptr<InstanceStore> store_;

                /// @brief When a pull was last opened or a chunk last taken.
                std::chrono::steady_clock::time_point progress_at_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
