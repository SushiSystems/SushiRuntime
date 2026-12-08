/**************************************************************************/
/* worker_part_runner.hpp                                                 */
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
 * @file worker_part_runner.hpp
 * @brief Declares WorkerPartRunner, the RemotePartRunner that sends a part of a split node to a worker.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <atomic>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/task/remote_part_runner.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/sink_part_end.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Sends one part of a split node to the worker device it is placed on, as a TASK_DISPATCH that names
         *        the part's range and the runs it writes of each output.
         * run() counts a share on the node and takes a node reference before anything can end the part; the
         * pending table then owns both until the coordinator returns the part through its SinkPartEnd. A part it
         * cannot send (worker gone or refused, buffer not shared, no join device) goes back through
         * PartSink::rerun_part() at once. It owns no lock and no thread.
         */
        class SUSHIRUNTIME_API WorkerPartRunner final : public Internal::Graph::RemotePartRunner
        {
            public:
                /** @brief Builds a runner over bricks that outlive it. */
                WorkerPartRunner(SharedBuffers& buffers, BufferExchange& exchange, WorkerDirectory& directory,
                                 PendingTasks& pending, Transport& transport) noexcept;

                /** @brief Stores the sink each part's end goes to. */
                void bind(Internal::Graph::PartSink& sink) override;

                /** @brief Returns nothing for a worker's device, InvalidArgument for a device of this machine. */
                [[nodiscard]] Result<void> reaches(const PartExecutor& executor) const override;

                /**
                 * @brief Sends @p order to its worker, or hands it back when it cannot, and answers a counted start.
                 * @return InvalidArgument for an order with no node, no split, or no sink bound.
                 */
                [[nodiscard]] Result<Internal::Graph::PartStart> run(const Internal::Graph::PartOrder& order) override;

                /** @brief Refuses: a join runs on this machine. */
                [[nodiscard]] Result<sycl::event> join(const PartExecutor& at, span<const sycl::event> events) override;

                /** @brief Returns the bound sink, or null before bind(). */
                [[nodiscard]] Internal::Graph::PartSink* sink() const noexcept;

                /** @brief Returns how many parts were sent to a worker. */
                [[nodiscard]] std::uint64_t sent() const noexcept;

            private:
                /// @brief Names and versions of the shared buffers.
                SharedBuffers& buffers_;

                /// @brief Learns each part's device and runs before its first chunk.
                BufferExchange& exchange_;

                /// @brief Says whether a worker takes parts and which device a key names.
                WorkerDirectory& directory_;

                /// @brief Owns each sent part until its end.
                PendingTasks& pending_;

                /// @brief Carries the dispatch.
                Transport& transport_;

                /// @brief The end each sent part returns through; forwards to the sink bound last.
                SinkPartEnd end_;

                /// @brief Parts sent to a worker.
                std::atomic<std::uint64_t> sent_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
