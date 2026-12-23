/**************************************************************************/
/* instance_store.cpp                                                     */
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
 * @file instance_store.cpp
 * @brief Implements InstanceStore: the table of instances, the budget and the order of eviction.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include "instance_store.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor_log_category.hpp>
#include <SushiRuntime/log/logger.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        InstanceStore::InstanceStore(Internal::Coherence::InstanceAllocator& allocator,
                                     CacheBudget budget)
            : allocator_(allocator), budget_(std::move(budget))
        {

        }

        InstanceStore::~InstanceStore()
        {
            retire_all(InstanceContent::Cancelled);
            while (!retired_.empty())
                free(retired_.front());
        }

        CachedInstance* InstanceStore::find(GlobalHandle id, MemorySpaceID space) noexcept
        {
            const auto buffer = live_.find(id);
            if (buffer == live_.end())
                return nullptr;
            for (CachedInstance& instance : buffer->second)
                if (instance.space == space)
                    return &instance;
            return nullptr;
        }

        CachedInstance* InstanceStore::find(GlobalHandle id, std::uint32_t version,
                                            InstanceContent content) noexcept
        {
            const auto buffer = live_.find(id);
            if (buffer == live_.end())
                return nullptr;
            for (CachedInstance& instance : buffer->second)
                if (instance.version == version && instance.content == content)
                    return &instance;
            return nullptr;
        }

        CachedInstance* InstanceStore::claim(const BufferHandle& handle, MemorySpaceID space)
        {
            CachedInstance* const held = find(handle.id, space);
            if (held != nullptr && held->pins == 0 && held->size_bytes == handle.size_bytes)
            {
                held->content = InstanceContent::Unwritten;
                return held;
            }
            if (held != nullptr)
                retire(*held, InstanceContent::Aborted);
            return create(handle, space);
        }

        CachedInstance* InstanceStore::create(const BufferHandle& handle, MemorySpaceID space)
        {
            if (!make_room(handle.size_bytes, space))
                return nullptr;

            auto give_back = [this, space](void* address)
            {
                allocator_.release(space, address);
            };
            std::unique_ptr<void, decltype(give_back)> memory(allocate(handle.size_bytes, space),
                                                              give_back);
            if (memory == nullptr && handle.size_bytes != 0)
                return nullptr;

            std::list<CachedInstance> made(1);
            std::list<CachedInstance*> place(1, &made.front());
            std::uint64_t& space_bytes = space_bytes_[space];
            std::list<CachedInstance>& instances = live_[handle.id];

            // Nothing from here on throws, so the list of the buffer never stays empty.
            CachedInstance& instance = made.front();
            instance.id = handle.id;
            instance.space = space;
            instance.data = memory.release();
            instance.size_bytes = handle.size_bytes;
            instance.version = handle.version;
            instance.recency = place.begin();
            instances.splice(instances.end(), made);
            recency_.splice(recency_.end(), place);
            space_bytes += handle.size_bytes;
            bytes_.fetch_add(handle.size_bytes, std::memory_order_relaxed);
            return &instance;
        }

        void InstanceStore::pin(CachedInstance& instance) noexcept
        {
            ++instance.pins;
            recency_.splice(recency_.end(), recency_, instance.recency);
        }

        void InstanceStore::unpin(CachedInstance& instance) noexcept
        {
            --instance.pins;
            if (instance.pins > 0)
                return;
            if (instance.retired)
                free(instance);
            else if (instance.content == InstanceContent::Unwritten)
                retire(instance, InstanceContent::Aborted);
        }

        void InstanceStore::retire(CachedInstance& instance, InstanceContent pull_end) noexcept
        {
            const auto buffer = live_.find(instance.id);
            std::list<CachedInstance>& instances = buffer->second;
            const auto position = std::find_if(instances.begin(), instances.end(),
                                               [&instance](const CachedInstance& candidate)
                                               { return &candidate == &instance; });
            recency_.erase(instance.recency);
            retired_.splice(retired_.end(), instances, position);
            if (instances.empty())
                live_.erase(buffer);

            instance.retired = true;
            if (instance.content == InstanceContent::Pulling)
                instance.content = pull_end;
            if (instance.pins == 0)
                free(instance);
        }

        bool InstanceStore::retire_buffer(GlobalHandle id, InstanceContent pull_end) noexcept
        {
            bool found = false;
            for (auto buffer = live_.find(id); buffer != live_.end(); buffer = live_.find(id))
            {
                retire(buffer->second.front(), pull_end);
                found = true;
            }
            return found;
        }

        void InstanceStore::retire_older_than(const CachedInstance& kept) noexcept
        {
            std::list<CachedInstance>& instances = live_.find(kept.id)->second;
            for (auto position = instances.begin(); position != instances.end();)
            {
                // kept stays in the list, so the list outlives every retire() of this loop.
                CachedInstance& instance = *position++;
                if (instance.content == InstanceContent::Valid && instance.version < kept.version)
                    retire(instance, InstanceContent::Aborted);
            }
        }

        void InstanceStore::retire_pulls(InstanceContent pull_end) noexcept
        {
            for (auto position = recency_.begin(); position != recency_.end();)
            {
                CachedInstance& instance = **position++;
                if (instance.content == InstanceContent::Pulling)
                    retire(instance, pull_end);
            }
        }

        void InstanceStore::retire_all(InstanceContent pull_end) noexcept
        {
            while (!recency_.empty())
                retire(*recency_.front(), pull_end);
        }

        void InstanceStore::count_eviction() noexcept
        {
            evictions_.fetch_add(1, std::memory_order_relaxed);
        }

        std::uint64_t InstanceStore::bytes() const noexcept
        {
            return bytes_.load(std::memory_order_relaxed);
        }

        std::uint64_t InstanceStore::evictions() const noexcept
        {
            return evictions_.load(std::memory_order_relaxed);
        }

        const CacheBudget& InstanceStore::budget() const noexcept
        {
            return budget_;
        }

        bool InstanceStore::evict_one(std::optional<MemorySpaceID> space) noexcept
        {
            for (CachedInstance* const instance : recency_)
            {
                if (instance->pins > 0 || (space.has_value() && instance->space != *space))
                    continue;
                retire(*instance, InstanceContent::Aborted);
                count_eviction();
                return true;
            }
            return false;
        }

        bool InstanceStore::make_room(std::uint64_t size_bytes, MemorySpaceID space) noexcept
        {
            const std::uint64_t space_limit = budget_.in_space(space);
            if (size_bytes > budget_.total_bytes || size_bytes > space_limit)
                return false;

            const auto held = space_bytes_.find(space);
            while (held != space_bytes_.end() && size_bytes > space_limit - held->second)
                if (!evict_one(space))
                    return false;
            while (size_bytes > budget_.total_bytes - bytes())
                if (!evict_one(std::nullopt))
                    return false;
            return true;
        }

        void* InstanceStore::allocate(std::uint64_t size_bytes, MemorySpaceID space)
        {
            void* memory = nullptr;
            while (size_bytes != 0 && memory == nullptr)
            {
                const Result<void> asked = Detail::translate_exceptions(
                    [&]()
                    {
                        memory =
                            allocator_.allocate(space, static_cast<std::size_t>(size_bytes), 0);
                    });
                if (!asked)
                    SR_LOG_WARN(
                        K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                        "cannot allocate {} bytes of worker cache in memory space {}: {}; an "
                        "unused buffer makes room, or the task that needs them fails",
                        size_bytes, space.value(), asked.error().message);
                if (memory == nullptr && !evict_one(space))
                    return nullptr;
            }
            return memory;
        }

        void InstanceStore::free(CachedInstance& instance) noexcept
        {
            if (instance.data != nullptr)
                allocator_.release(instance.space, instance.data);
            space_bytes_.find(instance.space)->second -= instance.size_bytes;
            bytes_.fetch_sub(instance.size_bytes, std::memory_order_relaxed);
            retired_.remove_if([&instance](const CachedInstance& candidate)
                               { return &candidate == &instance; });
        }

    } // namespace Distributed
} // namespace SushiRuntime
