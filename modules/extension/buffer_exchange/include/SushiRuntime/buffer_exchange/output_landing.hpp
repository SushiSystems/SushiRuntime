/**************************************************************************/
/* output_landing.hpp                                                     */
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
 * @file output_landing.hpp
 * @brief Declares OutputLanding, one way a task's output chunks land in the shared buffers, and LandingContext.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds what BufferExchange lends a landing on each call: the buffers, its mutex and the two
         *        counters a landing moves.
         */
        struct LandingContext
        {
            SharedBuffers& buffers;                       /**< Destination of every write. */
            std::mutex& mutex;                            /**< Guards each landing's progress. */
            std::atomic<std::uint64_t>& chunks_received;  /**< Output chunks written into a buffer. */
            std::atomic<std::uint64_t>& stale_writebacks; /**< Output chunks refused as Stale. */
        };

        /**
         * @brief Lands the output chunks of a task and says when its outputs are whole.
         *
         * BufferExchange::declare_landing() registers one landing for a task; a task with none lands through
         * the exchange's whole-task landing. A landing takes the context's mutex only around its own progress,
         * never across a SharedBuffers call. Every call names the task, so one landing may serve many.
         */
        class SUSHIRUNTIME_API OutputLanding
        {
            public:
                /** @brief Destroys the landing. */
                virtual ~OutputLanding() = default;

                /** @brief Writes one task-output chunk, or refuses it, and says which. */
                [[nodiscard]] virtual ChunkStatus apply(LandingContext& context, PeerID from,
                                                        const Wire::BufferChunkMessage& chunk, bool last_chunk) = 0;

                /**
                 * @brief Returns whether every output of a task arrived whole, then forgets the task.
                 * @param outputs The handles the task was dispatched with.
                 */
                [[nodiscard]] virtual bool finish(LandingContext& context, std::uint64_t task_id,
                                                  span<const BufferHandle> outputs) = 0;

                /** @brief Forgets the progress of a task. */
                virtual void forget(LandingContext& context, std::uint64_t task_id) noexcept = 0;

                /**
                 * @brief Returns the device the task reads version @p version of @p id from, or nothing for the
                 *        lowest device that holds the buffer; called under the context's mutex.
                 */
                [[nodiscard]] virtual std::optional<std::size_t> input_device(GlobalHandle id,
                                                                              std::uint32_t version) const = 0;
        };

        /** @brief Returns the chunk status that reports a write SharedBuffers refused, counting a stale one. */
        [[nodiscard]] SUSHIRUNTIME_API ChunkStatus refused_write(BufferAccessStatus status,
                                                                 LandingContext& context) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
