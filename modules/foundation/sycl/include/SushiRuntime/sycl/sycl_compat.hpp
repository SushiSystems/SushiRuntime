/**************************************************************************/
/* sycl_compat.hpp                                                        */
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
 * @file sycl_compat.hpp
 * @brief Declares helpers that hide host-task and USM differences between SYCL toolchains.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <type_traits>
#include <utility>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Detects whether a SYCL command group handler exposes host_task. */
        template <class Handler, class Fn, class = void>
        struct has_host_task : std::false_type {};

        template <class Handler, class Fn>
        struct has_host_task<Handler, Fn,
            std::void_t<decltype(std::declval<Handler&>().host_task(std::declval<Fn>()))>>
            : std::true_type {};

        template <class Handler, class Fn>
        inline constexpr bool has_host_task_v = has_host_task<Handler, Fn>::value;

        /** @brief Enqueues a host-side callable through whichever mechanism the toolchain has. */
        template <class Handler, class Fn>
        inline void enqueue_host_task(Handler& h, Fn&& function)
        {
            if constexpr (has_host_task_v<Handler, Fn>)
            {
                h.host_task(std::forward<Fn>(function));
            }
            else
            {
                // AdaptiveCpp path: the interop_handle argument is unused and accepted generically.
                h.AdaptiveCpp_enqueue_custom_operation(
                    [function = std::forward<Fn>(function)](auto&&) mutable { function(); });
            }
        }

        /** @brief Returns whether SYCL reports every allocation of @p device as host USM. */
        [[nodiscard]] inline bool reports_only_host_usm(const sycl::device& device)
        {
#if defined(SYCL_IMPLEMENTATION_ACPP)
            return device.is_cpu();
#else
            static_cast<void>(device);
            return false;
#endif
        }
    } // namespace Detail
} // namespace SushiRuntime
