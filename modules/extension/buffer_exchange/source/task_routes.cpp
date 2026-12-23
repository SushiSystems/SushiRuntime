/**************************************************************************/
/* task_routes.cpp                                                        */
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
 * @file task_routes.cpp
 * @brief Defines TaskRoutes.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "task_routes.hpp"

#include <utility>

#include "task_route.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        TaskRoutes::TaskRoutes() = default;

        TaskRoutes::~TaskRoutes() = default;

        void TaskRoutes::add(std::uint64_t task_id, std::shared_ptr<TaskRoute> route)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            by_task_.emplace(task_id, std::move(route));
        }

        std::shared_ptr<TaskRoute> TaskRoutes::find(std::uint64_t task_id) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto route = by_task_.find(task_id);
            return route == by_task_.end() ? nullptr : route->second;
        }

        std::shared_ptr<TaskRoute> TaskRoutes::find_reader(PeerID worker, GlobalHandle id,
                                                           std::uint32_t version) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& entry : by_task_)
                if (entry.second->input_of(worker, id, version) != nullptr)
                    return entry.second;
            return nullptr;
        }

        std::shared_ptr<TaskRoute> TaskRoutes::take(std::uint64_t task_id) noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto route = by_task_.find(task_id);
            if (route == by_task_.end())
                return nullptr;
            std::shared_ptr<TaskRoute> taken = std::move(route->second);
            by_task_.erase(route);
            return taken;
        }
    } // namespace Distributed
} // namespace SushiRuntime
