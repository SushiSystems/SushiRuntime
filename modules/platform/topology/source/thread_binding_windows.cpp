/**************************************************************************/
/* thread_binding_windows.cpp                                             */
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
 * @file thread_binding_windows.cpp
 * @brief Implements the binding of a thread to a core on Windows.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#include "thread_binding.hpp"

#if defined(_WIN32)

#if !defined(NOMINMAX)
    #define NOMINMAX
#endif
#if !defined(WIN32_LEAN_AND_MEAN)
    #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        int logical_core_limit() noexcept
        {
            return static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
        }

        std::uint32_t bind_calling_thread(int core_id) noexcept
        {
            DWORD index_in_group = static_cast<DWORD>(core_id);
            const WORD group_count = GetActiveProcessorGroupCount();
            for (WORD group = 0; group < group_count; ++group)
            {
                // A group holds at most 64 cores, so the shift below stays under 64.
                const DWORD cores_in_group = GetActiveProcessorCount(group);
                if (index_in_group < cores_in_group)
                {
                    GROUP_AFFINITY affinity = {};
                    affinity.Group = group;
                    affinity.Mask = static_cast<KAFFINITY>(1) << index_in_group;
                    if (SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr) != 0)
                        return 0;
                    return static_cast<std::uint32_t>(GetLastError());
                }
                index_in_group -= cores_in_group;
            }
            return static_cast<std::uint32_t>(ERROR_INVALID_PARAMETER);
        }
    } // namespace Internal::Topology
} // namespace SushiRuntime

#endif // defined(_WIN32)
