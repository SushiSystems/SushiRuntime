/**************************************************************************/
/* rebuild_order.cpp                                                      */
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
 * @file rebuild_order.cpp
 * @brief Defines order_for_rebuild().
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/rebuild_order.hpp>

#include <algorithm>
#include <iterator>

namespace SushiRuntime
{
    namespace Distributed
    {
        std::size_t order_for_rebuild(SushiRuntime::span<const LostInstance> lost,
                                      std::vector<PendingTask>& tasks)
        {
            std::size_t missing = 0;
            auto front = tasks.begin();
            for (const LostInstance& instance : lost)
            {
                const auto is_producer = [&instance](const PendingTask& task)
                {
                    return task.task_id == instance.producer.task_id;
                };
                if (std::find_if(tasks.begin(), front, is_producer) != front)
                    continue;

                const auto found = std::find_if(front, tasks.end(), is_producer);
                if (found == tasks.end())
                {
                    ++missing;
                    continue;
                }
                std::rotate(front, found, std::next(found));
                ++front;
            }
            return missing;
        }
    } // namespace Distributed
} // namespace SushiRuntime
