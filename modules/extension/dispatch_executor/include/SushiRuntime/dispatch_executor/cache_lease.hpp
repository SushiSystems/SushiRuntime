/**************************************************************************/
/* cache_lease.hpp                                                        */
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
 * @file cache_lease.hpp
 * @brief Declares CacheLease, which pins the memory of one cached buffer while it lives.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class WorkerBufferCache;
        struct CachedInstance;

        /**
         * @brief Holds one pin on the memory of a cached buffer and gives it back when it goes.
         *
         * While a lease on the memory lives, the cache does not free it, evict it or pull another
         * version into it. An empty lease pins nothing. The cache outlives every lease.
         * @see modules/extension/dispatch_executor/README.md
         */
        class SUSHIRUNTIME_API CacheLease final
        {
            public:
                /** @brief Builds an empty lease. */
                CacheLease() noexcept = default;

                /** @brief Gives the pin back. */
                ~CacheLease();

                /** @brief Takes the pin of @p other, which is empty from then on. */
                CacheLease(CacheLease&& other) noexcept;

                /**
                 * @brief Gives this pin back and takes the one of @p other, which is empty from
                 *        then on.
                 */
                CacheLease& operator=(CacheLease&& other) noexcept;

                CacheLease(const CacheLease&) = delete;
                CacheLease& operator=(const CacheLease&) = delete;

                /** @brief Returns whether the lease pins memory. */
                [[nodiscard]] explicit operator bool() const noexcept;

                /**
                 * @brief Returns the address and the size of the memory; null and 0 for an empty
                 *        lease.
                 */
                [[nodiscard]] BufferView view() const noexcept;

                /**
                 * @brief Returns the memory space the memory is in.
                 * @pre The lease is not empty.
                 */
                [[nodiscard]] MemorySpaceID space() const noexcept;

                /**
                 * @brief Copies bytes of the memory to the host, whatever space the memory is in.
                 * @param offset Where the bytes start; @p destination says how many there are.
                 * @return Nothing, or why the copy failed.
                 * @pre The lease is not empty and holds every byte asked for.
                 */
                [[nodiscard]] Result<void>
                read(std::uint64_t offset,
                     SushiRuntime::span<std::byte> destination) const noexcept;

                /**
                 * @brief Records that the memory holds @p version from here on, for later inputs.
                 *
                 * Copies of an older version in other spaces leave the cache. It does nothing for
                 * memory the cache let go of meanwhile.
                 * @pre The lease is not empty.
                 */
                void commit(std::uint32_t version);

                /**
                 * @brief Records that the memory holds no version, so no later input is given it.
                 * @pre The lease is not empty.
                 */
                void discard();

                /** @brief Gives the pin back now; the lease is empty from then on. */
                void reset() noexcept;

            private:
                friend class WorkerBufferCache;

                /** @brief Holds a pin the cache has already counted. */
                CacheLease(WorkerBufferCache& cache, CachedInstance& instance) noexcept;

                /// @brief The cache the pin goes back to; null for an empty lease.
                WorkerBufferCache* cache_ = nullptr;

                /// @brief The memory pinned; null for an empty lease.
                CachedInstance* instance_ = nullptr;
        };

    } // namespace Distributed
} // namespace SushiRuntime
