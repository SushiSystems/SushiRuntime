/**************************************************************************/
/* cache_budget.cpp                                                       */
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
 * @file cache_budget.cpp
 * @brief Implements CacheBudget and plan_cache_budget().
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/cache_budget.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>

#include <SushiRuntime/task/handle_location.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        std::uint64_t CacheBudget::in_space(MemorySpaceID space) const noexcept
        {
            const std::optional<std::size_t> device = Internal::Graph::device_of_space(space);
            if (!device.has_value())
                return host_bytes;
            return *device < device_bytes.size() ? device_bytes[*device] : 0;
        }

        CacheBudget plan_cache_budget(std::uint64_t requested_bytes,
                                      SushiRuntime::span<const std::uint64_t> device_memory_bytes,
                                      std::uint64_t host_memory_bytes)
        {
            CacheBudget budget;
            budget.total_bytes = requested_bytes;
            for (const std::uint64_t memory : device_memory_bytes)
            {
                const std::uint64_t half = memory != 0 ? memory / 2 : K_UNSIZED_DEVICE_CACHE_BYTES;
                budget.device_bytes.push_back(requested_bytes != 0 ? requested_bytes : half);
                if (requested_bytes == 0)
                    budget.total_bytes += half;
            }
            budget.host_bytes = host_memory_bytes != 0
                                    ? std::min(budget.total_bytes, host_memory_bytes / 2)
                                    : budget.total_bytes;
            return budget;
        }

    } // namespace Distributed
} // namespace SushiRuntime
