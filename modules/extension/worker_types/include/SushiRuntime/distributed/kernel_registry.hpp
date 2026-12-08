/**************************************************************************/
/* kernel_registry.hpp                                                    */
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
 * @file kernel_registry.hpp
 * @brief Declares KernelRegistry, which maps an operation id to the kernel that runs it.
 * @author Mustafa Garip
 * @see modules/extension/worker_types/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/ref_counted.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/machine/local_part_kernels.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Maps an operation id to a kernel compiled into this binary.
         *
         * Master and worker each build their own registry, so only the id crosses the wire.
         * A WorkerAgent and run_worker() seal the registry they are given; a sealed registry
         * is only read, by any thread.
         * @pre Every kernel is registered before the registry is given to either.
         */
        class SUSHIRUNTIME_API KernelRegistry : public RefCounted, public PartKernels
        {
            public:
                /**
                 * @brief Names a kernel: it submits work on @p queue and returns its event.
                 *
                 * The views name the task's buffers in the order the task lists them and are
                 * valid until the returned event completes. The options state the task's
                 * name, operation and parameters and are valid during the call. A kernel may
                 * throw; the worker then reports the task as failed.
                 */
                using Kernel = std::function<sycl::event(
                    sycl::queue& queue, SushiRuntime::span<const BufferView> inputs,
                    SushiRuntime::span<const BufferView> outputs,
                    const NodeOptions& options)>;

                /**
                 * @brief Names a kernel that needs no queue: it reads its inputs and writes its
                 *        outputs on the thread that calls it, and may be run on a host runtime.
                 *
                 * The views and options are valid as for Kernel.
                 */
                using HostKernel = std::function<void(SushiRuntime::span<const BufferView> inputs,
                                                      SushiRuntime::span<const BufferView> outputs,
                                                      const NodeOptions& options)>;

                /**
                 * @brief Sets the kernel of an operation, replacing the one set before.
                 * @pre kernel holds a callable and seal() has not been called.
                 */
                void register_kernel(OperationID id, Kernel kernel);

                /**
                 * @brief Sets the host kernel of an operation, replacing the one set before.
                 *
                 * find() then answers a kernel that ignores its queue and calls @p kernel, and
                 * find_host() answers @p kernel itself, so a worker on a host runtime can run it.
                 * @pre kernel holds a callable and seal() has not been called.
                 */
                void register_host_kernel(OperationID id, HostKernel kernel);

                /**
                 * @brief Sets the kernel that runs one part of an operation, replacing the one set before.
                 *
                 * submit() then runs it, so a runtime that installs this registry runs a split
                 * node's local parts through the same kernel a worker holds.
                 * @pre id names an operation, kernel holds a callable and seal() has not been called.
                 */
                void register_part_kernel(OperationID id, LocalPartKernels::Kernel kernel);

                /** @brief Returns whether an operation has a part kernel. */
                [[nodiscard]] bool has_part_kernel(OperationID id) const;

                /** @brief Calls the part kernel of @p operation, or answers InvalidArgument when it has none. */
                [[nodiscard]] Result<sycl::event>
                submit(OperationID operation, SushiRuntime::span<const std::uint64_t> parameters,
                       const SplitPart& part, sycl::queue& queue,
                       SushiRuntime::span<const sycl::event> dependencies,
                       BoundOperands operands) const override;

                /** @brief Closes the registry to register_kernel(); a second call does nothing. */
                void seal() noexcept;

                /** @brief Reports whether seal() was called. */
                [[nodiscard]] bool is_sealed() const noexcept;

                /** @brief Returns whether an operation has a kernel. */
                [[nodiscard]] bool has(OperationID id) const;

                /**
                 * @brief Returns the kernel of an operation.
                 * @return Null when the operation has none; valid while the registry lives.
                 */
                [[nodiscard]] const Kernel* find(OperationID id) const;

                /**
                 * @brief Returns the host kernel of an operation.
                 * @return Null when the operation was registered with register_kernel() or not at
                 *         all; valid while the registry lives.
                 */
                [[nodiscard]] const HostKernel* find_host(OperationID id) const;

                /** @brief Returns the id of every operation that has a kernel, in no set order. */
                [[nodiscard]] std::vector<OperationID> known_ops() const;

            private:
                /** @brief Holds the kernels by the value of their operation id. */
                std::unordered_map<std::uint32_t, Kernel> kernels_;

                /** @brief Holds the host kernels by the value of their operation id. */
                std::unordered_map<std::uint32_t, HostKernel> host_kernels_;

                /** @brief Holds the part kernels; submit() forwards to it. */
                LocalPartKernels part_kernels_;

                /** @brief Set by seal(), before any other thread reads kernels_. */
                std::atomic<bool> sealed_{false};
        };

    } // namespace Distributed
} // namespace SushiRuntime
