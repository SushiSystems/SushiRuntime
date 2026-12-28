/**************************************************************************/
/* step_machinery.cpp                                                     */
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
 * @file step_machinery.cpp
 * @brief Implements the member of StepMachinery that reaches a node's late bindings.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#include <SushiRuntime/api/detail/step_machinery.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <SushiRuntime/api/detail/device_fault.hpp>
#include <SushiRuntime/api/detail/late_window.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/task/late_bindings.hpp>

#include <SushiRuntime/engine_handles/late_controls_access.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            /**
             * @brief Records the window @p controls state in @p fault when the host states all of
             *        it, the step runs the node and it does not fit @p capacity.
             */
            void check_host_window(const Internal::Graph::LateBindings& controls,
                                   std::size_t capacity, std::uint32_t* fault) noexcept
            {
                if (controls.device_count != nullptr || controls.device_base != nullptr ||
                    !controls.enabled.load(std::memory_order_relaxed))
                    return;
                LateWindow window;
                window.count = controls.count.load(std::memory_order_relaxed);
                window.base = controls.base.load(std::memory_order_relaxed);
                const LiveRange live = window.live_range(capacity);
                if (!fits_capacity(live, capacity))
                    record_device_fault(fault, K_DEVICE_FAULT_WINDOW, live.base, live.count,
                                        capacity);
            }

            /** @brief Returns whether @p given holds a value for @p count or a copy of it. */
            bool is_given(const LateCount& count, const std::vector<LateCountValue>& given) noexcept
            {
                for (const LateCountValue& value : given)
                    if (&LateCountAccess::entry(value.count) == &LateCountAccess::entry(count))
                        return true;
                return false;
            }
        } // namespace

        void StepMachinery::register_binding_updater(
            std::shared_ptr<LateControls> controls, Dynamic dyn, std::size_t capacity,
            std::uint32_t* fault)
        {
            if (!DynamicAccess::when(dyn) && !DynamicAccess::count(dyn) &&
                !DynamicAccess::base(dyn))
                return;
            binding_updaters_.push_back(
                [lb = engine_controls(controls), dyn = std::move(dyn), capacity, fault]()
            {
                const Dynamic::WhenProvider& when = DynamicAccess::when(dyn);
                const Dynamic::CountProvider& count = DynamicAccess::count(dyn);
                const Dynamic::BaseProvider& base = DynamicAccess::base(dyn);
                if (when)
                    lb->enabled.store(when(), std::memory_order_relaxed);
                if (count)
                    lb->count.store(count(), std::memory_order_relaxed);
                if (base)
                    lb->base.store(base(), std::memory_order_relaxed);
                check_host_window(*lb, capacity, fault);
            });
        }

        bool StepMachinery::asks_provider(const std::vector<LateCountValue>& given) const noexcept
        {
            if (!binding_updaters_.empty())
                return true;
            for (const LateCount& count : host_counts_)
                if (!is_given(count, given))
                    return true;
            for (const StepMachinery* other : aggregated_)
                if (other->asks_provider(given))
                    return true;
            return false;
        }
    } // namespace Detail
} // namespace SushiRuntime
