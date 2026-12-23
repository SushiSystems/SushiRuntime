/**************************************************************************/
/* task_routes.hpp                                                        */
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
 * @file task_routes.hpp
 * @brief Declares TaskRoutes, the route of every task in flight.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class TaskRoute;

        /**
         * @brief Finds the route of a task by its id, or by an input the task reads.
         *
         * Any thread may call it. Its lock is free while a route copies bytes, and a route found
         * lives on after its task left the table.
         */
        class TaskRoutes final
        {
            public:
                /** @brief Builds a table with no task. */
                TaskRoutes();

                /** @brief Destroys the table and lets its routes go. */
                ~TaskRoutes();

                TaskRoutes(const TaskRoutes&) = delete;
                TaskRoutes& operator=(const TaskRoutes&) = delete;
                TaskRoutes(TaskRoutes&&) = delete;
                TaskRoutes& operator=(TaskRoutes&&) = delete;

                /** @brief Adds the route of a task whose id was never in the table. */
                void add(std::uint64_t task_id, std::shared_ptr<TaskRoute> route);

                /** @brief Returns the route of a task, or null. */
                [[nodiscard]] std::shared_ptr<TaskRoute> find(std::uint64_t task_id) const;

                /**
                 * @brief Returns the route of a task on @p worker that reads this version, or null.
                 */
                [[nodiscard]] std::shared_ptr<TaskRoute> find_reader(PeerID worker, GlobalHandle id,
                                                                     std::uint32_t version) const;

                /** @brief Takes the route of a task out of the table and returns it, or null. */
                [[nodiscard]] std::shared_ptr<TaskRoute> take(std::uint64_t task_id) noexcept;

            private:
                /// @brief Guards by_task_.
                mutable std::mutex mutex_;

                /// @brief The routes, by the id of their task.
                std::unordered_map<std::uint64_t, std::shared_ptr<TaskRoute>> by_task_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
