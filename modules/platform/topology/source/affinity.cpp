/**************************************************************************/
/* affinity.cpp                                                           */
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
 * @file affinity.cpp
 * @brief Pins the calling thread to one logical core and logs what came of it.
 * @author Mustafa Garip
 */

#include <SushiRuntime/topology/affinity.hpp>

#include <cstdint>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/topology/topology_log_category.hpp>

#include "thread_binding.hpp"

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        void pin_current_thread_to_core(int core_id)
        {
            const int core_limit = logical_core_limit();
            if (core_id < 0 || core_id >= core_limit)
            {
                SR_LOG_WARN(K_TOPOLOGY_LOG_CATEGORY, "Core id {} is outside [0, {}); the thread is not pinned and keeps "
                            "its affinity.",
                            core_id, core_limit);
                return;
            }

            const std::uint32_t os_error = bind_calling_thread(core_id);
            if (os_error != 0)
            {
                SR_LOG_WARN(K_TOPOLOGY_LOG_CATEGORY, "The OS refused to pin the thread to core {} (error {}); the thread "
                            "keeps its affinity.",
                            core_id, os_error);
                return;
            }
            SR_LOG_DEBUG(K_TOPOLOGY_LOG_CATEGORY, "Thread successfully pinned to core {}", core_id);
        }
    } // namespace Topology
} // namespace SushiRuntime
