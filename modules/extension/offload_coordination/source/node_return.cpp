/**************************************************************************/
/* node_return.cpp                                                        */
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
 * @file node_return.cpp
 * @brief Defines NodeReturn.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/node_return.hpp>

#include <exception>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_sink.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/offload_attempts.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Stands in a log line for the task id of a held node, which has none. */
            constexpr std::uint64_t K_NO_TASK = 0;

            /**
             * @brief Forgets the first offer of a node about to be released.
             *
             * A plan rearmed later may reuse the node's address, which must not inherit the wait.
             */
            void forget_first_offer(HeldNodes& held, const Internal::Graph::Node& node) noexcept
            {
                try
                {
                    held.forget(node);
                }
                catch (const std::exception& error)
                {
                    SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                                 "a released node kept its first offer: {}", error.what());
                }
                catch (...)
                {
                    SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                                 "a released node kept its first offer: unknown exception");
                }
            }
        } // namespace

        NodeReturn::NodeReturn(SharedBuffers& buffers, BufferExchange& exchange,
                               WorkerDirectory& directory, HeldNodes& held) noexcept
            : buffers_(buffers), exchange_(exchange), directory_(directory), held_(held)
        {

        }

        void NodeReturn::bind(Internal::Graph::OffloadSink& sink) noexcept
        {
            sink_ = &sink;
        }

        bool NodeReturn::is_bound() const noexcept
        {
            return sink_ != nullptr;
        }

        std::size_t NodeReturn::resubmit(SushiRuntime::span<PendingTask> tasks) noexcept
        {
            if (tasks.empty() || sink_ == nullptr)
                return 0;

            // The count rises before the scheduler can end the run that reads it.
            resubmitted_.fetch_add(tasks.size(), std::memory_order_relaxed);
            for (PendingTask& task : tasks)
            {
                if (task.part.has_value())
                    rerun_part(task);
                else
                    rerun_whole(task);
            }
            offer_held();
            return tasks.size();
        }

        std::size_t NodeReturn::offer(const std::vector<Internal::Graph::Node*>& nodes) noexcept
        {
            if (sink_ == nullptr)
                return 0;

            for (Internal::Graph::Node* const node : nodes)
                if (node != nullptr && !hand_over(*node, K_NO_TASK))
                {
                    forget_first_offer(held_, *node);
                    node->release();
                }
            return nodes.size();
        }

        void NodeReturn::offer_held() noexcept
        {
            if (sink_ == nullptr)
                return;

            std::vector<Internal::Graph::Node*> nodes;
            try
            {
                held_.take_all(nodes);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "held nodes were not offered again: {}; the next registration or "
                             "result offers them",
                             error.what());
                return;
            }
            offer(nodes);
        }

        void NodeReturn::return_slot(PeerID worker) noexcept
        {
            directory_.free_slot(worker);
            offer_held();
        }

        void NodeReturn::complete(Internal::Graph::Node& node)
        {
            // The sink owns the node from its call on.
            clear_attempts(node);
            sink_->complete_remote(node);
        }

        void NodeReturn::fail(Internal::Graph::Node& node, const Error& error)
        {
            // The sink owns the node from its call on.
            clear_attempts(node);
            sink_->fail(node, error);
        }

        std::uint64_t NodeReturn::resubmitted() const noexcept
        {
            return resubmitted_.load(std::memory_order_relaxed);
        }

        void NodeReturn::rerun_whole(PendingTask& task) noexcept
        {
            exchange_.forget_task(task.task_id);
            // The worker may hold this result already, so the next run writes a later version.
            buffers_.bump(
                SushiRuntime::span<BufferHandle>(task.outputs.data(), task.outputs.size()));
            directory_.free_slot(task.worker);

            if (task.node != nullptr && !hand_over(*task.node, task.task_id))
                task.node->release();
        }

        void NodeReturn::rerun_part(PendingTask& task) noexcept
        {
            // The node's other parts write the same version, so the outputs keep it.
            exchange_.forget_task(task.task_id);
            directory_.free_slot(task.worker);
            if (task.node == nullptr || task.part->end == nullptr)
                return;

            try
            {
                task.part->end->rerun(*task.node, task.part->index);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "part {} of task {} did not return to the scheduler: {}",
                             task.part->index, task.task_id, error.what());
            }
            catch (...)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "part {} of task {} did not return to the scheduler: unknown "
                             "exception",
                             task.part->index, task.task_id);
            }
        }

        bool NodeReturn::hand_over(Internal::Graph::Node& node, std::uint64_t task_id) noexcept
        {
            try
            {
                sink_->resubmit(node);
                return true;
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "task {} could not be resubmitted: {}; its node is released "
                             "and will not run",
                             task_id, error.what());
            }
            catch (...)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "task {} could not be resubmitted: unknown exception; its node "
                             "is released and will not run",
                             task_id);
            }
            return false;
        }
    } // namespace Distributed
} // namespace SushiRuntime
