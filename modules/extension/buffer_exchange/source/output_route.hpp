/**************************************************************************/
/* output_route.hpp                                                       */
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
 * @file output_route.hpp
 * @brief Declares OutputRoute, which takes the bytes of one output of a task in flight.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <memory>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/buffer_exchange/chunk_status.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/buffer_exchange/task_transfers.hpp>

#include "output_progress.hpp"
#include "output_writer.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Admits the chunks of one output in run order and hands them to its writer.
         *
         * It has no lock of its own.
         */
        class OutputRoute final
        {
            public:
                /**
                 * @brief Expects the first byte of an output.
                 * @param writer Puts the bytes into the buffer; never null.
                 */
                OutputRoute(const TaskOutput& output, std::unique_ptr<OutputWriter> writer);

                /** @brief Returns whether the output's buffer is @p id. */
                [[nodiscard]] bool names(GlobalHandle id) const noexcept;

                /**
                 * @brief Takes one chunk of the output, or refuses it and says why.
                 *
                 * An output whose bytes a buffer refused, or that got a chunk out of order, starts
                 * over.
                 */
                [[nodiscard]] ChunkStatus land(SharedBuffers& buffers,
                                               const Wire::BufferChunkMessage& chunk,
                                               bool last_chunk);

                /** @brief Returns whether every byte the worker sends arrived. */
                [[nodiscard]] bool is_whole() const noexcept;

                /**
                 * @brief Writes the bytes that are not in the buffer yet.
                 * @pre is_whole().
                 * @return False when the buffer refused some of them.
                 */
                [[nodiscard]] bool settle(SharedBuffers& buffers) const;

            private:
                /** @brief Forgets the bytes that arrived and expects the first one again. */
                void start_over() noexcept;

                /// @brief The buffer at the version the task writes.
                BufferHandle handle_;

                /// @brief Which bytes arrived.
                OutputProgress progress_;

                /// @brief Puts the bytes into the buffer.
                std::unique_ptr<OutputWriter> writer_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
