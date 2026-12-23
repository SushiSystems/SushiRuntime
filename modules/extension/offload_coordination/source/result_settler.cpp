/**************************************************************************/
/* result_settler.cpp                                                     */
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
 * @file result_settler.cpp
 * @brief Defines ResultSettler.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/result_settler.hpp>

#include <optional>
#include <string>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/local_completion.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the words a log line uses for a TaskResultStatus. */
            const char* result_status_words(Wire::TaskResultStatus status) noexcept
            {
                switch (status)
                {
                    case Wire::TaskResultStatus::Succeeded:
                        return "succeeded";
                    case Wire::TaskResultStatus::KernelFailed:
                        return "the kernel failed";
                    case Wire::TaskResultStatus::OutputAllocationFailed:
                        return "an output could not be allocated";
                    case Wire::TaskResultStatus::InputUnavailable:
                        return "an input did not arrive";
                    case Wire::TaskResultStatus::UnknownOperation:
                        return "no kernel for the operation";
                    case Wire::TaskResultStatus::ShuttingDown:
                        return "the worker is shutting down";
                    case Wire::TaskResultStatus::PartUnsupported:
                        return "the worker cannot run a part";
                }
                return "unknown status";
            }

            /** @brief Returns the error of a task whose result went only partly into its buffer. */
            [[nodiscard]] Error torn_result_error(const PendingTask& task)
            {
                const char* const name = task.node->name() != nullptr ? task.node->name() : "";
                return Error{ErrorCode::DeviceLost,
                             std::string("the result of node \"") + name + "\" from worker " +
                                 std::to_string(task.worker.value) +
                                 " went only partly into a buffer the node also reads, because a "
                                 "device refused a copy; that buffer holds old and new bytes, so "
                                 "write it again before the next run"};
            }
        } // namespace

        ResultSettler::ResultSettler(PendingTasks& pending, BufferExchange& exchange,
                                     WorkerDirectory& directory, ProducerTable& producers,
                                     LocalCompletion& local, NodeReturn& returned) noexcept
            : pending_(pending),
              exchange_(exchange),
              directory_(directory),
              producers_(producers),
              local_(local),
              returned_(returned)
        {

        }

        void ResultSettler::settle(PeerID worker, const Wire::TaskResultMessage& result)
        {
            std::optional<PendingTask> task = pending_.take(result.task_id, worker);
            if (!task.has_value())
                return;

            const TaskEnd end = result.status == Wire::TaskResultStatus::Succeeded
                                    ? exchange_.finish_task(result.task_id)
                                    : TaskEnd::Incomplete;
            switch (end)
            {
                case TaskEnd::Whole:
                    complete(*task);
                    return;
                case TaskEnd::Torn:
                    fail_torn(*task);
                    return;
                case TaskEnd::Incomplete:
                    run_again(*task, result);
                    return;
            }
        }

        std::uint64_t ResultSettler::completed() const noexcept
        {
            return completed_.load(std::memory_order_relaxed);
        }

        void ResultSettler::complete(const PendingTask& task)
        {
            // The count rises before the scheduler can end the run that reads it.
            completed_.fetch_add(1, std::memory_order_relaxed);
            directory_.free_slot(task.worker);
            if (task.part.has_value())
                task.part->end->complete(*task.node);
            else
            {
                producers_.settle(task.task_id, SushiRuntime::span<const BufferHandle>(
                                                    task.outputs.data(), task.outputs.size()));
                returned_.complete(*task.node);
            }

            // The worker has a free slot, which a node held for it may take.
            returned_.offer_held();
        }

        void ResultSettler::fail_torn(const PendingTask& task)
        {
            const Error error = torn_result_error(task);
            directory_.free_slot(task.worker);
            if (task.part.has_value())
                task.part->end->fail(*task.node, error);
            else
            {
                // The outputs rise past the version the worker holds whole, so all read one buffer.
                local_.complete(*task.node);
                returned_.fail(*task.node, error);
            }
            returned_.offer_held();
        }

        void ResultSettler::run_again(PendingTask& task, const Wire::TaskResultMessage& result)
        {
            if (result.status == Wire::TaskResultStatus::PartUnsupported)
                directory_.refuse_parts(task.worker);
            SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                         "task {} came back from worker {} without a whole result ({}); {}",
                         task.task_id, task.worker.value, result_status_words(result.status),
                         task.part.has_value() ? "its part runs on this machine"
                                               : "its node is offered again");
            returned_.resubmit(SushiRuntime::span<PendingTask>(&task, 1));
        }
    } // namespace Distributed
} // namespace SushiRuntime
