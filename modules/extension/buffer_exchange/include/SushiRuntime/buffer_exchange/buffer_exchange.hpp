/**************************************************************************/
/* buffer_exchange.hpp                                                    */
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
 * @file buffer_exchange.hpp
 * @brief Declares BufferExchange, which serves the pulls and lands the outputs of tasks in flight.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/buffer_exchange/chunk_status.hpp>
#include <SushiRuntime/buffer_exchange/copy_block_limits.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/buffer_exchange/task_end.hpp>
#include <SushiRuntime/buffer_exchange/task_transfers.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class CopyBlocks;
        class TaskRoutes;

        /**
         * @brief Holds the exchange's counters since it was built.
         */
        struct BufferExchangeStatistics
        {
            std::uint64_t chunks_sent = 0;       /**< Chunks its pull sources produced. */
            std::uint64_t chunks_received = 0;   /**< Output chunks it took. */
            std::uint64_t transfers_aborted = 0; /**< Pulls ended by BUFFER_ABORT. */
            std::uint64_t stale_writebacks = 0;  /**< Output chunks refused as Stale. */
        };

        /**
         * @brief Moves buffer bytes between the shared buffers and frames for the tasks in flight.
         *
         * Bytes move only on behalf of a task open_task() named, on the instances it works on; one
         * device copy serves several chunks. Every transfer ends with a chunk that carries the
         * last-chunk flag; a buffer of 0 bytes is one such chunk with no data. The exchange calls
         * no transport and outlives the sources it made.
         */
        class SUSHIRUNTIME_API BufferExchange final
        {
            public:
                /**
                 * @brief Builds an exchange over the shared buffers.
                 * @param buffers Outlives the exchange and every source it made.
                 * @param chunk_bytes Data bytes per chunk, within the limits of cluster.hpp.
                 * @param blocks Bounds the host memory that joins chunks into one copy.
                 */
                BufferExchange(SharedBuffers& buffers, std::uint32_t chunk_bytes,
                               const CopyBlockLimits& blocks = CopyBlockLimits{});

                /** @brief Destroys the exchange. */
                ~BufferExchange();

                BufferExchange(const BufferExchange&) = delete;
                BufferExchange& operator=(const BufferExchange&) = delete;
                BufferExchange(BufferExchange&&) = delete;
                BufferExchange& operator=(BufferExchange&&) = delete;

                /**
                 * @brief Opens the transfers of a task, before it is sent, until finish_task() or
                 *        forget_task().
                 *
                 * They use the instances the buffers have now for a node on the task's device.
                 * @pre No task had this id before, as PendingTasks::allocate_task_id() ensures.
                 * @return False, with nothing open, when a buffer has no live instance on a device.
                 */
                [[nodiscard]] bool open_task(std::uint64_t task_id, const TaskTransfers& transfers);

                /**
                 * @brief Makes the source that answers one BUFFER_REQUEST of @p worker.
                 *
                 * Its bytes are copied from the instance of a task in flight on that worker that was
                 * sent to read the version, whatever version the buffer has reached since. The final
                 * frame is BUFFER_ABORT when a copy is refused or no such task is left.
                 * @return Never null.
                 */
                [[nodiscard]] std::unique_ptr<FrameSource>
                serve_pull(PeerID worker, GlobalHandle id, std::uint32_t version);

                /**
                 * @brief Takes one task-output chunk for the instance the task writes.
                 *
                 * An output accepts the next bytes of its runs, or their first bytes, which start
                 * it over. With Completed every byte is in the instance, but those of a buffer the
                 * task also reads, which are held until finish_task().
                 * @param last_chunk The frame's last-chunk flag.
                 */
                [[nodiscard]] ChunkStatus apply_output_chunk(PeerID from,
                                                             const Wire::BufferChunkMessage& chunk,
                                                             bool last_chunk);

                /**
                 * @brief Ends the transfers of a task its worker finished: writes the outputs held
                 *        back, then ends as forget_task() does.
                 *
                 * After Incomplete the task may run again. After Torn it may not: it would start
                 * from a mix of old and new bytes.
                 * @return Incomplete for a task that is not open.
                 */
                [[nodiscard]] TaskEnd finish_task(std::uint64_t task_id);

                /**
                 * @brief Ends the transfers of a task that was taken back.
                 *
                 * Once it returns, no thread reads or writes an instance on the task's behalf, and
                 * every buffer the task reads holds the bytes it was dispatched with.
                 */
                void forget_task(std::uint64_t task_id) noexcept;

                /** @brief Returns the counters; reads atomics and takes no lock. */
                [[nodiscard]] BufferExchangeStatistics statistics() const noexcept;

            private:
                /// @brief Source and destination of every copy.
                SharedBuffers& buffers_;

                /// @brief Data bytes per chunk.
                std::uint32_t chunk_bytes_;

                /// @brief Chunks the pull sources produced.
                std::atomic<std::uint64_t> chunks_sent_{0};

                /// @brief Output chunks it took.
                std::atomic<std::uint64_t> chunks_received_{0};

                /// @brief Pulls ended by BUFFER_ABORT.
                std::atomic<std::uint64_t> transfers_aborted_{0};

                /// @brief Output chunks refused as Stale.
                std::atomic<std::uint64_t> stale_writebacks_{0};

                /// @brief Hands out the host memory of the copies; outlives the routes.
                std::unique_ptr<CopyBlocks> blocks_;

                /// @brief The transfers of every task in flight.
                std::unique_ptr<TaskRoutes> routes_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
