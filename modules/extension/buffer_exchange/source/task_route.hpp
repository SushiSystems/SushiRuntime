/**************************************************************************/
/* task_route.hpp                                                         */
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
 * @file task_route.hpp
 * @brief Declares TaskRoute, which moves the bytes of one task in flight until the task ends.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/buffer_exchange/chunk_status.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/buffer_exchange/task_end.hpp>

#include "input_route.hpp"
#include "output_route.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Copies the inputs and the outputs of one task, each on the instance the task works
         *        on.
         *
         * A copy excludes finish() and close(): once either has returned, no thread reads or writes
         * an instance on the task's behalf.
         */
        class TaskRoute final
        {
            public:
                /** @brief Opens the route of a task that is about to be sent to @p worker. */
                TaskRoute(PeerID worker, std::vector<InputRoute> inputs,
                          std::vector<OutputRoute> outputs);

                TaskRoute(const TaskRoute&) = delete;
                TaskRoute& operator=(const TaskRoute&) = delete;
                TaskRoute(TaskRoute&&) = delete;
                TaskRoute& operator=(TaskRoute&&) = delete;

                /**
                 * @brief Returns the input the task reads at version @p version of @p id, or null
                 *        when it reads no such version or runs on another worker than @p worker.
                 */
                [[nodiscard]] const InputRoute* input_of(PeerID worker, GlobalHandle id,
                                                         std::uint32_t version) const noexcept;

                /** @brief Returns whether the task is still in flight; takes no lock. */
                [[nodiscard]] bool is_open() const noexcept
                {
                    return open_.load(std::memory_order_acquire);
                }

                /**
                 * @brief Copies bytes out of an input.
                 * @param input One input_of() returned.
                 * @return What SharedBuffers::read() answered; nothing once the task has ended.
                 */
                [[nodiscard]] std::optional<BufferAccessStatus> read(const SharedBuffers& buffers,
                                                                     const InputRoute& input,
                                                                     std::uint64_t offset,
                                                                     span<std::byte> out);

                /** @brief Takes one chunk of an output, or refuses it and says why. */
                [[nodiscard]] ChunkStatus land(SharedBuffers& buffers, PeerID from,
                                               const Wire::BufferChunkMessage& chunk,
                                               bool last_chunk);

                /**
                 * @brief Ends a task whose worker finished: waits for a copy in progress, writes
                 *        the outputs that were held, and refuses every later copy.
                 */
                [[nodiscard]] TaskEnd finish(SharedBuffers& buffers);

                /**
                 * @brief Ends a task that was taken back: waits for a copy in progress and refuses
                 *        every later one.
                 */
                void close() noexcept;

            private:
                /// @brief The worker the task runs on.
                const PeerID worker_;

                /// @brief The buffers the worker may pull for the task.
                const std::vector<InputRoute> inputs_;

                /// @brief Held across each copy; guards outputs_ and every change of open_.
                std::mutex copying_;

                /// @brief The buffers the worker sends back; none once the task has ended.
                std::vector<OutputRoute> outputs_;

                /// @brief Whether the task is still in flight.
                std::atomic<bool> open_{true};
        };
    } // namespace Distributed
} // namespace SushiRuntime
