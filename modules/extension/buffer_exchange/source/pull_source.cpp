/**************************************************************************/
/* pull_source.cpp                                                        */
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
 * @file pull_source.cpp
 * @brief Defines PullSource.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "pull_source.hpp"

#include <algorithm>
#include <utility>

#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        PullSource::PullSource(PulledBytes bytes, std::uint32_t chunk_bytes,
                               std::atomic<std::uint64_t>& chunks_sent,
                               std::atomic<std::uint64_t>& transfers_aborted)
            : bytes_(std::move(bytes)),
              chunk_bytes_(chunk_bytes),
              chunks_sent_(chunks_sent),
              transfers_aborted_(transfers_aborted)
        {
            prefix_.reserve(Wire::BufferChunkMessage::K_PREFIX_BYTES);
        }

        FrameSourceStatus PullSource::next(OutboundFrame& frame) noexcept
        {
            if (finished_)
                return FrameSourceStatus::Finished;

            const std::uint64_t remaining = bytes_.wanted().size_bytes - bytes_.offset();
            const std::size_t length =
                static_cast<std::size_t>(std::min<std::uint64_t>(remaining, chunk_bytes_));
            const bool last = length == remaining;

            Wire::BufferChunkMessage chunk;
            chunk.purpose = Wire::ChunkPurpose::PullReply;
            chunk.handle = bytes_.wanted();
            chunk.offset = bytes_.offset();
            prefix_.clear();
            if (chunk.encode(prefix_) != Wire::CodecStatus::Ok)
                return abort(frame);

            // The payload keeps its size between chunks, so resize() fills nothing.
            frame.type = MessageType::BufferChunk;
            frame.flags = last ? Wire::K_FRAME_FLAG_LAST_CHUNK : std::uint8_t{0};
            frame.payload.resize(prefix_.size() + length);
            std::copy(prefix_.begin(), prefix_.end(), frame.payload.begin());

            if (!bytes_.take({frame.payload.data() + prefix_.size(), length}))
                return abort(frame);

            chunks_sent_.fetch_add(1, std::memory_order_relaxed);
            finished_ = last;
            return last ? FrameSourceStatus::FinalFrame : FrameSourceStatus::Frame;
        }

        FrameSourceStatus PullSource::abort(OutboundFrame& frame) noexcept
        {
            finished_ = true;
            transfers_aborted_.fetch_add(1, std::memory_order_relaxed);

            Wire::BufferAbortMessage message;
            message.id = bytes_.wanted().id;
            message.version = bytes_.wanted().version;
            message.reason = Wire::AbortReason::Gone;

            frame.type = MessageType::BufferAbort;
            frame.flags = 0;
            frame.payload.clear();
            if (message.encode(frame.payload) != Wire::CodecStatus::Ok)
                return FrameSourceStatus::Finished;
            return FrameSourceStatus::FinalFrame;
        }
    } // namespace Distributed
} // namespace SushiRuntime
