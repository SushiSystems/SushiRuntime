/**************************************************************************/
/* registered_task.hpp                                                    */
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
 * @file registered_task.hpp
 * @brief Declares record_registered_task(), which records a task that runs a registered kernel.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/handle/global_handle.hpp>

namespace SushiRuntime
{
    class Recorder;
    struct NodeOptions;

    namespace Distributed
    {
        /**
         * @brief Names one buffer of a registered task: the memory the kernel is handed and the
         *        handle coherence and a Cluster name it by.
         */
        struct TaskBuffer
        {
            BufferView view;     /**< The whole buffer's memory, handed to the kernel. */
            GlobalHandle handle; /**< The buffer's handle, as Cluster::share() took it; null borrows the view's range. */
        };

        /**
         * @brief Records a task that runs the kernel registered for options.operation here, a host
         *        kernel as Recorder::host() runs its body, or on a worker once a Cluster is attached.
         * @param inputs The buffers read, in the kernel's order; the memory outlives the run.
         * @return The position of the rule recorded, or rule_count() when options are refused.
         * @pre kernels holds a kernel for options.operation.
         * @see modules/extension/distributed/README.md
         */
        SUSHIRUNTIME_API std::size_t record_registered_task(
            Recorder& recorder, const KernelRegistry& kernels, const NodeOptions& options,
            SushiRuntime::span<const TaskBuffer> inputs,
            SushiRuntime::span<const TaskBuffer> outputs);

    } // namespace Distributed
} // namespace SushiRuntime
