/**************************************************************************/
/* exchange_fixtures.hpp                                                  */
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
 * @file exchange_fixtures.hpp
 * @brief Holds what the BufferExchange tests share: patterns, open tasks, pulls and output chunks.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/copy_block_limits.hpp>
#include <SushiRuntime/buffer_exchange/task_transfers.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "support/shared_buffer_rig.hpp"

/** @brief Holds the tests of BufferExchange and what they share. */
namespace BufferExchangeTests
{
    using namespace SushiRuntime;
    using namespace SushiRuntime::Distributed;

    /** @brief Names a run of bytes. */
    using Bytes = std::vector<std::byte>;

    /** @brief Holds the data bytes per chunk of an exchange unless a test says otherwise: 4 KiB. */
    inline constexpr std::uint32_t K_CHUNK_BYTES = 4u * 1024u;

    /** @brief Holds the task most tests open. */
    inline constexpr std::uint64_t K_TASK_ID = 41;

    /** @brief Holds the worker most tests' tasks run on. */
    inline constexpr PeerID K_WORKER{3};

    /** @brief Holds the byte kept after a buffer's last byte to show a write past its end. */
    inline constexpr std::byte K_GUARD{0xEE};

    /** @brief Holds the most frames a test stream may produce before the test gives up. */
    inline constexpr std::size_t K_FRAME_CEILING = 64;

    /** @brief Returns limits whose blocks hold @p chunks chunks; with 0 each chunk is a copy. */
    constexpr CopyBlockLimits blocks_of(std::size_t chunks)
    {
        return CopyBlockLimits{chunks * K_CHUNK_BYTES, 64 * chunks * K_CHUNK_BYTES};
    }

    /** @brief Holds one frame a source produced, copied out of the writer's frame. */
    struct SentFrame
    {
        FrameSourceStatus status = FrameSourceStatus::Finished; /**< What next() returned. */
        MessageType type = MessageType::Hello;                  /**< The frame's type. */
        std::uint8_t flags = 0;                                 /**< The frame's flag byte. */
        Bytes payload;                                          /**< The frame's payload. */
    };

    /** @brief Returns size bytes that differ by position and by seed, then one guard byte. */
    inline Bytes guarded_pattern(std::size_t size, unsigned seed)
    {
        Bytes bytes(size + 1, K_GUARD);
        for (std::size_t index = 0; index < size; ++index)
            bytes[index] = static_cast<std::byte>((index * 131u + seed) & 0xFFu);
        return bytes;
    }

    /** @brief Returns a read-only view of a byte vector. */
    inline span<const std::byte> view_of(const Bytes& bytes)
    {
        return {bytes.data(), bytes.size()};
    }

    /**
     * @brief Returns the transfers of a K_WORKER task on device 0 that reads and writes buffers
     *        whole.
     */
    inline TaskTransfers whole_task(std::vector<BufferHandle> inputs,
                                    const std::vector<BufferHandle>& outputs)
    {
        TaskTransfers transfers;
        transfers.worker = K_WORKER;
        transfers.inputs = std::move(inputs);
        for (const BufferHandle& output : outputs)
            transfers.outputs.push_back(TaskOutput{output, whole_buffer(output)});
        return transfers;
    }

    /**
     * @brief Returns the transfers of a K_WORKER part on device 0 that writes runs of one buffer.
     */
    inline TaskTransfers part_task(std::vector<BufferHandle> inputs, const BufferHandle& output,
                                   const ByteRuns& runs)
    {
        TaskTransfers transfers = whole_task(std::move(inputs), {});
        transfers.outputs.push_back(TaskOutput{output, runs});
        return transfers;
    }

    /** @brief Pulls a source through one reused frame until its final frame. */
    inline std::vector<SentFrame> drain(FrameSource& source, OutboundFrame& frame)
    {
        std::vector<SentFrame> frames;
        while (frames.size() < K_FRAME_CEILING)
        {
            const FrameSourceStatus status = source.next(frame);
            if (status == FrameSourceStatus::Finished)
                break;

            frames.push_back(SentFrame{status, frame.type, frame.flags, frame.payload});
            if (status == FrameSourceStatus::FinalFrame)
                break;
        }
        return frames;
    }

    /** @brief Serves a pull of a whole buffer by a worker and returns every frame it produced. */
    inline std::vector<SentFrame> pull_all(BufferExchange& exchange, const BufferHandle& handle,
                                           PeerID worker = K_WORKER)
    {
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange.serve_pull(worker, handle.id, handle.version);
        return drain(*stream, frame);
    }

    /**
     * @brief Returns the data of each chunk frame joined; a frame that is not a chunk adds nothing.
     */
    inline Bytes joined_data(const std::vector<SentFrame>& frames)
    {
        Bytes joined;
        for (const SentFrame& frame : frames)
        {
            Wire::BufferChunkMessage chunk;
            if (Wire::BufferChunkMessage::decode(view_of(frame.payload), chunk).ok())
                joined.insert(joined.end(), chunk.data.begin(), chunk.data.end());
        }
        return joined;
    }

    /** @brief Decodes a frame as BUFFER_ABORT and checks it names the buffer and the cause. */
    inline void expect_abort(const SentFrame& frame, const BufferHandle& handle,
                             Wire::AbortReason reason)
    {
        EXPECT_EQ(frame.status, FrameSourceStatus::FinalFrame);
        ASSERT_EQ(frame.type, MessageType::BufferAbort);
        EXPECT_EQ(frame.flags, 0);

        Wire::BufferAbortMessage abort;
        ASSERT_TRUE(Wire::BufferAbortMessage::decode(view_of(frame.payload), abort).ok());
        EXPECT_EQ(abort.id, handle.id);
        EXPECT_EQ(abort.version, handle.version);
        EXPECT_EQ(abort.task_id, 0u);
        EXPECT_EQ(abort.reason, reason);
    }

    /** @brief Returns the K_TASK_ID output chunk that carries bytes at an offset of a buffer. */
    inline Wire::BufferChunkMessage chunk_at(const BufferHandle& handle, std::uint64_t offset,
                                             span<const std::byte> bytes)
    {
        Wire::BufferChunkMessage chunk;
        chunk.purpose = Wire::ChunkPurpose::TaskOutput;
        chunk.task_id = K_TASK_ID;
        chunk.handle = handle;
        chunk.offset = offset;
        chunk.data = bytes;
        return chunk;
    }

    /**
     * @brief Returns the K_TASK_ID output chunk that carries piece index of a payload for a buffer.
     */
    inline Wire::BufferChunkMessage output_chunk(const BufferHandle& handle, const Bytes& payload,
                                                 std::size_t index)
    {
        const std::size_t size = static_cast<std::size_t>(handle.size_bytes);
        const std::size_t offset = std::min<std::size_t>(index * K_CHUNK_BYTES, size);
        const std::size_t length = std::min<std::size_t>(K_CHUNK_BYTES, size - offset);
        return chunk_at(handle, offset, {payload.data() + offset, length});
    }

    /** @brief Applies piece index of a payload, flagged last when it ends the buffer. */
    inline ChunkStatus apply_piece(BufferExchange& exchange, const BufferHandle& handle,
                                   const Bytes& payload, std::size_t index)
    {
        const Wire::BufferChunkMessage chunk = output_chunk(handle, payload, index);
        const bool last = chunk.offset + chunk.data.size() == handle.size_bytes;
        return exchange.apply_output_chunk(K_WORKER, chunk, last);
    }

    /**
     * @brief Returns the address of memory of a device that holds bytes; only rig.memory() reads
     *        it.
     */
    inline void* device_memory(TestSupport::SharedBufferRig& rig, std::size_t device,
                               const Bytes& bytes)
    {
        void* const address = rig.memory().allocate(
            Internal::Graph::device_memory_space(device), bytes.size(), 0);
        EXPECT_TRUE(rig.memory().write(device, address, bytes.data(), bytes.size()).has_value());
        return address;
    }
} // namespace BufferExchangeTests
