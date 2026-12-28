/**************************************************************************/
/* queue_marker.hpp                                                       */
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
 * @file queue_marker.hpp
 * @brief Defines submit_queue_marker(), whose event tells when an in-order queue got to it.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/host_join.hpp>

namespace SushiRuntime
{
    namespace Internal::SYCL
    {
        /**
         * @brief Submits a command that does no work to @p queue and returns its event, which ends
         *        once everything submitted to the queue before it has ended.
         * @pre @p queue runs in order.
         */
        [[nodiscard]] inline sycl::event submit_queue_marker(sycl::queue& queue)
        {
#if defined(SYCL_EXT_ONEAPI_ENQUEUE_BARRIER)
            return queue.ext_oneapi_submit_barrier();
#else
            return submit_host_join(queue, {});
#endif
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
