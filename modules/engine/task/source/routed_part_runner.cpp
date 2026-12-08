/**************************************************************************/
/* routed_part_runner.cpp                                                 */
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
 * @file routed_part_runner.cpp
 * @brief Defines RoutedPartRunner.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/task/routed_part_runner.hpp>

#include <string>

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        namespace
        {
            /** @brief Returns InvalidArgument naming the worker device no runner reaches. */
            [[nodiscard]] Error unreached(const PartExecutor& executor)
            {
                const WorkerDevice* remote = executor.worker();
                return Error{ErrorCode::InvalidArgument,
                             "a part was placed on device " + to_text(remote->device) + " of worker " +
                                 std::to_string(remote->worker) +
                                 ", and no runner of workers' parts is installed; attach a cluster or place the part "
                                 "on a local queue."};
            }
        } // namespace

        RoutedPartRunner::RoutedPartRunner(PartRunner& local, PartRunner* remote) noexcept
            : local_(local), remote_(remote)
        {

        }

        PartRunner* RoutedPartRunner::runner_of(const PartExecutor& executor) const noexcept
        {
            if (executor.local() != nullptr)
                return &local_;
            return remote_;
        }

        Result<void> RoutedPartRunner::reaches(const PartExecutor& executor) const
        {
            const PartRunner* runner = runner_of(executor);
            if (runner == nullptr)
                return make_error(unreached(executor));
            return runner->reaches(executor);
        }

        Result<PartStart> RoutedPartRunner::run(const PartOrder& order)
        {
            PartRunner* runner = runner_of(order.executor);
            if (runner == nullptr)
                return make_error(unreached(order.executor));
            return runner->run(order);
        }

        Result<sycl::event> RoutedPartRunner::join(const PartExecutor& at, span<const sycl::event> events)
        {
            return local_.join(at, events);
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
