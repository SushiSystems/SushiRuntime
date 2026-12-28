/**************************************************************************/
/* late_count_resolution.hpp                                              */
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
 * @file late_count_resolution.hpp
 * @brief Declares the helpers that register a LateCount's reads and read its live value.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/api/detail/device_fault.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/region/liveness.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Appends the read and the observer of a device count's slot.
         * @param reads Gains the region of the slot's buffer when the count has a slot.
         * @param lives Gains the observer of that buffer when it watches an allocation.
         * @return True when the count is read from a device slot.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        inline bool gather_device_read(const LateCount& count,
                                       std::vector<BufferRegion>& reads,
                                       std::vector<LivenessObserver>& lives)
        {
            if (LateCountAccess::slot(count) == nullptr)
                return false;
            reads.push_back(LateCountAccess::slot_region(count));
            const LivenessObserver& life = LateCountAccess::slot_life(count);
            if (!life.expired())
                lives.push_back(life);
            return true;
        }

        /**
         * @brief Names where one LateCount's live value comes from, in a form a kernel carries.
         */
        struct LiveCountSource
        {
            const std::uint32_t* slot = nullptr; /**< Device-written word, or null. */
            std::size_t host_live = 0;           /**< The live count when @c slot is null. */
            std::size_t capacity = 0;            /**< Bound a device value must not exceed. */
        };

        /**
         * @brief Resolves a LateCount's host side and names its device slot without reading it.
         * @param fault The node's fault record, which takes K_DEVICE_FAULT_LATE_COUNT.
         * @return The source a resolver kernel reads; a host count above the capacity is a
         *         fault and resolves to zero, as read_live_count() does on the device.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        [[nodiscard]] inline LiveCountSource late_count_source(
            const LateCount& count, std::uint32_t* fault)
        {
            LiveCountSource source;
            source.capacity = count.capacity();
            source.slot = LateCountAccess::slot(count);
            if (source.slot != nullptr)
                return source;

            // A batch entry's value, written between entries, stands in for the count's own source.
            const std::uint64_t entry =
                LateCountAccess::entry(count).value.load(std::memory_order_acquire);
            const LateCount::Provider* host = LateCountAccess::host(count);
            if (entry != EntryCountCell::K_UNSET)
                source.host_live = static_cast<std::size_t>(entry);
            else
                source.host_live = (host != nullptr) ? (*host)() : source.capacity;
            if (source.host_live > source.capacity)
            {
                record_device_fault(fault, K_DEVICE_FAULT_LATE_COUNT, 0, source.host_live,
                                    source.capacity);
                source.host_live = 0;
            }
            return source;
        }

        /**
         * @brief Gives a host count the live value of the batch entry about to run.
         * @pre The count has no device slot, and every step that resolves an earlier value has
         *      submitted its resolver.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        inline void write_entry_count(const LateCount& count, std::size_t value) noexcept
        {
            LateCountAccess::entry(count).value.store(static_cast<std::uint64_t>(value),
                                                      std::memory_order_release);
        }

        /**
         * @brief Returns a host count to its own source, after the last step of a batch entry.
         * @pre Every step that resolves the entry's value has submitted its resolver.
         */
        inline void clear_entry_count(const LateCount& count) noexcept
        {
            LateCountAccess::entry(count).value.store(EntryCountCell::K_UNSET,
                                                      std::memory_order_release);
        }

        /**
         * @brief Reads a live count on the device; one over capacity faults and yields zero.
         * @param source Where the count lives, from late_count_source().
         * @param fault  The resolver's fault record; null only when @p source has no slot.
         * @return The live count, never above @p source.capacity.
         */
        inline std::size_t read_live_count(const LiveCountSource& source,
                                           std::uint32_t* fault) noexcept
        {
            if (source.slot == nullptr)
                return source.host_live;
            const std::size_t live = static_cast<std::size_t>(*source.slot);
            if (live <= source.capacity)
                return live;
            record_device_fault(fault, K_DEVICE_FAULT_LATE_COUNT, 0, live, source.capacity);
            return 0;
        }
    } // namespace Detail
} // namespace SushiRuntime
