/**************************************************************************/
/* dynamic.hpp                                                            */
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
 * @file dynamic.hpp
 * @brief Declares Dynamic, the late-binding controls of a task, and its factories.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/detail/handle_access.hpp>
#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/delegate.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/region/liveness.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Names one word of a buffer a late-bound control's kernel reads. */
        struct DeviceSlot
        {
            const std::uint32_t* words = nullptr; /**< First element, or null for no slot. */
            GlobalHandle buffer;                  /**< Handle of the slot's buffer; null for no slot. */
            std::size_t index = 0;                /**< Element that holds the value. */
            LivenessObserver life;        /**< Observer of the buffer; empty for none. */
        };

        /** @brief Returns the dependency key of the buffer a slot lies in; null for no slot. */
        inline GlobalHandle slot_buffer_key(const DeviceSlot& slot) noexcept
        {
            return slot.buffer;
        }

        /**
         * @brief Validates a buffer slot the kernel of a late-bound control will read.
         * @see docs/architecture/ARCHITECTURE.md, "What changes between steps without a rebuild".
         * @param what The call the error message names.
         * @pre slot is not Residency::Planned and index is below slot.size().
         */
        inline DeviceSlot checked_device_slot(const Buffer<std::uint32_t>& slot,
                                              std::size_t index, const char* what)
        {
            SR_VERIFY(slot.residency() != Residency::Planned,
                      (std::string(what) +
                       ": the buffer is Residency::Planned, which has no address a kernel can "
                       "read the value from; allocate it with Residency::Device or "
                       "Residency::Host.")
                          .c_str());
            SR_VERIFY(index < slot.size(),
                      (std::string(what) + ": index " + std::to_string(index) +
                       " is out of range for a buffer of " + std::to_string(slot.size()) +
                       " elements; pass an index below " + std::to_string(slot.size()) + ".")
                          .c_str());
            return DeviceSlot{slot.data(), slot.handle(), index, HandleAccess::liveness(slot)};
        }

        struct DynamicAccess;
    } // namespace Detail

    /**
     * @brief Holds opt-in late-binding controls for a task, resolved once per step.
     * @pre A provider reads nothing that a kernel of the same run writes, since steps before may
     *      still be running when it is called.
     * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
     */
    class Dynamic final
    {
        public:
            /** @brief Bytes of inline storage each provider has. */
            static constexpr std::size_t K_PROVIDER_CAPACITY = 48;

            /** @brief Enable predicate polled once per step; false skips the node. */
            using WhenProvider  = Delegate<bool(), K_PROVIDER_CAPACITY>;

            /** @brief Size provider polled once per step; element count to iterate. */
            using CountProvider = Delegate<std::size_t(), K_PROVIDER_CAPACITY>;

            /** @brief Base provider polled once per step; first element to iterate. */
            using BaseProvider  = Delegate<std::size_t(), K_PROVIDER_CAPACITY>;

            /**
             * @brief Sets the enable predicate on a named Dynamic.
             * @param pred Called once before each step, on the thread that called run() or
             *         run_async(); false skips the node that step.
             * @return *this, for chaining.
             */
            Dynamic& when(WhenProvider pred) &
            {
                when_ = std::move(pred);
                return *this;
            }

            /**
             * @brief Sets the enable predicate while chaining inline.
             * @param pred Called once before each step, on the thread that called run() or
             *         run_async(); false skips the node that step.
             * @return This Dynamic, moved out by value into the next call.
             */
            Dynamic when(WhenProvider pred) &&
            {
                return std::move(when(std::move(pred)));
            }

            /**
             * @brief Sets the live-size provider on a named Dynamic and drops any device
             *        count.
             * @param count Called once before each step, on the thread that called run() or
             *         run_async(); must not return more than the baked capacity.
             * @return *this, for chaining.
             */
            Dynamic& sized(CountProvider count) &
            {
                count_ = std::move(count);
                count_slot_ = Detail::DeviceSlot{};
                return *this;
            }

            /**
             * @brief Sets the live-size provider while chaining inline.
             * @param count Called once before each step, on the thread that called run() or
             *         run_async(); must not return more than the baked capacity.
             * @return This Dynamic, moved out by value into the next call.
             */
            Dynamic sized(CountProvider count) &&
            {
                return std::move(sized(std::move(count)));
            }

            /**
             * @brief Points a named Dynamic at a device count and drops any sized() provider.
             * @param counter Buffer a predecessor's kernel writes the count into; a run
             *        after its destruction is refused with DanglingResource.
             * @pre counter is not Residency::Planned and index is below counter.size().
             * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
             */
            Dynamic& sized_from_device(const Buffer<std::uint32_t>& counter,
                                       std::size_t index = 0) &
            {
                count_slot_ = Detail::checked_device_slot(counter, index, "sized_from_device");
                count_ = CountProvider{};
                return *this;
            }

            /**
             * @brief Points a Dynamic at a device-written count while chaining inline.
             * @param counter Buffer a predecessor's kernel writes the count into; a run
             *        after its destruction is refused with DanglingResource.
             * @pre As the lvalue overload.
             * @return This Dynamic, moved out by value into the next call.
             */
            Dynamic sized_from_device(const Buffer<std::uint32_t>& counter,
                                      std::size_t index = 0) &&
            {
                return std::move(sized_from_device(counter, index));
            }

            /**
             * @brief Sets the first-element provider on a named Dynamic and drops any device
             *        base.
             * @param base Called once before each step, on the thread that called run() or
             *         run_async(); returns the first element to iterate.
             * @return *this, for chaining.
             */
            Dynamic& based_at(BaseProvider base) &
            {
                base_ = std::move(base);
                base_slot_ = Detail::DeviceSlot{};
                return *this;
            }

            /**
             * @brief Sets the first-element provider while chaining inline.
             * @param base Called once before each step, on the thread that called run() or
             *         run_async(); returns the first element to iterate.
             * @return This Dynamic, moved out by value into the next call.
             */
            Dynamic based_at(BaseProvider base) &&
            {
                return std::move(based_at(std::move(base)));
            }

            /**
             * @brief Points a named Dynamic at a device base and drops any based_at() provider.
             * @param slot Buffer a predecessor's kernel writes the base into; a run
             *        after its destruction is refused with DanglingResource.
             * @pre slot is not Residency::Planned and index is below slot.size().
             * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
             */
            Dynamic& based_at_device(const Buffer<std::uint32_t>& slot,
                                     std::size_t index = 0) &
            {
                base_slot_ = Detail::checked_device_slot(slot, index, "based_at_device");
                base_ = BaseProvider{};
                return *this;
            }

            /**
             * @brief Points a Dynamic at a device-written base while chaining inline.
             * @param slot Buffer a predecessor's kernel writes the base into; a run
             *        after its destruction is refused with DanglingResource.
             * @pre As the lvalue overload.
             * @return This Dynamic, moved out by value into the next call.
             */
            Dynamic based_at_device(const Buffer<std::uint32_t>& slot,
                                    std::size_t index = 0) &&
            {
                return std::move(based_at_device(slot, index));
            }

        private:
            friend struct Detail::DynamicAccess;

            /** @brief Enable predicate; empty means the node is always enabled. */
            WhenProvider when_;

            /** @brief Host size provider; empty means the full baked range. */
            CountProvider count_;

            /** @brief Slot of a device-written live count; set only while count_ is empty. */
            Detail::DeviceSlot count_slot_;

            /** @brief Host base provider; empty means element zero. */
            BaseProvider base_;

            /** @brief Slot of a device-written live base; set only while base_ is empty. */
            Detail::DeviceSlot base_slot_;
    };

    namespace Detail
    {
        /**
         * @brief Reads the controls of a Dynamic for the recording and stepping code.
         * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
         */
        struct DynamicAccess
        {
            /** @brief Returns the enable predicate; empty when none was set. */
            static const Dynamic::WhenProvider& when(const Dynamic& dynamic) noexcept
            {
                return dynamic.when_;
            }

            /** @brief Returns the host size provider; empty when none was set. */
            static const Dynamic::CountProvider& count(const Dynamic& dynamic) noexcept
            {
                return dynamic.count_;
            }

            /** @brief Returns the host base provider; empty when none was set. */
            static const Dynamic::BaseProvider& base(const Dynamic& dynamic) noexcept
            {
                return dynamic.base_;
            }

            /** @brief Returns the device count slot; its words are null when none was set. */
            static const DeviceSlot& count_slot(const Dynamic& dynamic) noexcept
            {
                return dynamic.count_slot_;
            }

            /** @brief Returns the device base slot; its words are null when none was set. */
            static const DeviceSlot& base_slot(const Dynamic& dynamic) noexcept
            {
                return dynamic.base_slot_;
            }
        };
    } // namespace Detail

    /**
     * @brief Builds a Dynamic that enables its node only while @p pred is true.
     * @param pred Called once before each step, on the thread that called run() or
     *         run_async(); false skips the node that step.
     * @return A Dynamic carrying the predicate, ready to pass to add().
     */
    [[nodiscard]] inline Dynamic when(Dynamic::WhenProvider pred)
    {
        return Dynamic().when(std::move(pred));
    }

    /**
     * @brief Builds a Dynamic that sets its node's live iteration size per step.
     * @param count Called once before each step, on the thread that called run() or
     *         run_async(); must not return more than the baked capacity.
     * @return A Dynamic carrying the size provider, ready to pass to add().
     */
    [[nodiscard]] inline Dynamic sized(Dynamic::CountProvider count)
    {
        return Dynamic().sized(std::move(count));
    }

    /**
     * @brief Builds a Dynamic whose size comes from a count the device produced.
     * @param counter Buffer a predecessor's kernel writes the count into; a run
     *        after its destruction is refused with DanglingResource.
     * @pre counter is not Residency::Planned and index is below counter.size().
     * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
     */
    [[nodiscard]] inline Dynamic sized_from_device(const Buffer<std::uint32_t>& counter,
                                                   std::size_t index = 0)
    {
        return Dynamic().sized_from_device(counter, index);
    }

    /**
     * @brief Builds a Dynamic whose node starts at a per-step element offset.
     * @param base Called once before each step, on the thread that called run() or
     *         run_async(); returns the first element to iterate.
     * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
     */
    [[nodiscard]] inline Dynamic based_at(Dynamic::BaseProvider base)
    {
        return Dynamic().based_at(std::move(base));
    }

    /**
     * @brief Builds a Dynamic whose base comes from a slot the device wrote.
     * @param slot Buffer a predecessor's kernel writes the base into; a run after
     *        its destruction is refused with DanglingResource.
     * @pre slot is not Residency::Planned and index is below slot.size().
     * @see modules/surface/api/include/SushiRuntime/api/vocabulary/README.md
     */
    [[nodiscard]] inline Dynamic based_at_device(const Buffer<std::uint32_t>& slot,
                                                 std::size_t index = 0)
    {
        return Dynamic().based_at_device(slot, index);
    }



} // namespace SushiRuntime
