/**************************************************************************/
/* transfer_frames.cpp                                                    */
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
 * @file transfer_frames.cpp
 * @brief Defines TransferFrames.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/transfer_frames.hpp>

#include <chrono>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/frame_transport/control_frame.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/peer_departure.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        TransferFrames::TransferFrames(PendingTasks& pending, WorkerDirectory& directory,
                                       BufferExchange& exchange, Transport& transport,
                                       PeerDeparture& departure, const Clock& clock) noexcept
            : pending_(pending),
              directory_(directory),
              exchange_(exchange),
              transport_(transport),
              departure_(departure),
              clock_(clock)
        {

        }

        void TransferFrames::serve(PeerID worker, const Wire::BufferRequestMessage& request)
        {
            pending_.note_chunk(worker, steady_time(clock_));
            const SendStatus sent = transport_.send_stream(
                worker, exchange_.serve_pull(worker, request.id, request.version));
            if (sent != SendStatus::Queued)
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "pull of buffer {} version {} by worker {} was not queued: {}; the "
                             "worker's pull timeout fails the task",
                             request.id.to_low_word(), request.version, worker.value,
                             send_status_words(sent));
        }

        void TransferFrames::land(PeerID worker, const Wire::BufferChunkMessage& chunk,
                                  bool is_last)
        {
            if (!pending_.expects_output(chunk.task_id, worker, chunk.handle.id,
                                         chunk.handle.version))
            {
                fenced_chunks_.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            const std::chrono::steady_clock::time_point now = steady_time(clock_);
            pending_.note_chunk(worker, now);
            directory_.note_output_chunk(worker, chunk.data.size(), is_last, now);
            if (exchange_.apply_output_chunk(worker, chunk, is_last) == ChunkStatus::Malformed)
                departure_.drop_malformed(
                    worker, "sent a BUFFER_CHUNK whose purpose, size or offset is wrong");
        }

        void TransferFrames::abandon(PeerID worker, const Wire::BufferAbortMessage& abort)
        {
            if (pending_.expects_output(abort.task_id, worker, abort.id, abort.version))
                exchange_.forget_task(abort.task_id);
        }

        std::uint64_t TransferFrames::fenced_chunks() const noexcept
        {
            return fenced_chunks_.load(std::memory_order_relaxed);
        }
    } // namespace Distributed
} // namespace SushiRuntime
