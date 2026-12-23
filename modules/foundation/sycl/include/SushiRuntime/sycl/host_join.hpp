/**************************************************************************/
/* host_join.hpp                                                          */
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
 * @file host_join.hpp
 * @brief Defines submit_host_join(), which joins the events of two SYCL contexts.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/sycl_compat.hpp>

namespace SushiRuntime
{
    namespace Internal::SYCL
    {
        /**
         * @brief Submits a host task to @p queue that ends once every event of @p events has ended.
         * @param events Events of any context.
         * @return The host task's event, which work of any context may depend on.
         */
        [[nodiscard]] inline sycl::event submit_host_join(sycl::queue& queue,
                                                          const std::vector<sycl::event>& events)
        {
            return queue.submit([&events](sycl::handler& handler)
            {
                handler.depends_on(events);
                Detail::enqueue_host_task(handler, []() {});
            });
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
