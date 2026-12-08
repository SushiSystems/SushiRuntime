/**************************************************************************/
/* queue_part_runner.hpp                                                  */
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
 * @file queue_part_runner.hpp
 * @brief Declares QueuePartRunner, the PartRunner that submits through PartKernels on the queues of this machine.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>
#include <SushiRuntime/task/part_runner.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Runs a command on a LocalQueue: the registered kernel on that queue, the pointers bound there.
         *
         * A WorkerDevice is not reached; reaches() names it.
         * @see modules/engine/task/README.md
         */
        class SUSHIRUNTIME_API QueuePartRunner final : public PartRunner
        {
            public:
                /**
                 * @brief Builds a runner over @p kernels and @p queue_of, which outlive it.
                 * @param queue_of Returns the queue of a device index.
                 */
                QueuePartRunner(const PartKernels& kernels, std::function<sycl::queue&(std::size_t)> queue_of);

                /** @brief Returns nothing for a LocalQueue, InvalidArgument naming a worker's device otherwise. */
                [[nodiscard]] Result<void> reaches(const PartExecutor& executor) const override;

                /** @brief Submits @p order's operation on its queue with the pointers bound on that device. */
                [[nodiscard]] Result<PartStart> run(const PartOrder& order) override;

                /**
                 * @brief Returns @p events' one event, or a step over them put on @p at's queue: a barrier when
                 *        every part this runner ran shares that queue's context, else a host step.
                 */
                [[nodiscard]] Result<sycl::event> join(const PartExecutor& at, span<const sycl::event> events) override;

            private:
                /// @brief The kernels a command runs through.
                const PartKernels& kernels_;

                /// @brief Returns the queue of a device index.
                std::function<sycl::queue&(std::size_t)> queue_of_;

                /// @brief The contexts of the queues run() submitted on, each once.
                std::vector<sycl::context> contexts_;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
