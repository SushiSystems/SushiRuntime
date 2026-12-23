/**************************************************************************/
/* task_sender.hpp                                                        */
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
 * @file task_sender.hpp
 * @brief Declares TaskSender, which hands a dispatch to a worker and its node to the pending table.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>

namespace SushiRuntime
{
    class Clock;

    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        class BufferExchange;
        class PendingTasks;

        namespace Wire
        {
            struct TaskDispatchMessage;
        }

        /** @brief Names what became of a dispatch, and with it who owns the node. */
        enum class TaskSendStatus : std::uint8_t
        {
            Queued,    /**< The frame is on its way; the pending table owns the node. */
            TakenBack, /**< The frame was refused after another removal had taken the node over. */
            Refused,   /**< Nothing is out; the caller still owns the node and its slot. */
        };

        /** @brief Holds what a dispatch says nothing of: the node it stands for and its limits. */
        struct OutgoingTask
        {
            Internal::Graph::Node& node; /**< The node the task runs, whole or in part. */
            PeerID worker;               /**< The worker the task goes to. */
            std::size_t device = 0;      /**< The device of this machine the task stands in for. */

            /** @brief Replaces the cluster's task deadline for this task; none keeps it. */
            std::optional<std::chrono::milliseconds> deadline = std::nullopt;

            /** @brief Names the part the task runs and its end; none for a whole node. */
            std::optional<PartReturn> part = std::nullopt;
        };

        /**
         * @brief Sends one task: opens its transfers, enters it in the pending table, queues it.
         *
         * A send that is refused undoes both steps, unless another removal took the node over in
         * between. It owns no lock and picks no worker; the slot of the worker is the caller's.
         */
        class SUSHIRUNTIME_API TaskSender final
        {
            public:
                /**
                 * @brief Builds a sender over bricks that outlive it.
                 * @param clock Read for the time each task leaves; outlives the sender.
                 */
                TaskSender(PendingTasks& pending, BufferExchange& exchange, Transport& transport,
                           const Clock& clock) noexcept;

                TaskSender(const TaskSender&) = delete;
                TaskSender& operator=(const TaskSender&) = delete;
                TaskSender(TaskSender&&) = delete;
                TaskSender& operator=(TaskSender&&) = delete;

                /** @brief Returns the id the next dispatch is written with. */
                [[nodiscard]] std::uint64_t allocate_task_id() noexcept;

                /**
                 * @brief Sends @p message to the task's worker.
                 *
                 * After Queued and TakenBack the caller touches the node no more.
                 * @pre message.task_id came from allocate_task_id() and was not sent before.
                 */
                [[nodiscard]] TaskSendStatus send(const Wire::TaskDispatchMessage& message,
                                                  const OutgoingTask& task);

                /** @brief Returns how many dispatches a full send queue refused. */
                [[nodiscard]] std::uint64_t queue_full() const noexcept;

            private:
                /// @brief Owns the node of each task that is out.
                PendingTasks& pending_;

                /// @brief Moves the bytes of each task that is out.
                BufferExchange& exchange_;

                /// @brief Carries the dispatch frame.
                Transport& transport_;

                /// @brief Tells when a task leaves.
                const Clock& clock_;

                /// @brief Dispatches a full send queue refused.
                std::atomic<std::uint64_t> queue_full_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
