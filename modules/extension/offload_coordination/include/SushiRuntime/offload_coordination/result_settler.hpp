/**************************************************************************/
/* result_settler.hpp                                                     */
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
 * @file result_settler.hpp
 * @brief Declares ResultSettler, which ends each task a worker answered.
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
    namespace Distributed
    {
        class BufferExchange;
        class LocalCompletion;
        class NodeReturn;
        class PendingTasks;
        class ProducerTable;
        class WorkerDirectory;
        struct PendingTask;

        namespace Wire
        {
            struct TaskResultMessage;
        }

        /**
         * @brief Ends the transfers of an answered task and settles it by what they left.
         *
         * A whole result completes its node or its part. A result that is not whole runs again. A
         * torn one, whose bytes went only partly into a buffer the task also reads, ends the run,
         * so no rerun starts from old and new bytes. It owns no lock; any thread may call it.
         */
        class SUSHIRUNTIME_API ResultSettler final
        {
            public:
                /** @brief Builds a settler over bricks that outlive it. */
                ResultSettler(PendingTasks& pending, BufferExchange& exchange,
                              WorkerDirectory& directory, ProducerTable& producers,
                              LocalCompletion& local, NodeReturn& returned) noexcept;

                ResultSettler(const ResultSettler&) = delete;
                ResultSettler& operator=(const ResultSettler&) = delete;
                ResultSettler(ResultSettler&&) = delete;
                ResultSettler& operator=(ResultSettler&&) = delete;

                /**
                 * @brief Settles the task a TASK_RESULT of @p worker names.
                 *
                 * A result whose task is not pending there changes nothing.
                 */
                void settle(PeerID worker, const Wire::TaskResultMessage& result);

                /** @brief Returns how many tasks and parts came back with every output whole. */
                [[nodiscard]] std::uint64_t completed() const noexcept;

            private:
                /** @brief Completes the node or the part of a whole result. */
                void complete(const PendingTask& task);

                /** @brief Ends the run of a task whose result went only partly into its buffer. */
                void fail_torn(const PendingTask& task);

                /** @brief Gives a task back whose result is not whole; a part runs here instead. */
                void run_again(PendingTask& task, const Wire::TaskResultMessage& result);

                /// @brief Owns the node of each task that is out.
                PendingTasks& pending_;

                /// @brief Tells what a task's transfers left in the buffers.
                BufferExchange& exchange_;

                /// @brief Counts the slot a result frees and the workers that run no part.
                WorkerDirectory& directory_;

                /// @brief Learns that the master holds a whole result.
                ProducerTable& producers_;

                /// @brief Raises the versions a torn result left behind.
                LocalCompletion& local_;

                /// @brief Takes each whole node back.
                NodeReturn& returned_;

                /// @brief Tasks and parts that came back whole.
                std::atomic<std::uint64_t> completed_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
