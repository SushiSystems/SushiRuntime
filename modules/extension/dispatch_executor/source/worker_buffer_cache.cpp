/**************************************************************************/
/* worker_buffer_cache.cpp                                                */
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
 * @file worker_buffer_cache.cpp
 * @brief Implements WorkerBufferCache: the pulls, the copies between spaces and the leases.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor_log_category.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/memory/host_access.hpp>
#include <SushiRuntime/task/handle_location.hpp>

#include "cached_instance.hpp"
#include "instance_store.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Holds the bytes that pass through the host at once on the way between two
             *        devices.
             */
            constexpr std::size_t K_STAGING_BYTES = 4u * 1024u * 1024u;

            /**
             * @brief Returns the device that copies an instance's bytes; any serves for host
             *        memory.
             */
            [[nodiscard]] std::size_t device_of(const CachedInstance& instance) noexcept
            {
                return Internal::Graph::device_of_space(instance.space).value_or(0);
            }

            /** @brief Returns the answer to a waiter whose instance no pull writes any more. */
            [[nodiscard]] CacheStatus status_of(InstanceContent content) noexcept
            {
                switch (content)
                {
                    case InstanceContent::Valid:
                        return CacheStatus::Ready;
                    case InstanceContent::TimedOut:
                        return CacheStatus::TimedOut;
                    case InstanceContent::Cancelled:
                        return CacheStatus::Cancelled;
                    case InstanceContent::Unwritten:
                    case InstanceContent::Pulling:
                    case InstanceContent::Aborted:
                        break;
                }
                return CacheStatus::Aborted;
            }

            /**
             * @brief Returns whether the next chunk of a pull ends inside its buffer, and the last
             *        one at its end.
             */
            [[nodiscard]] bool fits(const CachedInstance& pull,
                                    const Wire::BufferChunkMessage& chunk, bool last_chunk) noexcept
            {
                const std::uint64_t left = pull.size_bytes - pull.next_offset;
                const bool ends_well = !last_chunk || chunk.data.size() == left;
                return chunk.handle.size_bytes == pull.size_bytes && chunk.data.size() <= left &&
                       ends_well;
            }

            /**
             * @brief Copies every byte of an instance into one of the same size in another space.
             */
            [[nodiscard]] Result<void> copy_instance(Internal::Memory::HostAccess& access,
                                                     const CachedInstance& source,
                                                     const CachedInstance& target)
            {
                const std::size_t bytes = static_cast<std::size_t>(target.size_bytes);
                if (source.space == Internal::Graph::host_memory_space())
                    return access.write(device_of(target), target.data, source.data, bytes);
                if (target.space == Internal::Graph::host_memory_space())
                    return access.read(device_of(source), target.data, source.data, bytes);

                std::vector<std::byte> staging(std::min(bytes, K_STAGING_BYTES));
                for (std::size_t offset = 0; offset < bytes; offset += staging.size())
                {
                    const std::size_t length = std::min(staging.size(), bytes - offset);
                    Result<void> moved =
                        access.read(device_of(source), staging.data(),
                                    static_cast<const std::byte*>(source.data) + offset, length);
                    if (moved)
                        moved = access.write(device_of(target),
                                             static_cast<std::byte*>(target.data) + offset,
                                             staging.data(), length);
                    if (!moved)
                        return moved;
                }
                return {};
            }
        } // namespace

        WorkerBufferCache::WorkerBufferCache(Internal::Coherence::InstanceAllocator& allocator,
                                             Internal::Memory::HostAccess& access,
                                             CacheBudget budget, const Clock& clock)
            : access_(access),
              clock_(clock),
              store_(std::make_unique<InstanceStore>(allocator, std::move(budget)))
        {

        }

        WorkerBufferCache::~WorkerBufferCache() = default;

        CacheStatus WorkerBufferCache::begin_input(const BufferHandle& handle, MemorySpaceID space,
                                                   CacheLease& lease)
        {
            lease.reset();
            CacheLease elsewhere;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                CachedInstance* const held = store_->find(handle.id, space);
                if (held != nullptr && held->holds(handle))
                {
                    lease = lease_of(*held);
                    return CacheStatus::Ready;
                }

                CachedInstance* const other =
                    store_->find(handle.id, handle.version, InstanceContent::Valid);
                if (other == nullptr || !other->holds(handle))
                    return join_or_open_pull(handle, space, lease);
                elsewhere = lease_of(*other);
            }

            const CacheStatus copied = copy_to_space(elsewhere, space, lease);
            if (copied != CacheStatus::Aborted)
                return copied;

            const std::lock_guard<std::mutex> lock(mutex_);
            return join_or_open_pull(handle, space, lease);
        }

        CacheStatus WorkerBufferCache::wait_input(MemorySpaceID space,
                                                  std::chrono::milliseconds idle_timeout,
                                                  CacheLease& lease)
        {
            const CacheStatus pulled = wait_for_pull(*lease.instance_, idle_timeout);
            if (pulled != CacheStatus::Ready)
            {
                lease.reset();
                return pulled;
            }
            if (lease.space() == space)
                return pulled;

            // The pull that was open already went into another space.
            const CacheLease elsewhere = std::move(lease);
            return copy_to_space(elsewhere, space, lease);
        }

        void WorkerBufferCache::accept_chunk(const Wire::BufferChunkMessage& chunk, bool last_chunk)
        {
            if (chunk.purpose != Wire::ChunkPurpose::PullReply)
                return;

            Result<void> taken;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                CachedInstance* const pull = store_->find(chunk.handle.id, chunk.handle.version,
                                                          InstanceContent::Pulling);
                if (pull == nullptr || chunk.offset != pull->next_offset)
                    return;
                taken = take_chunk(*pull, chunk, last_chunk);
                if (!taken)
                    store_->retire(*pull, InstanceContent::Aborted);
            }

            progress_.notify_all();
            if (!taken)
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "pull of buffer {} version {} ended at offset {}: {}; a task that waits for "
                    "it fails as input unavailable",
                    chunk.handle.id.to_low_word(), chunk.handle.version, chunk.offset,
                    taken.error().message);
        }

        void WorkerBufferCache::abort_transfer(GlobalHandle id, std::uint32_t version)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                CachedInstance* const pull = store_->find(id, version, InstanceContent::Pulling);
                if (pull == nullptr)
                    return;
                store_->retire(*pull, InstanceContent::Aborted);
            }
            progress_.notify_all();
        }

        void WorkerBufferCache::abort_transfers()
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                store_->retire_pulls(InstanceContent::Aborted);
            }
            progress_.notify_all();
        }

        CacheStatus WorkerBufferCache::pin_output(const BufferHandle& handle, MemorySpaceID space,
                                                  CacheLease& lease)
        {
            lease.reset();
            const std::lock_guard<std::mutex> lock(mutex_);
            CachedInstance* output = store_->find(handle.id, space);
            const bool usable = output != nullptr && output->size_bytes == handle.size_bytes &&
                                output->content != InstanceContent::Pulling;
            if (!usable)
                output = store_->claim(handle, space);
            if (output == nullptr)
                return CacheStatus::AllocationFailed;
            lease = lease_of(*output);
            return CacheStatus::Ready;
        }

        void WorkerBufferCache::release(GlobalHandle id)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (!store_->retire_buffer(id, InstanceContent::Aborted))
                    return;
                store_->count_eviction();
            }
            progress_.notify_all();
        }

        void WorkerBufferCache::clear()
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                store_->retire_all(InstanceContent::Cancelled);
            }
            progress_.notify_all();
        }

        std::uint64_t WorkerBufferCache::bytes() const noexcept
        {
            return store_->bytes();
        }

        std::uint64_t WorkerBufferCache::budget() const noexcept
        {
            return store_->budget().total_bytes;
        }

        std::uint64_t WorkerBufferCache::evictions() const noexcept
        {
            return store_->evictions();
        }

        CacheLease WorkerBufferCache::lease_of(CachedInstance& instance) noexcept
        {
            store_->pin(instance);
            return CacheLease(*this, instance);
        }

        CacheStatus WorkerBufferCache::join_or_open_pull(const BufferHandle& handle,
                                                         MemorySpaceID space, CacheLease& lease)
        {
            CachedInstance* const open =
                store_->find(handle.id, handle.version, InstanceContent::Pulling);
            if (open != nullptr && open->size_bytes == handle.size_bytes)
            {
                lease = lease_of(*open);
                return CacheStatus::PullOpen;
            }

            CachedInstance* const target = store_->claim(handle, space);
            if (target == nullptr)
                return CacheStatus::AllocationFailed;
            target->version = handle.version;
            target->content = InstanceContent::Pulling;
            target->next_offset = 0;
            progress_at_ = steady_time(clock_);
            lease = lease_of(*target);
            return CacheStatus::NeedsPull;
        }

        CacheStatus WorkerBufferCache::copy_to_space(const CacheLease& source, MemorySpaceID space,
                                                     CacheLease& lease)
        {
            const CachedInstance& from = *source.instance_;
            BufferHandle handle;
            handle.id = from.id;
            handle.size_bytes = from.size_bytes;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                handle.version = from.version;
                CachedInstance* const target = store_->claim(handle, space);
                if (target == nullptr)
                    return CacheStatus::AllocationFailed;
                lease = lease_of(*target);
            }

            CachedInstance& target = *lease.instance_;
            const Result<void> copied = copy_instance(access_, from, target);
            if (!copied)
            {
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "cannot copy buffer {} version {} from memory space {} to {}: {}; it is "
                    "pulled from the master, or its task fails",
                    handle.id.to_low_word(), handle.version, from.space.value(), space.value(),
                    copied.error().message);
                lease.reset();
                return CacheStatus::Aborted;
            }

            const std::lock_guard<std::mutex> lock(mutex_);
            target.version = handle.version;
            target.content = InstanceContent::Valid;
            return CacheStatus::Ready;
        }

        CacheStatus WorkerBufferCache::wait_for_pull(CachedInstance& instance,
                                                     std::chrono::milliseconds idle_timeout)
        {
            const bool bounded = idle_timeout > std::chrono::milliseconds::zero();
            std::unique_lock<std::mutex> lock(mutex_);
            while (instance.content == InstanceContent::Pulling)
            {
                if (!bounded)
                {
                    progress_.wait(lock);
                    continue;
                }

                const std::chrono::steady_clock::duration left =
                    progress_at_ + idle_timeout - steady_time(clock_);
                if (left > std::chrono::steady_clock::duration::zero())
                {
                    progress_.wait_for(lock, left);
                    continue;
                }

                store_->retire(instance, InstanceContent::TimedOut);
                progress_.notify_all();
            }
            return status_of(instance.content);
        }

        Result<void> WorkerBufferCache::take_chunk(CachedInstance& pull,
                                                   const Wire::BufferChunkMessage& chunk,
                                                   bool last_chunk)
        {
            if (!fits(pull, chunk, last_chunk))
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a chunk of " + std::to_string(chunk.data.size()) +
                                            " bytes does not fit the buffer's " +
                                            std::to_string(pull.size_bytes) + " bytes"});

            Result<void> written = access_.write(
                device_of(pull), static_cast<std::byte*>(pull.data) + pull.next_offset,
                chunk.data.data(), chunk.data.size());
            if (!written)
                return written;
            pull.next_offset += chunk.data.size();
            if (last_chunk)
                pull.content = InstanceContent::Valid;
            progress_at_ = steady_time(clock_);
            return written;
        }

        Result<void>
        WorkerBufferCache::read(const CachedInstance& instance, std::uint64_t offset,
                                SushiRuntime::span<std::byte> destination) const noexcept
        {
            return access_.read(device_of(instance), destination.data(),
                                static_cast<const std::byte*>(instance.data) + offset,
                                destination.size());
        }

        void WorkerBufferCache::commit(CachedInstance& instance, std::uint32_t version)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (instance.retired)
                return;
            instance.version = version;
            instance.content = InstanceContent::Valid;
            store_->retire_older_than(instance);
        }

        void WorkerBufferCache::discard(CachedInstance& instance)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (!instance.retired)
                store_->retire(instance, InstanceContent::Aborted);
        }

        void WorkerBufferCache::unpin(CachedInstance& instance) noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            store_->unpin(instance);
        }

    } // namespace Distributed
} // namespace SushiRuntime
