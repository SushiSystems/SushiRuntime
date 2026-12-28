/**************************************************************************/
/* event_wait.hpp                                                         */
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
 * @file event_wait.hpp
 * @brief Defines how the library waits for a SYCL event: by asking for its status.
 * @see modules/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <thread>
#include <vector>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::SYCL
    {
        /** @brief Tells whether submitted work advances with no thread waiting for its event. */
#if defined(SYCL_IMPLEMENTATION_ACPP)
        inline constexpr bool K_ADVANCES_UNWAITED = false;
#else
        inline constexpr bool K_ADVANCES_UNWAITED = true;
#endif

        /** @brief Returns whether the work behind @p event has neither ended nor failed. */
        [[nodiscard]] inline bool is_pending(const sycl::event& event)
        {
            const auto status = event.get_info<sycl::info::event::command_execution_status>();
            return status == sycl::info::event_command_status::submitted ||
                   status == sycl::info::event_command_status::running;
        }

        /** @brief Returns once @p event is not pending; at once where only a wait advances it. */
        inline void poll_until_ended([[maybe_unused]] const sycl::event& event)
        {
            if constexpr (K_ADVANCES_UNWAITED)
                while (is_pending(event))
                    std::this_thread::yield();
        }

        /**
         * @brief Returns once @p event is complete, as its wait() does.
         * @throws sycl::exception When the work behind the event failed.
         */
        inline void wait(sycl::event& event)
        {
            poll_until_ended(event);
            event.wait();
        }

        /** @brief Returns once each of @p events is complete, as wait() does for one. */
        inline void wait(const std::vector<sycl::event>& events)
        {
            for (sycl::event event : events)
                wait(event);
        }

        /**
         * @brief Returns once @p event is complete, as its wait_and_throw() does.
         * @throws sycl::exception When the work behind the event failed.
         */
        inline void wait_and_throw(sycl::event& event)
        {
            poll_until_ended(event);
            event.wait_and_throw();
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
