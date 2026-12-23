/**************************************************************************/
/* transfer_frames.hpp                                                    */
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
 * @file transfer_frames.hpp
 * @brief Declares TransferFrames, which takes the frames that move buffer bytes on the master.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    class Clock;

    namespace Distributed
    {
        class BufferExchange;
        class PeerDeparture;
        class PendingTasks;
        class WorkerDirectory;

        namespace Wire
        {
            struct BufferAbortMessage;
            struct BufferChunkMessage;
            struct BufferRequestMessage;
        }

        /**
         * @brief Serves a worker's pulls and lands the output chunks of the tasks out on it.
         *
         * Every frame that moves bytes restarts the deadline of the worker's tasks. A chunk whose
         * task is not pending there is refused before a byte of it is copied. It owns no lock; any
         * thread may call it.
         */
        class SUSHIRUNTIME_API TransferFrames final
        {
            public:
                /**
                 * @brief Builds it over bricks that outlive it.
                 * @param clock Read for the time each frame arrives; outlives this object.
                 */
                TransferFrames(PendingTasks& pending, WorkerDirectory& directory,
                               BufferExchange& exchange, Transport& transport,
                               PeerDeparture& departure, const Clock& clock) noexcept;

                TransferFrames(const TransferFrames&) = delete;
                TransferFrames& operator=(const TransferFrames&) = delete;
                TransferFrames(TransferFrames&&) = delete;
                TransferFrames& operator=(TransferFrames&&) = delete;

                /** @brief Streams the version a BUFFER_REQUEST names to its worker. */
                void serve(PeerID worker, const Wire::BufferRequestMessage& request);

                /**
                 * @brief Lands one output chunk, or closes a peer whose chunk is malformed.
                 * @param is_last Whether the frame says the chunk is the output's last.
                 */
                void land(PeerID worker, const Wire::BufferChunkMessage& chunk, bool is_last);

                /**
                 * @brief Ends the transfers of a task whose worker gave an output up; the task's
                 *        result then runs it again.
                 */
                void abandon(PeerID worker, const Wire::BufferAbortMessage& abort);

                /** @brief Returns how many chunks came for a task that is not pending. */
                [[nodiscard]] std::uint64_t fenced_chunks() const noexcept;

            private:
                /// @brief Tells whether a chunk's task is out on the worker.
                PendingTasks& pending_;

                /// @brief Measures the worker's bandwidth.
                WorkerDirectory& directory_;

                /// @brief Reads and writes the buffers.
                BufferExchange& exchange_;

                /// @brief Carries each stream.
                Transport& transport_;

                /// @brief Closes a peer that breaks the protocol.
                PeerDeparture& departure_;

                /// @brief Tells when a frame arrives.
                const Clock& clock_;

                /// @brief Chunks that came for a task that is not pending.
                std::atomic<std::uint64_t> fenced_chunks_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
