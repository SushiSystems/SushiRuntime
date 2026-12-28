/**************************************************************************/
/* late_count.hpp                                                         */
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
 * @file late_count.hpp
 * @brief Declares LateCount, a run count resolved from one live source.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/detail/handle_access.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/region/liveness.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        struct LateCountAccess;

        /**
         * @brief Holds the live value a batch entry gives a host count, shared by every copy.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct EntryCountCell
        {
            /** @brief Stands for "no entry value": the count resolves from its own source. */
            static constexpr std::uint64_t K_UNSET = std::numeric_limits<std::uint64_t>::max();

            std::atomic<std::uint64_t> value{K_UNSET}; /**< The entry's value, or K_UNSET. */
        };
    } // namespace Detail

    /**
     * @brief Holds a run count resolved once per step from exactly one source.
     * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
     */
    class LateCount final
    {
        public:
            /** @brief Host provider of a live count; the type Dynamic::sized() takes. */
            using Provider = Dynamic::CountProvider;

            /**
             * @brief Builds a count that is the same on every step.
             * @param count The live count and the plan size; must fit a uint32.
             */
            [[nodiscard]] static LateCount fixed(std::size_t count)
            {
                return LateCount(count, "LateCount::fixed");
            }

            /**
             * @brief Builds a count a host provider returns, polled once per step.
             * @param capacity Plan size; the provider must not return more. Must fit a uint32.
             * @param provider Called once per step when the resolver node is submitted, on the
             *        thread that dispatches the node; must not be empty, and reads nothing that a
             *        kernel of the same run writes.
             */
            [[nodiscard]] static LateCount from_host(std::size_t capacity, Provider provider)
            {
                LateCount count(capacity, "LateCount::from_host");
                SR_VERIFY(static_cast<bool>(provider),
                          "LateCount::from_host: the provider is empty; pass a callable that "
                          "returns the live count, or use LateCount::fixed for a constant.");
                count.host_ = std::make_shared<const Provider>(std::move(provider));
                return count;
            }

            /**
             * @brief Builds a count a predecessor kernel writes, read on the device each step.
             * @param capacity Plan size; the slot must not hold more. Must fit a uint32.
             * @param slot     A graph that recorded the count refuses to run with
             *        DanglingResource once the buffer is destroyed.
             * @pre slot is not Residency::Planned, index is below slot.size(), and capacity fits
             *      a uint32.
             */
            [[nodiscard]] static LateCount from_device(std::size_t capacity,
                                                       const Buffer<std::uint32_t>& slot,
                                                       std::size_t index = 0)
            {
                LateCount count(capacity, "LateCount::from_device");
                count.slot_ =
                    Detail::checked_device_slot(slot, index, "LateCount::from_device");
                return count;
            }

            /** @brief Returns the plan size, which the live count never exceeds. */
            [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

        private:
            friend struct Detail::LateCountAccess;

            /**
             * @brief Constructs a count with no live source, so its live value is the capacity.
             * @param what The call the error message names.
             * @pre capacity fits a uint32.
             */
            LateCount(std::size_t capacity, const char* what) : capacity_(capacity)
            {
                constexpr std::size_t limit = std::numeric_limits<std::uint32_t>::max();
                SR_VERIFY(capacity <= limit,
                          (std::string(what) + ": capacity " + std::to_string(capacity) +
                           " exceeds " + std::to_string(limit) +
                           ", the largest count a uint32 live-count word holds; split the work "
                           "into counts that fit.")
                              .c_str());
            }

            /** @brief Plan size and upper bound of the live count. */
            std::size_t capacity_;

            /** @brief Host provider shared by every copy; null unless built by from_host(). */
            std::shared_ptr<const Provider> host_;

            /** @brief Slot a kernel reads the count from; set only by from_device(). */
            Detail::DeviceSlot slot_;

            /** @brief Value a batch entry gives the count; shared by every copy, its address never moves. */
            std::shared_ptr<Detail::EntryCountCell> entry_ = std::make_shared<Detail::EntryCountCell>();
    };

    /**
     * @brief Pairs a host count with the live value one batch entry gives it.
     * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
     */
    struct LateCountValue
    {
        LateCount count;   /**< A count built by fixed() or from_host(). */
        std::size_t value; /**< Its live value for the entry; at most its capacity. */
    };

    namespace Detail
    {
        /**
         * @brief Reads the source of a LateCount for the recording and resolving code.
         * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
         */
        struct LateCountAccess
        {
            /** @brief Returns the host provider, or null when the count has none. */
            static const LateCount::Provider* host(const LateCount& count) noexcept
            {
                return count.host_.get();
            }

            /** @brief Returns the device word, or null when the count has none. */
            static const std::uint32_t* slot(const LateCount& count) noexcept
            {
                const DeviceSlot& slot = count.slot_;
                return slot.words == nullptr ? nullptr : slot.words + slot.index;
            }

            /** @brief Returns the whole-buffer region a resolver of a device count reads. */
            static BufferRegion slot_region(const LateCount& count) noexcept
            {
                return BufferRegion(slot_buffer_key(count.slot_));
            }

            /** @brief Returns the observer of the device slot's buffer. */
            static const LivenessObserver& slot_life(const LateCount& count) noexcept
            {
                return count.slot_.life;
            }

            /** @brief Returns the cell a batch entry writes the count's value into. */
            static EntryCountCell& entry(const LateCount& count) noexcept
            {
                return *count.entry_;
            }
        };
    } // namespace Detail



} // namespace SushiRuntime
