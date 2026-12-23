/**************************************************************************/
/* task_sender.cpp                                                        */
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
 * @file task_sender.cpp
 * @brief Defines TaskSender.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/task_sender.hpp>

#include <vector>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include "dispatch_transfers.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        TaskSender::TaskSender(PendingTasks& pending, BufferExchange& exchange,
                               Transport& transport, const Clock& clock) noexcept
            : pending_(pending), exchange_(exchange), transport_(transport), clock_(clock)
        {

        }

        std::uint64_t TaskSender::allocate_task_id() noexcept
        {
            return pending_.allocate_task_id();
        }

        TaskSendStatus TaskSender::send(const Wire::TaskDispatchMessage& message,
                                        const OutgoingTask& task)
        {
            const std::uint64_t task_id = message.task_id;
            thread_local std::vector<std::byte> payload;
            payload.clear();
            const SushiRuntime::span<const BufferHandle> outputs(message.outputs.data(),
                                                                 message.outputs.size());
            const bool is_pending =
                message.encode(payload) == Wire::CodecStatus::Ok &&
                exchange_.open_task(task_id, transfers_of(message, task.worker, task.device)) &&
                pending_.insert(task_id, task.node, task.worker, outputs, steady_time(clock_),
                                task.deadline, task.part);
            if (!is_pending)
            {
                exchange_.forget_task(task_id);
                return TaskSendStatus::Refused;
            }

            // The pending table owns the node from here; this thread reads and writes it no more.
            const SendStatus sent = transport_.send(
                task.worker, MessageType::TaskDispatch,
                SushiRuntime::span<const std::byte>(payload.data(), payload.size()));
            if (sent == SendStatus::Queued)
                return TaskSendStatus::Queued;

            if (sent == SendStatus::QueueFull)
                queue_full_.fetch_add(1, std::memory_order_relaxed);

            // A removal that got there first owns the node and returns it to the scheduler.
            if (!pending_.take(task_id, task.worker).has_value())
                return TaskSendStatus::TakenBack;

            exchange_.forget_task(task_id);
            return TaskSendStatus::Refused;
        }

        std::uint64_t TaskSender::queue_full() const noexcept
        {
            return queue_full_.load(std::memory_order_relaxed);
        }
    } // namespace Distributed
} // namespace SushiRuntime
