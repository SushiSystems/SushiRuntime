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
 * @brief Opens and ends the transfers of a task, serves its pulls and takes the chunks it returns.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "block_output.hpp"
#include "copy_blocks.hpp"
#include "held_output.hpp"
#include "pull_source.hpp"
#include "pulled_bytes.hpp"
#include "task_route.hpp"
#include "task_routes.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns whether a task reads buffer @p id. */
            [[nodiscard]] bool reads(const TaskTransfers& transfers, GlobalHandle id) noexcept
            {
                return std::any_of(transfers.inputs.begin(), transfers.inputs.end(),
                                   [id](const BufferHandle& input)
                                   {
                                       return input.id == id;
                                   });
            }

            /**
             * @brief Makes the writer of an output: one that holds the bytes for a buffer the task
             *        also reads, one that writes them as they come for every other.
             */
            [[nodiscard]] std::unique_ptr<OutputWriter> make_writer(const TaskOutput& output,
                                                                    std::size_t device,
                                                                    bool is_update,
                                                                    CopyBlocks& blocks)
            {
                if (is_update)
                    return std::make_unique<HeldOutput>(output.handle.id, device, output.runs);
                return std::make_unique<BlockOutput>(output.handle.id, device, blocks);
            }
        } // namespace

        BufferExchange::BufferExchange(SharedBuffers& buffers, std::uint32_t chunk_bytes,
                                       const CopyBlockLimits& blocks)
            : buffers_(buffers),
              chunk_bytes_(chunk_bytes),
              blocks_(std::make_unique<CopyBlocks>(blocks)),
              routes_(std::make_unique<TaskRoutes>())
        {

        }

        BufferExchange::~BufferExchange() = default;

        bool BufferExchange::open_task(std::uint64_t task_id, const TaskTransfers& transfers)
        {
            std::vector<InputRoute> inputs;
            inputs.reserve(transfers.inputs.size());
            for (const BufferHandle& input : transfers.inputs)
            {
                const std::optional<std::size_t> device =
                    buffers_.instance_device(input.id, transfers.device);
                if (!device.has_value())
                    return false;
                inputs.push_back(InputRoute{input, *device});
            }

            std::vector<OutputRoute> outputs;
            outputs.reserve(transfers.outputs.size());
            for (const TaskOutput& output : transfers.outputs)
            {
                const std::optional<std::size_t> device =
                    buffers_.instance_device(output.handle.id, transfers.device);
                if (!device.has_value())
                    return false;
                outputs.emplace_back(output, make_writer(output, *device,
                                                         reads(transfers, output.handle.id),
                                                         *blocks_));
            }

            routes_->add(task_id, std::make_shared<TaskRoute>(transfers.worker, std::move(inputs),
                                                              std::move(outputs)));
            return true;
        }

        std::unique_ptr<FrameSource> BufferExchange::serve_pull(PeerID worker, GlobalHandle id,
                                                                std::uint32_t version)
        {
            return std::make_unique<PullSource>(
                PulledBytes(buffers_, *routes_, *blocks_, worker, id, version), chunk_bytes_,
                chunks_sent_, transfers_aborted_);
        }

        ChunkStatus BufferExchange::apply_output_chunk(PeerID from,
                                                       const Wire::BufferChunkMessage& chunk,
                                                       bool last_chunk)
        {
            const std::shared_ptr<TaskRoute> route = routes_->find(chunk.task_id);
            if (route == nullptr)
                return ChunkStatus::Unexpected;

            const ChunkStatus status = route->land(buffers_, from, chunk, last_chunk);
            if (status == ChunkStatus::Applied || status == ChunkStatus::Completed)
                chunks_received_.fetch_add(1, std::memory_order_relaxed);
            else if (status == ChunkStatus::Stale)
                stale_writebacks_.fetch_add(1, std::memory_order_relaxed);
            return status;
        }

        TaskEnd BufferExchange::finish_task(std::uint64_t task_id)
        {
            const std::shared_ptr<TaskRoute> route = routes_->take(task_id);
            return route == nullptr ? TaskEnd::Incomplete : route->finish(buffers_);
        }

        void BufferExchange::forget_task(std::uint64_t task_id) noexcept
        {
            if (const std::shared_ptr<TaskRoute> route = routes_->take(task_id))
                route->close();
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
