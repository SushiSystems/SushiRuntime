/**************************************************************************/
/* routed_part_runner.hpp                                                 */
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
 * @file routed_part_runner.hpp
 * @brief Declares RoutedPartRunner, the PartRunner that hands each command to the runner of its executor's place.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/task/part_runner.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Hands a command on a LocalQueue to the local runner and one on a WorkerDevice to the remote runner.
         *
         * A place is one of two, this machine or a worker, so the choice is made here once. Without a remote
         * runner a worker's device is not reached. The join is put on this machine.
         * @see modules/engine/task/README.md
         */
        class SUSHIRUNTIME_API RoutedPartRunner final : public PartRunner
        {
            public:
                /** @brief Builds a runner over @p local and @p remote, which outlive it; @p remote may be null. */
                RoutedPartRunner(PartRunner& local, PartRunner* remote) noexcept;

                /** @brief Asks the runner of @p executor's place, or refuses a worker's device with no remote runner. */
                [[nodiscard]] Result<void> reaches(const PartExecutor& executor) const override;

                /** @brief Hands @p order to the runner of its executor's place. */
                [[nodiscard]] Result<PartStart> run(const PartOrder& order) override;

                /** @brief Hands the join to the local runner. */
                [[nodiscard]] Result<sycl::event> join(const PartExecutor& at, span<const sycl::event> events) override;

            private:
                /** @brief Returns the runner of @p executor's place, or null for a worker with no remote runner. */
                [[nodiscard]] PartRunner* runner_of(const PartExecutor& executor) const noexcept;

                /// @brief Runs commands on this machine.
                PartRunner& local_;

                /// @brief Runs commands on workers' devices; null when none is installed.
                PartRunner* remote_;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
