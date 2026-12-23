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
 * @brief Declares WorkerPartRunner, the RemotePartRunner that sends a part to a worker.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/task/remote_part_runner.hpp>

#include <SushiRuntime/offload_coordination/sink_part_end.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class NodeReturn;
        class SharedBuffers;
        class TaskSender;
        class WorkerDirectory;

        /**
         * @brief Sends one part of a split node to the worker device it is placed on.
         *
         * run() counts a share on the node and takes a node reference before anything can end the
         * part; the pending table then owns both until the coordinator returns the part through its
         * SinkPartEnd. A part it cannot send (worker gone, refused or full, buffer not shared, no
         * join device) goes back through PartSink::rerun_part() at once. It owns no lock.
         */
        class SUSHIRUNTIME_API WorkerPartRunner final : public Internal::Graph::RemotePartRunner
        {
            public:
                /** @brief Builds a runner over bricks that outlive it. */
                WorkerPartRunner(const SharedBuffers& buffers, WorkerDirectory& directory,
                                 TaskSender& sender, NodeReturn& returned) noexcept;

                /** @brief Stores the sink each part's end goes to. */
                void bind(Internal::Graph::PartSink& sink) override;

                /** @brief Refuses a device of this machine with InvalidArgument. */
                [[nodiscard]] Result<void> reaches(const PartExecutor& executor) const override;

                /**
                 * @brief Sends @p order to its worker, or hands it back when it cannot; the start
                 *        is counted either way.
                 * @return InvalidArgument for an order with no node, no split, or no sink bound.
                 */
                [[nodiscard]] Result<Internal::Graph::PartStart>
                run(const Internal::Graph::PartOrder& order) override;

                /** @brief Refuses: a join runs on this machine. */
                [[nodiscard]] Result<sycl::event>
                join(const PartExecutor& at, span<const sycl::event> events) override;

                /** @brief Returns the bound sink, or null before bind(). */
                [[nodiscard]] Internal::Graph::PartSink* sink() const noexcept;

                /** @brief Returns how many parts were sent to a worker. */
                [[nodiscard]] std::uint64_t sent() const noexcept;

            private:
                /**
                 * @brief Sends the part of @p order to a device of its worker, which counts it.
                 * @return False when the part is not out; the caller then still holds its share and
                 *         its reference.
                 */
                [[nodiscard]] bool dispatch(const Internal::Graph::PartOrder& order,
                                            std::size_t index, std::size_t device);

                /// @brief Names and versions of the shared buffers.
                const SharedBuffers& buffers_;

                /// @brief Counts each part on its worker and says which device a key names.
                WorkerDirectory& directory_;

                /// @brief Sends the dispatch and owns each sent part until its end.
                TaskSender& sender_;

                /// @brief Frees the slot of a part that did not leave.
                NodeReturn& returned_;

                /// @brief The end each sent part returns through; forwards to the sink bound last.
                SinkPartEnd end_;

                /// @brief Parts sent to a worker.
                std::atomic<std::uint64_t> sent_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
