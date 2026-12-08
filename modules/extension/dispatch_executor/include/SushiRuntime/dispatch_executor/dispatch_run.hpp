/**************************************************************************/
/* dispatch_run.hpp                                                       */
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
 * @file dispatch_run.hpp
 * @brief Declares DispatchRun, how one job of a batch submits its work to a queue.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <memory>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        struct DispatchEntry;

        /**
         * @brief Submits the work of one job on a queue: a whole task through its Kernel, a part through PartKernels.
         *
         * The form is chosen when the entry is built, so DispatchEntry::execute() runs either without asking which.
         */
        class DispatchRun
        {
            public:
                virtual ~DispatchRun() = default;

                /**
                 * @brief Submits @p entry's work after @p dependencies and returns its event, or why it did not start.
                 * @param entry Holds the dispatch and the views of its inputs and outputs.
                 */
                [[nodiscard]] virtual Result<sycl::event> submit(const DispatchEntry& entry, sycl::queue& queue,
                                                                 const std::vector<sycl::event>& dependencies) const = 0;
        };

        /**
         * @brief Returns the run of a task that runs whole: it waits for @p dependencies, then calls @p kernel.
         * @param kernel Not null; outlives the run.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::unique_ptr<const DispatchRun>
        make_whole_task_run(const KernelRegistry::Kernel* kernel);

        /**
         * @brief Returns the run of one part: it hands the part's range, the dependencies and the inputs then the
         *        outputs as byte operands to @p kernels.
         * @param kernels Not null; outlives the run.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::unique_ptr<const DispatchRun> make_part_run(const PartKernels* kernels);
    } // namespace Distributed
} // namespace SushiRuntime
