/**************************************************************************/
/* buffer_exchange.cpp                                                    */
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
 * @file buffer_exchange.cpp
 * @brief Streams a buffer to a worker chunk by chunk and applies the chunks a worker returns.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <vector>

#include <SushiRuntime/wire/wire_frame.hpp>

#include <SushiRuntime/buffer_exchange/output_landing.hpp>

#include "whole_output_landing.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Produces the frames that answer one BUFFER_REQUEST.
             *
             * It asks the shared buffers for one chunk per call and keeps no address, so a buffer
             * released between two calls ends the stream with BUFFER_ABORT.
             */
            class PullSource final : public FrameSource
            {
                public:
                    /**
                     * @brief Builds the source of one buffer version.
                     * @param buffers Outlives the source, as do the two counters.
                     * @param wanted The id and version asked for, with the buffer's size.
                     * @param device The device whose instance is read; nothing for the lowest that holds one.
                     */
                    PullSource(const SharedBuffers& buffers, const BufferHandle& wanted,
                               std::uint32_t chunk_bytes, std::atomic<std::uint64_t>& chunks_sent,
                               std::atomic<std::uint64_t>& transfers_aborted,
                               std::optional<std::size_t> device)
                        : buffers_(buffers), wanted_(wanted), chunk_bytes_(chunk_bytes),
                          chunks_sent_(chunks_sent), transfers_aborted_(transfers_aborted), device_(device)
                    {
                        prefix_.reserve(Wire::BufferChunkMessage::K_PREFIX_BYTES);
                    }

                    /** @brief Writes the next chunk, or BUFFER_ABORT when the read is refused. */
                    [[nodiscard]] FrameSourceStatus next(OutboundFrame& frame) noexcept override
                    {
                        if (finished_)
                            return FrameSourceStatus::Finished;

                        const std::uint64_t remaining = wanted_.size_bytes - offset_;
                        const std::size_t length = static_cast<std::size_t>(
                            std::min<std::uint64_t>(remaining, chunk_bytes_));
                        const bool last = length == remaining;

                        Wire::BufferChunkMessage chunk;
                        chunk.purpose = Wire::ChunkPurpose::PullReply;
                        chunk.handle = wanted_;
                        chunk.offset = offset_;
                        prefix_.clear();
                        if (chunk.encode(prefix_) != Wire::CodecStatus::Ok)
                            return abort(frame, Wire::AbortReason::Gone);

                        // The payload keeps its size between chunks, so resize() fills nothing.
                        frame.type = MessageType::BufferChunk;
                        frame.flags = last ? Wire::K_FRAME_FLAG_LAST_CHUNK : std::uint8_t{0};
                        frame.payload.resize(prefix_.size() + length);
                        std::copy(prefix_.begin(), prefix_.end(), frame.payload.begin());

                        const BufferAccessStatus status = buffers_.read(
                            wanted_.id, wanted_.version, offset_,
                            {frame.payload.data() + prefix_.size(), length}, device_);
                        if (status == BufferAccessStatus::Stale)
                            return abort(frame, Wire::AbortReason::Stale);
                        if (status != BufferAccessStatus::Ok)
                            return abort(frame, Wire::AbortReason::Gone);

                        offset_ += length;
                        chunks_sent_.fetch_add(1, std::memory_order_relaxed);
                        if (!last)
                            return FrameSourceStatus::Frame;

                        finished_ = true;
                        return FrameSourceStatus::FinalFrame;
                    }

                private:
                    /** @brief Ends the stream with a BUFFER_ABORT frame that carries the cause. */
                    [[nodiscard]] FrameSourceStatus abort(OutboundFrame& frame,
                                                          Wire::AbortReason reason) noexcept
                    {
                        finished_ = true;
                        transfers_aborted_.fetch_add(1, std::memory_order_relaxed);

                        Wire::BufferAbortMessage message;
                        message.id = wanted_.id;
                        message.version = wanted_.version;
                        message.reason = reason;

                        frame.type = MessageType::BufferAbort;
                        frame.flags = 0;
                        frame.payload.clear();
                        if (message.encode(frame.payload) != Wire::CodecStatus::Ok)
                            return FrameSourceStatus::Finished;

                        return FrameSourceStatus::FinalFrame;
                    }

                    /// @brief Copies each chunk; the source holds no address of the buffer.
                    const SharedBuffers& buffers_;

                    /// @brief The id and version asked for, and the buffer's size.
                    BufferHandle wanted_;

                    /// @brief Data bytes per chunk.
                    std::uint32_t chunk_bytes_;

                    /// @brief The exchange's count of chunks produced.
                    std::atomic<std::uint64_t>& chunks_sent_;

                    /// @brief The exchange's count of pulls ended by BUFFER_ABORT.
                    std::atomic<std::uint64_t>& transfers_aborted_;

                    /// @brief The encoded fields in front of a chunk's data; capacity reused.
                    std::vector<std::byte> prefix_;

                    /// @brief The position of the next chunk inside the buffer.
                    std::uint64_t offset_ = 0;

                    /// @brief Whether the final frame has been produced.
                    bool finished_ = false;

                    /// @brief The device whose instance is read; nothing for the lowest that holds one.
                    std::optional<std::size_t> device_;
            };
        } // namespace

        BufferExchange::BufferExchange(SharedBuffers& buffers, std::uint32_t chunk_bytes)
            : buffers_(buffers), chunk_bytes_(chunk_bytes), whole_(std::make_unique<WholeOutputLanding>())
        {
        }

        BufferExchange::~BufferExchange() = default;

        LandingContext BufferExchange::context() noexcept
        {
            return LandingContext{buffers_, mutex_, chunks_received_, stale_writebacks_};
        }

        void BufferExchange::declare_landing(std::uint64_t task_id, std::unique_ptr<OutputLanding> landing)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (landing == nullptr)
                routes_.erase(task_id);
            else
                routes_[task_id] = std::shared_ptr<OutputLanding>(std::move(landing));
        }

        std::unique_ptr<FrameSource> BufferExchange::serve_pull(GlobalHandle id,
                                                                std::uint32_t version)
        {
            const std::optional<BufferHandle> current = buffers_.lookup(id);

            // A buffer that is gone has size 0: the first read() reports it and the stream aborts.
            BufferHandle wanted;
            wanted.id = id;
            wanted.version = version;
            wanted.size_bytes = current ? current->size_bytes : 0;

            // An input a landing names is read from the instance its coherence plan made valid.
            std::optional<std::size_t> device;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                for (const auto& route : routes_)
                {
                    device = route.second->input_device(id, version);
                    if (device)
                        break;
                }
            }
            return std::make_unique<PullSource>(buffers_, wanted, chunk_bytes_, chunks_sent_,
                                                transfers_aborted_, device);
        }

        std::shared_ptr<OutputLanding> BufferExchange::landing_of(std::uint64_t task_id) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto route = routes_.find(task_id);
            return route == routes_.end() ? nullptr : route->second;
        }

        std::shared_ptr<OutputLanding> BufferExchange::release_landing(std::uint64_t task_id) noexcept
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto route = routes_.find(task_id);
            if (route == routes_.end())
                return nullptr;
            std::shared_ptr<OutputLanding> landing = std::move(route->second);
            routes_.erase(route);
            return landing;
        }

        ChunkStatus BufferExchange::apply_output_chunk(PeerID from,
                                                       const Wire::BufferChunkMessage& chunk,
                                                       bool last_chunk)
        {
            // The registered landing is held here, so a forget_task() on another thread cannot free it mid-call.
            const std::shared_ptr<OutputLanding> landing = landing_of(chunk.task_id);
            LandingContext lent = context();
            return (landing ? *landing : *whole_).apply(lent, from, chunk, last_chunk);
        }

        bool BufferExchange::finish_task(std::uint64_t task_id,
                                         SushiRuntime::span<const BufferHandle> outputs)
        {
            const std::shared_ptr<OutputLanding> landing = release_landing(task_id);
            LandingContext lent = context();
            return (landing ? *landing : *whole_).finish(lent, task_id, outputs);
        }

        void BufferExchange::forget_task(std::uint64_t task_id) noexcept
        {
            const std::shared_ptr<OutputLanding> landing = release_landing(task_id);
            LandingContext lent = context();
            (landing ? *landing : *whole_).forget(lent, task_id);
        }

        BufferExchangeStatistics BufferExchange::statistics() const noexcept
        {
            BufferExchangeStatistics statistics;
            statistics.chunks_sent = chunks_sent_.load(std::memory_order_relaxed);
            statistics.chunks_received = chunks_received_.load(std::memory_order_relaxed);
            statistics.transfers_aborted = transfers_aborted_.load(std::memory_order_relaxed);
            statistics.stale_writebacks = stale_writebacks_.load(std::memory_order_relaxed);
            return statistics;
        }

    } // namespace Distributed
} // namespace SushiRuntime
