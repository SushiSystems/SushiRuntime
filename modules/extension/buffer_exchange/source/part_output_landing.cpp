/**************************************************************************/
/* part_output_landing.cpp                                                */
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
 * @file part_output_landing.cpp
 * @brief Defines PartOutputLanding.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include <SushiRuntime/buffer_exchange/part_output_landing.hpp>

#include "part_transfer_table.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        PartOutputLanding::PartOutputLanding(std::uint64_t task_id, std::size_t device,
                                             span<const BufferHandle> inputs, span<const BufferHandle> outputs,
                                             span<const ByteRuns> runs)
            : parts_(std::make_unique<PartTransferTable>())
        {
            parts_->declare(task_id, device, inputs, outputs, runs);
        }

        PartOutputLanding::~PartOutputLanding() = default;

        std::optional<std::size_t> PartOutputLanding::input_device(GlobalHandle id, std::uint32_t version) const
        {
            return parts_->input_device(id, version);
        }

        ChunkStatus PartOutputLanding::apply(LandingContext& context, PeerID, const Wire::BufferChunkMessage& chunk,
                                             bool last_chunk)
        {
            if (chunk.purpose != Wire::ChunkPurpose::TaskOutput)
                return ChunkStatus::Malformed;
            PartTransferTable::Step step;
            step.task_id = chunk.task_id;
            step.id = chunk.handle.id;
            step.size_bytes = chunk.handle.size_bytes;
            step.offset = chunk.offset;
            step.length = chunk.data.size();
            step.last = last_chunk;

            ChunkStatus progress = ChunkStatus::Gap;
            std::optional<std::size_t> device;
            {
                std::lock_guard<std::mutex> lock(context.mutex);
                device = parts_->device_of(step.task_id);
                progress = parts_->advance(step);
            }
            if (progress != ChunkStatus::Applied && progress != ChunkStatus::Completed)
                return progress;

            const BufferAccessStatus written =
                context.buffers.write(chunk.handle.id, chunk.handle.version, chunk.offset, chunk.data, device);
            if (written == BufferAccessStatus::Ok)
            {
                context.chunks_received.fetch_add(1, std::memory_order_relaxed);
                return progress;
            }
            return refused_write(written, context);
        }

        bool PartOutputLanding::finish(LandingContext& context, std::uint64_t task_id, span<const BufferHandle>)
        {
            std::lock_guard<std::mutex> lock(context.mutex);
            return parts_->take(task_id);
        }

        void PartOutputLanding::forget(LandingContext& context, std::uint64_t task_id) noexcept
        {
            std::lock_guard<std::mutex> lock(context.mutex);
            parts_->forget(task_id);
        }
    } // namespace Distributed
} // namespace SushiRuntime
