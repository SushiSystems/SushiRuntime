/**************************************************************************/
/* whole_output_landing.cpp                                               */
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
 * @file whole_output_landing.cpp
 * @brief Defines WholeOutputLanding and the table of its transfers.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "whole_output_landing.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <vector>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the next expected offset of every incoming transfer, by task and buffer.
         *
         * It has no lock of its own; WholeOutputLanding calls it under the exchange's mutex. A task's
         * transfers share one vector, so a chunk after the task's first allocates nothing.
         */
        class OutputTransferTable final
        {
            public:
                /** @brief Names where one chunk lands and who sent it. */
                struct Step
                {
                    std::uint64_t task_id = 0;    /**< The task the bytes belong to. */
                    GlobalHandle id;              /**< The buffer the bytes go into. */
                    PeerID from;                  /**< The connection the chunk arrived on. */
                    std::uint64_t size_bytes = 0; /**< The whole size the chunk declares. */
                    std::uint64_t offset = 0;     /**< The position of the chunk's first byte. */
                    std::uint64_t end = 0;        /**< The position after the chunk's last byte. */
                    bool last = false;            /**< Whether the chunk closes the transfer. */
                };

                /**
                 * @brief Moves a transfer forward by one chunk: offset 0 starts it over, the
                 *        next expected offset continues it, anything else discards it.
                 * @return Applied or Completed when the chunk is in order; Gap, or Malformed
                 *         for a size that differs from the transfer's, with the transfer gone.
                 */
                [[nodiscard]] ChunkStatus advance(const Step& step)
                {
                    if (step.offset == 0)
                    {
                        std::vector<Transfer>& transfers = by_task_[step.task_id];
                        auto transfer = find(transfers, step.id);
                        if (transfer == transfers.end())
                            transfer = transfers.insert(transfers.end(), Transfer{});

                        *transfer =
                            Transfer{step.id, step.from, step.size_bytes, step.end, step.last};
                        return step.last ? ChunkStatus::Completed : ChunkStatus::Applied;
                    }

                    const auto task = by_task_.find(step.task_id);
                    if (task == by_task_.end())
                        return ChunkStatus::Gap;

                    const auto transfer = find(task->second, step.id);
                    if (transfer == task->second.end())
                        return ChunkStatus::Gap;

                    if (transfer->size_bytes != step.size_bytes)
                    {
                        erase(task, transfer);
                        return ChunkStatus::Malformed;
                    }
                    if (transfer->from != step.from || transfer->next_offset != step.offset)
                    {
                        erase(task, transfer);
                        return ChunkStatus::Gap;
                    }

                    transfer->next_offset = step.end;
                    transfer->whole = step.last;
                    return step.last ? ChunkStatus::Completed : ChunkStatus::Applied;
                }

                /** @brief Forgets one transfer, if it is known. */
                void discard(std::uint64_t task_id, GlobalHandle id) noexcept
                {
                    const auto task = by_task_.find(task_id);
                    if (task == by_task_.end())
                        return;

                    const auto transfer = find(task->second, id);
                    if (transfer != task->second.end())
                        erase(task, transfer);
                }

                /**
                 * @brief Forgets a task and returns whether each of its outputs arrived whole,
                 *        at the size the output was dispatched with.
                 */
                [[nodiscard]] bool take_task(std::uint64_t task_id, span<const BufferHandle> outputs) noexcept
                {
                    const auto task = by_task_.find(task_id);
                    if (task == by_task_.end())
                        return outputs.empty();

                    bool whole = true;
                    for (const BufferHandle& output : outputs)
                    {
                        const auto transfer = find(task->second, output.id);
                        whole = whole && transfer != task->second.end() && transfer->whole &&
                                transfer->size_bytes == output.size_bytes;
                    }
                    by_task_.erase(task);
                    return whole;
                }

                /** @brief Forgets every transfer of a task. */
                void forget_task(std::uint64_t task_id) noexcept
                {
                    by_task_.erase(task_id);
                }

            private:
                /** @brief Holds how far one buffer of one task has come. */
                struct Transfer
                {
                    GlobalHandle id;               /**< The buffer being written. */
                    PeerID from;                   /**< The connection that started it. */
                    std::uint64_t size_bytes = 0;  /**< The size its first chunk declared. */
                    std::uint64_t next_offset = 0; /**< The only offset accepted besides 0. */
                    bool whole = false;            /**< Whether its latest chunk was the last. */
                };

                /** @brief Names the transfers of one task. */
                using Transfers = std::vector<Transfer>;

                /** @brief Names the tasks that have a transfer. */
                using Tasks = std::unordered_map<std::uint64_t, Transfers>;

                /** @brief Returns the transfer of a buffer, or the end of the vector. */
                [[nodiscard]] static Transfers::iterator find(Transfers& transfers, GlobalHandle id) noexcept
                {
                    return std::find_if(transfers.begin(), transfers.end(),
                                        [id](const Transfer& transfer) { return transfer.id == id; });
                }

                /** @brief Removes one transfer, and its task when that was the task's last. */
                void erase(Tasks::iterator task, Transfers::iterator transfer) noexcept
                {
                    task->second.erase(transfer);
                    if (task->second.empty())
                        by_task_.erase(task);
                }

                /// @brief Transfers in progress, by the id of their task.
                Tasks by_task_;
        };

        namespace
        {
            /**
             * @brief Returns why an output chunk is refused before any byte moves, or nothing.
             *
             * A chunk at offset 0 is also compared with the size SharedBuffers holds; a later
             * chunk is compared with its transfer's size by OutputTransferTable::advance().
             */
            [[nodiscard]] std::optional<ChunkStatus>
            refusal_of(const SharedBuffers& buffers, const Wire::BufferChunkMessage& chunk, bool last_chunk)
            {
                if (chunk.purpose != Wire::ChunkPurpose::TaskOutput)
                    return ChunkStatus::Malformed;

                const std::uint64_t size_bytes = chunk.handle.size_bytes;
                if (chunk.offset > size_bytes || chunk.data.size() > size_bytes - chunk.offset)
                    return ChunkStatus::Malformed;

                if (last_chunk && chunk.offset + chunk.data.size() != size_bytes)
                    return ChunkStatus::Malformed;

                if (chunk.offset != 0)
                    return std::nullopt;

                const std::optional<BufferHandle> current = buffers.lookup(chunk.handle.id);
                if (!current)
                    return ChunkStatus::Gone;

                if (current->size_bytes != size_bytes)
                    return ChunkStatus::Malformed;

                return std::nullopt;
            }
        } // namespace

        WholeOutputLanding::WholeOutputLanding() : transfers_(std::make_unique<OutputTransferTable>())
        {
        }

        WholeOutputLanding::~WholeOutputLanding() = default;

        ChunkStatus WholeOutputLanding::apply(LandingContext& context, PeerID from,
                                              const Wire::BufferChunkMessage& chunk, bool last_chunk)
        {
            const std::uint64_t task_id = chunk.task_id;
            const GlobalHandle id = chunk.handle.id;

            std::optional<ChunkStatus> refusal = refusal_of(context.buffers, chunk, last_chunk);
            if (!refusal)
            {
                OutputTransferTable::Step step;
                step.task_id = task_id;
                step.id = id;
                step.from = from;
                step.size_bytes = chunk.handle.size_bytes;
                step.offset = chunk.offset;
                step.end = chunk.offset + chunk.data.size();
                step.last = last_chunk;

                ChunkStatus progress = ChunkStatus::Gap;
                {
                    std::lock_guard<std::mutex> lock(context.mutex);
                    progress = transfers_->advance(step);
                }
                if (progress != ChunkStatus::Applied && progress != ChunkStatus::Completed)
                    return progress;

                const BufferAccessStatus written =
                    context.buffers.write(id, chunk.handle.version, chunk.offset, chunk.data);
                if (written == BufferAccessStatus::Ok)
                {
                    context.chunks_received.fetch_add(1, std::memory_order_relaxed);
                    return progress;
                }
                refusal = refused_write(written, context);
            }

            std::lock_guard<std::mutex> lock(context.mutex);
            transfers_->discard(task_id, id);
            return *refusal;
        }

        bool WholeOutputLanding::finish(LandingContext& context, std::uint64_t task_id,
                                        span<const BufferHandle> outputs)
        {
            std::lock_guard<std::mutex> lock(context.mutex);
            return transfers_->take_task(task_id, outputs);
        }

        void WholeOutputLanding::forget(LandingContext& context, std::uint64_t task_id) noexcept
        {
            std::lock_guard<std::mutex> lock(context.mutex);
            transfers_->forget_task(task_id);
        }

        std::optional<std::size_t> WholeOutputLanding::input_device(GlobalHandle, std::uint32_t) const
        {
            return std::nullopt;
        }
    } // namespace Distributed
} // namespace SushiRuntime
