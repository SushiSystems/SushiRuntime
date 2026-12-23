/**************************************************************************/
/* task_route.cpp                                                         */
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
 * @file task_route.cpp
 * @brief Defines TaskRoute.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "task_route.hpp"

#include <algorithm>
#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        TaskRoute::TaskRoute(PeerID worker, std::vector<InputRoute> inputs,
                             std::vector<OutputRoute> outputs)
            : worker_(worker), inputs_(std::move(inputs)), outputs_(std::move(outputs))
        {

        }

        const InputRoute* TaskRoute::input_of(PeerID worker, GlobalHandle id,
                                              std::uint32_t version) const noexcept
        {
            if (worker != worker_)
                return nullptr;
            const auto input = std::find_if(inputs_.begin(), inputs_.end(),
                                            [id, version](const InputRoute& candidate)
                                            {
                                                return candidate.handle.id == id &&
                                                       candidate.handle.version == version;
                                            });
            return input == inputs_.end() ? nullptr : &*input;
        }

        std::optional<BufferAccessStatus> TaskRoute::read(const SharedBuffers& buffers,
                                                          const InputRoute& input,
                                                          std::uint64_t offset, span<std::byte> out)
        {
            const std::lock_guard<std::mutex> lock(copying_);
            if (!is_open())
                return std::nullopt;
            return buffers.read(input.handle.id, offset, out, input.device);
        }

        ChunkStatus TaskRoute::land(SharedBuffers& buffers, PeerID from,
                                    const Wire::BufferChunkMessage& chunk, bool last_chunk)
        {
            const std::lock_guard<std::mutex> lock(copying_);
            if (!is_open() || from != worker_)
                return ChunkStatus::Unexpected;

            const auto output = std::find_if(outputs_.begin(), outputs_.end(),
                                             [&chunk](const OutputRoute& candidate)
                                             {
                                                 return candidate.names(chunk.handle.id);
                                             });
            if (chunk.purpose != Wire::ChunkPurpose::TaskOutput || output == outputs_.end())
                return ChunkStatus::Malformed;
            return output->land(buffers, chunk, last_chunk);
        }

        TaskEnd TaskRoute::finish(SharedBuffers& buffers)
        {
            const std::lock_guard<std::mutex> lock(copying_);
            if (!open_.exchange(false))
                return TaskEnd::Incomplete;
            const std::vector<OutputRoute> outputs = std::exchange(outputs_, {});
            const bool is_whole = std::all_of(outputs.begin(), outputs.end(),
                                              [](const OutputRoute& output)
                                              {
                                                  return output.is_whole();
                                              });
            if (!is_whole)
                return TaskEnd::Incomplete;

            const bool is_in_place = std::all_of(outputs.begin(), outputs.end(),
                                                 [&buffers](const OutputRoute& output)
                                                 {
                                                     return output.settle(buffers);
                                                 });
            return is_in_place ? TaskEnd::Whole : TaskEnd::Torn;
        }

        void TaskRoute::close() noexcept
        {
            const std::lock_guard<std::mutex> lock(copying_);
            open_.store(false);
            outputs_.clear();
        }
    } // namespace Distributed
} // namespace SushiRuntime
