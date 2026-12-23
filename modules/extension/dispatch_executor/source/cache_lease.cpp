/**************************************************************************/
/* cache_lease.cpp                                                        */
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
 * @file cache_lease.cpp
 * @brief Implements CacheLease over the cache that counts its pin.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/cache_lease.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

#include "cached_instance.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        CacheLease::CacheLease(WorkerBufferCache& cache, CachedInstance& instance) noexcept
            : cache_(&cache), instance_(&instance)
        {

        }

        CacheLease::~CacheLease()
        {
            reset();
        }

        CacheLease::CacheLease(CacheLease&& other) noexcept
            : cache_(std::exchange(other.cache_, nullptr)),
              instance_(std::exchange(other.instance_, nullptr))
        {

        }

        CacheLease& CacheLease::operator=(CacheLease&& other) noexcept
        {
            if (this == &other)
                return *this;
            reset();
            cache_ = std::exchange(other.cache_, nullptr);
            instance_ = std::exchange(other.instance_, nullptr);
            return *this;
        }

        CacheLease::operator bool() const noexcept
        {
            return instance_ != nullptr;
        }

        BufferView CacheLease::view() const noexcept
        {
            BufferView view;
            if (instance_ != nullptr)
            {
                view.data = instance_->data;
                view.size_bytes = static_cast<std::size_t>(instance_->size_bytes);
            }
            return view;
        }

        MemorySpaceID CacheLease::space() const noexcept
        {
            return instance_->space;
        }

        Result<void> CacheLease::read(std::uint64_t offset,
                                      SushiRuntime::span<std::byte> destination) const noexcept
        {
            return cache_->read(*instance_, offset, destination);
        }

        void CacheLease::commit(std::uint32_t version)
        {
            cache_->commit(*instance_, version);
        }

        void CacheLease::discard()
        {
            cache_->discard(*instance_);
        }

        void CacheLease::reset() noexcept
        {
            if (instance_ == nullptr)
                return;
            cache_->unpin(*instance_);
            cache_ = nullptr;
            instance_ = nullptr;
        }

    } // namespace Distributed
} // namespace SushiRuntime
