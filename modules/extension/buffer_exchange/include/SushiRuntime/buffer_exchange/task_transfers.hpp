/**************************************************************************/
/* task_transfers.hpp                                                     */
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
 * @file task_transfers.hpp
 * @brief Declares TaskTransfers, the bytes a task moves between this machine and a worker.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Names one output of a task and which of its bytes the worker sends. */
        struct TaskOutput
        {
            BufferHandle handle; /**< The buffer at the version the task writes. */
            ByteRuns runs;       /**< The bytes the worker sends, in run order. */
        };

        /** @brief States which bytes a task in flight moves between this machine and its worker. */
        struct TaskTransfers
        {
            PeerID worker;                    /**< The worker the task goes to. */
            std::size_t device = 0;           /**< The device of the task's node on this machine. */
            std::vector<BufferHandle> inputs; /**< The buffers the worker may pull for the task. */
            std::vector<TaskOutput> outputs;  /**< The buffers the worker sends back. */
        };

        /**
         * @brief Returns the runs of an output a task writes whole: one run of the buffer's bytes.
         */
        [[nodiscard]] constexpr ByteRuns whole_buffer(const BufferHandle& handle) noexcept
        {
            return ByteRuns{0, handle.size_bytes, handle.size_bytes, 1};
        }
    } // namespace Distributed
} // namespace SushiRuntime
