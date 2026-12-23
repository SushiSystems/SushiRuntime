/**************************************************************************/
/* cache_budget.hpp                                                       */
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
 * @file cache_budget.hpp
 * @brief Declares CacheBudget, the most bytes a worker's cache keeps, and plan_cache_budget().
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds the bytes the cache may keep on a device that reports no memory size. */
        inline constexpr std::uint64_t K_UNSIZED_DEVICE_CACHE_BYTES = 1024ull * 1024ull * 1024ull;

        /**
         * @brief Holds the most bytes the cache keeps: in all, and in each memory space.
         */
        struct CacheBudget
        {
            /** @brief Most bytes held in every space together. */
            std::uint64_t total_bytes = 0;

            /** @brief Most bytes held in host memory, which is pinned. */
            std::uint64_t host_bytes = 0;

            /** @brief Most bytes held on each device, by device index. */
            std::vector<std::uint64_t> device_bytes;

            /**
             * @brief Returns the most bytes held in @p space; 0 for a device the budget does not
             *        name.
             */
            [[nodiscard]] SUSHIRUNTIME_API std::uint64_t
            in_space(MemorySpaceID space) const noexcept;
        };

        /**
         * @brief Returns the budget of a worker's cache: a request is the total, and each device
         *        may hold all of it; with none a device gives half its memory and the total is
         *        their sum. Host memory gives at most half of itself.
         * @param requested_bytes The total asked for; 0 asks for none.
         * @param device_memory_bytes The memory of each device; 0 for one that reports no size.
         * @param host_memory_bytes The physical memory of the machine; 0 when it is not known.
         */
        [[nodiscard]] SUSHIRUNTIME_API CacheBudget
        plan_cache_budget(std::uint64_t requested_bytes,
                          SushiRuntime::span<const std::uint64_t> device_memory_bytes,
                          std::uint64_t host_memory_bytes);

    } // namespace Distributed
} // namespace SushiRuntime
