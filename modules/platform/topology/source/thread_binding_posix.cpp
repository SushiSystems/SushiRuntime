/**************************************************************************/
/* thread_binding_posix.cpp                                               */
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
 * @file thread_binding_posix.cpp
 * @brief Implements the binding of a thread to a core through POSIX threads.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#include "thread_binding.hpp"

#if !defined(_WIN32)

#include <pthread.h>
#include <sched.h>
#include <unistd.h>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        int logical_core_limit() noexcept
        {
            const long configured = sysconf(_SC_NPROCESSORS_CONF);
            if (configured < 1 || configured > static_cast<long>(CPU_SETSIZE))
                return static_cast<int>(CPU_SETSIZE);
            return static_cast<int>(configured);
        }

        std::uint32_t bind_calling_thread(int core_id) noexcept
        {
            cpu_set_t cpuset;
            CPU_ZERO(&cpuset);
            CPU_SET(core_id, &cpuset);
            return static_cast<std::uint32_t>(
                pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset));
        }
    } // namespace Internal::Topology
} // namespace SushiRuntime

#endif // !defined(_WIN32)
