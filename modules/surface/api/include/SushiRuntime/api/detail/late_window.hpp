/**************************************************************************/
/* late_window.hpp                                                        */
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
 * @file late_window.hpp
 * @brief Declares the launch of a late-bound node over its live window.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/detail/device_fault.hpp>
#include <SushiRuntime/api/detail/device_pass.hpp>
#include <SushiRuntime/api/detail/late_controls.hpp>
#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Index of the enabled flag within LateWindow::words. */
        constexpr std::size_t K_LATE_WORD_ENABLED = 0;

        /** @brief Index of the host count, or the rest-of-capacity sentinel, within LateWindow::words. */
        constexpr std::size_t K_LATE_WORD_COUNT = 1;

        /** @brief Index of the host base within LateWindow::words. */
        constexpr std::size_t K_LATE_WORD_BASE = 2;

        /** @brief The host count that stands for the rest of the capacity from the base. */
        constexpr std::uint64_t K_LATE_REST_OF_CAPACITY = ~std::uint64_t{0};

        /**
         * @brief Holds the half-open element window a late-bound node iterates this step.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct LiveRange
        {
            std::size_t base = 0;
            std::size_t count = 0;
        };

        /** @brief Returns whether @p range lies within @p capacity elements. */
        [[nodiscard]] constexpr bool fits_capacity(LiveRange range, std::size_t capacity) noexcept
        {
            return range.base <= capacity && range.count <= capacity - range.base;
        }

        /**
         * @brief Holds what a late-bound node's per-step controls say at one submit; the host or a
         *        kernel resolves it.
         *
         * A control comes from the node's device slot when it has one, else from the words of a
         * recording, else from the value the host held at the submit.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct LateWindow
        {
            std::uint64_t count = K_LATE_REST_OF_CAPACITY; /**< Host count, or the sentinel. */
            std::uint64_t base = 0;                        /**< Host base. */
            const std::uint32_t* count_slot = nullptr;     /**< Device-written count, or null. */
            const std::uint32_t* base_slot = nullptr;      /**< Device-written base, or null. */
            const std::uint64_t* words = nullptr;          /**< Words of a recording, or null. */

            /** @brief Returns whether a predecessor writes the count or the base on the device. */
            [[nodiscard]] bool has_slot() const noexcept
            {
                return count_slot != nullptr || base_slot != nullptr;
            }

            /** @brief Returns whether this step runs the node; only a recording's words say no. */
            [[nodiscard]] bool is_enabled() const noexcept
            {
                return words == nullptr || words[K_LATE_WORD_ENABLED] != 0;
            }

            /** @brief Returns the window over @p capacity elements, which it may not fit. */
            [[nodiscard]] LiveRange live_range(std::size_t capacity) const noexcept
            {
                const std::uint64_t host_base = words != nullptr ? words[K_LATE_WORD_BASE] : base;
                const std::uint64_t host_count =
                    words != nullptr ? words[K_LATE_WORD_COUNT] : count;
                LiveRange live;
                live.base = static_cast<std::size_t>(base_slot != nullptr ? *base_slot : host_base);
                if (count_slot != nullptr)
                    live.count = static_cast<std::size_t>(*count_slot);
                else if (host_count != K_LATE_REST_OF_CAPACITY)
                    live.count = static_cast<std::size_t>(host_count);
                else
                    live.count = live.base < capacity ? capacity - live.base : 0;
                return live;
            }
        };

        /**
         * @brief Reads a node's per-step controls once, for the submit of one step.
         * @param controls Not null.
         * @return The host count and base, and the address of each device slot the node has, as
         *         the dispatching node's pointer table bound it on its device.
         */
        [[nodiscard]] SUSHIRUNTIME_API LateWindow read_late_window(
            const LateControls* controls) noexcept;

        /**
         * @brief Submits a late-bound node's kernel over its live range, or an empty kernel
         *        for none.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        template <class F>
        inline void submit_live_range(sycl::handler& h, LiveRange range, const F& kernel)
        {
            require_device_pass<F>();
            if (range.count == 0)
            {
                h.single_task([]() {});
                return;
            }
            // The base offset is applied here, so kernels always receive absolute indices.
            const std::size_t base = range.base;
            h.parallel_for(sycl::range<1>(range.count),
                           [kernel, base](sycl::id<1> i) { kernel(base + i[0]); });
        }

        /**
         * @brief Submits a late-bound node at its capacity: each work-item resolves the window on
         *        the device and runs the kernel on its element of it, or returns past it.
         * @param fault Receives a window that does not fit; null when the host has checked it.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        template <class F>
        inline void submit_at_capacity(sycl::handler& h, const LateWindow& window,
                                       std::size_t capacity, std::uint32_t* fault, const F& kernel)
        {
            require_device_pass<F>();
            // One work-item even at capacity zero, so a fault there is still recorded.
            h.parallel_for(sycl::range<1>(capacity == 0 ? 1 : capacity),
                           [window, capacity, fault, kernel](sycl::id<1> i)
            {
                if (!window.is_enabled())
                    return;
                const LiveRange live = window.live_range(capacity);
                if (!fits_capacity(live, capacity))
                {
                    if (i[0] == 0)
                        record_device_fault(fault, K_DEVICE_FAULT_WINDOW, live.base, live.count,
                                            capacity);
                    return;
                }
                if (i[0] < live.count)
                    kernel(live.base + i[0]);
            });
        }

        /**
         * @brief Submits a late-bound node: over its live range when the host knows it, and at
         *        its capacity for a recording and for a window with a device slot.
         * @param controls Not null; read through read_late_window() only.
         * @param capacity Work-items a node launched at its capacity has.
         * @param fault Not null; receives a device-sized window that does not fit.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        template <class F>
        inline void submit_late_window(sycl::handler& h,
                                       const LateControls* controls,
                                       std::size_t capacity, std::uint32_t* fault,
                                       const F& kernel)
        {
            require_device_pass<F>();
            const LateWindow window = read_late_window(controls);
            if (window.words != nullptr || window.has_slot())
            {
                submit_at_capacity(h, window, capacity, window.has_slot() ? fault : nullptr,
                                   kernel);
                return;
            }
            const LiveRange live = window.live_range(capacity);
            submit_live_range(h, fits_capacity(live, capacity) ? live : LiveRange{}, kernel);
        }

        /**
         * @brief Runs a late-bound node on the calling thread over the window submit_late_window()
         *        launches: a device slot is host memory on a host runtime, so it is read here.
         * @pre fault is not null.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        template <class F>
        inline void run_late_window_on_host(const LateControls* controls, std::size_t capacity,
                                            std::uint32_t* fault, const F& kernel)
        {
            const LateWindow window = read_late_window(controls);
            const LiveRange live = window.live_range(capacity);
            if (!fits_capacity(live, capacity))
            {
                if (window.has_slot())
                    record_device_fault(fault, K_DEVICE_FAULT_WINDOW, live.base, live.count,
                                        capacity);
                return;
            }
            for (std::size_t i = 0; i < live.count; ++i)
                kernel(live.base + i);
        }
    } // namespace Detail
} // namespace SushiRuntime
