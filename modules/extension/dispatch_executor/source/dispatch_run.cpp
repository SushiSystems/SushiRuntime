/**************************************************************************/
/* dispatch_run.cpp                                                       */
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
 * @file dispatch_run.cpp
 * @brief Defines the two DispatchRun forms: a whole task and one part.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/dispatch_run.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_job.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/split_part.hpp>

#include "dispatch_options.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Returns the operands a part kernel receives: each output at the position its PartOutput names,
             *        the inputs in order in the positions left; for a whole task, the inputs then the outputs.
             */
            [[nodiscard]] std::vector<void*> operand_table_of(const DispatchEntry& entry)
            {
                const std::vector<Wire::PartOutput>& placed = entry.job.dispatch.part_outputs;
                std::vector<void*> table(entry.inputs.size() + entry.outputs.size(), nullptr);
                std::vector<bool> taken(table.size(), false);
                for (std::size_t index = 0; index < placed.size() && index < entry.outputs.size(); ++index)
                {
                    table[placed[index].position] = entry.outputs[index].data;
                    taken[placed[index].position] = true;
                }
                std::size_t slot = 0;
                const auto fill = [&table, &taken, &slot](void* data)
                {
                    while (taken[slot])
                        ++slot;
                    table[slot] = data;
                    taken[slot] = true;
                };
                for (const BufferView& view : entry.inputs)
                    fill(view.data);
                if (placed.empty())
                    for (const BufferView& view : entry.outputs)
                        fill(view.data);
                return table;
            }

            /** @brief Runs a task whole through its registered Kernel. */
            class WholeTaskRun final : public DispatchRun
            {
                public:
                    /** @brief Builds the run over @p kernel, which outlives it. */
                    explicit WholeTaskRun(const KernelRegistry::Kernel* kernel) noexcept : kernel_(kernel)
                    {

                    }

                    /** @brief Waits for @p dependencies, since the Kernel takes no events, then calls it. */
                    [[nodiscard]] Result<sycl::event> submit(const DispatchEntry& entry, sycl::queue& queue,
                                                             const std::vector<sycl::event>& dependencies) const override
                    {
                        for (sycl::event dependency : dependencies)
                            dependency.wait();
                        return (*kernel_)(queue,
                                          SushiRuntime::span<const BufferView>(entry.inputs.data(), entry.inputs.size()),
                                          SushiRuntime::span<const BufferView>(entry.outputs.data(), entry.outputs.size()),
                                          options_of(entry.job.dispatch));
                    }

                private:
                    /// @brief The registered kernel of the dispatch's operation.
                    const KernelRegistry::Kernel* kernel_;
            };

            /** @brief Runs one part of a split node through the registry's part kernels. */
            class PartRun final : public DispatchRun
            {
                public:
                    /** @brief Builds the run over @p kernels, which outlive it. */
                    explicit PartRun(const PartKernels* kernels) noexcept : kernels_(kernels)
                    {

                    }

                    /** @brief Hands the part's range, @p dependencies and the byte operands to the part kernels. */
                    [[nodiscard]] Result<sycl::event> submit(const DispatchEntry& entry, sycl::queue& queue,
                                                             const std::vector<sycl::event>& dependencies) const override
                    {
                        const Wire::TaskDispatchMessage& dispatch = entry.job.dispatch;
                        const std::vector<void*> table = operand_table_of(entry);
                        const SplitPart part{0, dispatch.part_first, dispatch.part_last, 0, 1};
                        return kernels_->submit(
                            dispatch.operation,
                            SushiRuntime::span<const std::uint64_t>(dispatch.parameters.data(), dispatch.parameters.size()),
                            part, queue, SushiRuntime::span<const sycl::event>(dependencies.data(), dependencies.size()),
                            BoundOperands::of_bytes(table.data(), table.size()));
                    }

                private:
                    /// @brief The part kernels the registry offers.
                    const PartKernels* kernels_;
            };
        } // namespace

        std::unique_ptr<const DispatchRun> make_whole_task_run(const KernelRegistry::Kernel* kernel)
        {
            return std::make_unique<const WholeTaskRun>(kernel);
        }

        std::unique_ptr<const DispatchRun> make_part_run(const PartKernels* kernels)
        {
            return std::make_unique<const PartRun>(kernels);
        }
    } // namespace Distributed
} // namespace SushiRuntime
