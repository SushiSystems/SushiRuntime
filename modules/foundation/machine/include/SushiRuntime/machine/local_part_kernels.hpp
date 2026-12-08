/**************************************************************************/
/* local_part_kernels.hpp                                                 */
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
 * @file local_part_kernels.hpp
 * @brief Declares LocalPartKernels, the part-kernel registry of one process, which needs no network.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Maps an operation id to the kernel that runs one part of it, in this process.
     *
     * Every kernel is registered before the registry is installed; an installed registry is only
     * read, by any thread.
     * @see modules/foundation/machine/README.md
     */
    class LocalPartKernels final : public PartKernels
    {
        public:
            /**
             * @brief Names a part kernel: it submits the work of @p part on @p queue after
             *        @p dependencies, without waiting, and returns its event.
             *
             * The parameters and operands are valid during the call only.
             */
            using Kernel = std::function<sycl::event(const SplitPart& part, span<const std::uint64_t> parameters,
                                                     sycl::queue& queue, span<const sycl::event> dependencies,
                                                     BoundOperands operands)>;

            /**
             * @brief Sets the kernel of an operation, replacing the one set before.
             * @pre operation names an operation and kernel holds a callable.
             */
            void register_kernel(OperationID operation, Kernel kernel)
            {
                SR_VERIFY(operation.is_named(),
                          "LocalPartKernels::register_kernel: the operation names none; pass a named OperationID.");
                SR_VERIFY(static_cast<bool>(kernel),
                          "LocalPartKernels::register_kernel: the kernel is empty; pass a callable.");
                kernels_[operation.value] = std::move(kernel);
            }

            /** @brief Returns whether an operation has a kernel. */
            [[nodiscard]] bool has(OperationID operation) const
            {
                return kernels_.find(operation.value) != kernels_.end();
            }

            /** @brief Calls the kernel of @p operation, or answers InvalidArgument when it has none. */
            [[nodiscard]] Result<sycl::event>
            submit(OperationID operation, span<const std::uint64_t> parameters, const SplitPart& part,
                   sycl::queue& queue, span<const sycl::event> dependencies, BoundOperands operands) const override
            {
                const auto found = kernels_.find(operation.value);
                if (found == kernels_.end())
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            "operation " + std::to_string(operation.value) +
                                                " has no part kernel; register one before the node runs."});
                return found->second(part, parameters, queue, dependencies, operands);
            }

        private:
            /** @brief Holds the kernels by the value of their operation id. */
            std::unordered_map<std::uint32_t, Kernel> kernels_;
    };
} // namespace SushiRuntime
