/**************************************************************************/
/* part_kernels.hpp                                                       */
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
 * @file part_kernels.hpp
 * @brief Declares PartKernels, the seam that runs one part of a split node by its registered operation.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Submits the kernel registered for an operation over one part of a split node.
     *
     * LocalPartKernels implements it with no network; the distributed extension's KernelRegistry
     * implements it too. One implementer is installed per runtime, or none.
     * @see modules/foundation/machine/README.md
     */
    class PartKernels
    {
        public:
            /** @brief Destroys the implementer through the pointer the runtime owns. */
            virtual ~PartKernels() = default;

            /**
             * @brief Submits @p operation over @p part to @p queue after @p dependencies, never waiting.
             * @param parameters The split's parameters, valid during the call.
             * @param operands The node's pointers bound on the queue's device, valid during the call.
             * @return The event of the submitted work, or InvalidArgument for an operation that has
             *         no kernel.
             */
            [[nodiscard]] virtual Result<sycl::event>
            submit(OperationID operation, span<const std::uint64_t> parameters, const SplitPart& part,
                   sycl::queue& queue, span<const sycl::event> dependencies,
                   BoundOperands operands) const = 0;

        protected:
            PartKernels() = default;
            PartKernels(const PartKernels&) = default;
            PartKernels& operator=(const PartKernels&) = default;
            PartKernels(PartKernels&&) = default;
            PartKernels& operator=(PartKernels&&) = default;
    };
} // namespace SushiRuntime
