/**************************************************************************/
/* output_route.cpp                                                       */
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
 * @file output_route.cpp
 * @brief Defines OutputRoute.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "output_route.hpp"

#include <cstdint>
#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the chunk status that reports a write that was refused. */
            [[nodiscard]] ChunkStatus refused_write(BufferAccessStatus status) noexcept
            {
                switch (status)
                {
                    case BufferAccessStatus::Gone:
                        return ChunkStatus::Gone;
                    case BufferAccessStatus::Failed:
                        return ChunkStatus::Failed;
                    case BufferAccessStatus::Ok:
                    case BufferAccessStatus::OutOfRange:
                        break;
                }
                return ChunkStatus::Malformed;
            }
        } // namespace

        OutputRoute::OutputRoute(const TaskOutput& output, std::unique_ptr<OutputWriter> writer)
            : handle_(output.handle), progress_(output.runs), writer_(std::move(writer))
        {

        }

        bool OutputRoute::names(GlobalHandle id) const noexcept
        {
            return handle_.id == id;
        }

        ChunkStatus OutputRoute::land(SharedBuffers& buffers, const Wire::BufferChunkMessage& chunk,
                                      bool last_chunk)
        {
            if (chunk.handle.size_bytes != handle_.size_bytes)
                return ChunkStatus::Malformed;
            if (chunk.handle.version != handle_.version)
                return ChunkStatus::Stale;

            const std::uint64_t length = chunk.data.size();
            const ChunkStatus judged = progress_.judge(chunk.offset, length, last_chunk);
            if (judged == ChunkStatus::Gap)
                start_over();
            if (judged != ChunkStatus::Applied && judged != ChunkStatus::Completed)
                return judged;

            if (chunk.offset == progress_.runs().start)
                start_over();
            const OutputPiece piece{chunk.offset, chunk.data,
                                    progress_.left_in_run(chunk.offset, length)};
            const BufferAccessStatus taken = writer_->take(buffers, piece);
            if (taken != BufferAccessStatus::Ok)
            {
                start_over();
                return refused_write(taken);
            }
            progress_.pass(chunk.offset, length);
            return judged;
        }

        bool OutputRoute::is_whole() const noexcept
        {
            return progress_.is_whole();
        }

        bool OutputRoute::settle(SharedBuffers& buffers) const
        {
            return writer_->settle(buffers);
        }

        void OutputRoute::start_over() noexcept
        {
            progress_.start_over();
            writer_->start_over();
        }
    } // namespace Distributed
} // namespace SushiRuntime
