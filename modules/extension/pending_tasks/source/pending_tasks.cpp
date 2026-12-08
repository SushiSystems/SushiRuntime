/**************************************************************************/
/* pending_tasks.cpp                                                      */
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
 * @file pending_tasks.cpp
 * @brief Implements PendingTasks, the table of tasks out on a worker and owner of their nodes.
 * @author Mustafa Garip
 * @see modules/extension/pending_tasks/README.md
 */

#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <algorithm>
#include <utility>

#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        PendingTasks::PendingTasks() = default;

        PendingTasks::~PendingTasks() = default;

        std::uint64_t PendingTasks::allocate_task_id() noexcept
        {
            return next_task_id_.fetch_add(1, std::memory_order_relaxed);
        }

        bool PendingTasks::insert(std::uint64_t task_id, Internal::Graph::Node& node, PeerID worker,
                                  SushiRuntime::span<const BufferHandle> outputs,
                                  std::chrono::steady_clock::time_point now,
                                  std::optional<std::chrono::milliseconds> deadline,
                                  std::optional<PartReturn> part)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (closed_ || tasks_.count(task_id) != 0)
                return false;

            Entry entry;
            entry.node = &node;
            entry.worker = worker;
            entry.outputs.assign(outputs.begin(), outputs.end());
            entry.dispatched_at = now;
            entry.deadline = deadline;
            entry.part = part;

            const auto notes = workers_.try_emplace(worker.value).first;
            tasks_.emplace(task_id, std::move(entry));
            ++notes->second.tasks;
            size_.store(tasks_.size(), std::memory_order_relaxed);
            if (deadline.has_value() && *deadline > std::chrono::milliseconds::zero())
                lower_earliest_deadline(now + *deadline);
            return true;
        }

        bool PendingTasks::acknowledge(std::uint64_t task_id, PeerID worker)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = tasks_.find(task_id);
            if (position == tasks_.end() || position->second.worker != worker)
                return false;

            position->second.acknowledged = true;
            return true;
        }

        void PendingTasks::note_chunk(PeerID worker, std::chrono::steady_clock::time_point now)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto notes = workers_.find(worker.value);
            if (notes != workers_.end())
                notes->second.last_chunk = std::max(notes->second.last_chunk, now);
        }

        void PendingTasks::note_heartbeat(PeerID worker, std::uint64_t oldest_held_task_id)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (auto& [task_id, entry] : tasks_)
            {
                if (entry.worker != worker || !entry.acknowledged)
                    continue;

                if (task_id >= oldest_held_task_id)
                    entry.heartbeat_misses = 0;
                else if (entry.heartbeat_misses < K_LOST_RESULT_HEARTBEATS)
                    ++entry.heartbeat_misses;
            }
        }

        bool PendingTasks::expects_output(std::uint64_t task_id, PeerID worker,
                                          GlobalHandle id, std::uint32_t version) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = tasks_.find(task_id);
            if (position == tasks_.end() || position->second.worker != worker)
                return false;

            const std::vector<BufferHandle>& outputs = position->second.outputs;
            return std::any_of(outputs.begin(), outputs.end(),
                               [id, version](const BufferHandle& output)
                               {
                                   return output.id == id && output.version == version;
                               });
        }

        std::optional<PendingTask> PendingTasks::take(std::uint64_t task_id, PeerID worker)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = tasks_.find(task_id);
            if (position == tasks_.end() || position->second.worker != worker)
                return std::nullopt;

            return detach(position, ReapCause::Deadline);
        }

        void PendingTasks::take_for_worker(PeerID worker, std::vector<PendingTask>& out)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (auto position = tasks_.begin(); position != tasks_.end();)
            {
                const auto current = position++;
                if (current->second.worker != worker)
                    continue;

                // The slot exists before the entry leaves, so a failed allocation loses no node.
                out.emplace_back();
                out.back() = detach(current, ReapCause::Deadline);
            }
        }

        void PendingTasks::take_overdue(std::chrono::steady_clock::time_point now,
                                        const OverdueLimits& limits,
                                        std::vector<PendingTask>& out)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            auto earliest = std::chrono::steady_clock::time_point::max();
            for (auto position = tasks_.begin(); position != tasks_.end();)
            {
                const auto current = position++;
                const std::optional<ReapCause> cause = overdue_cause(current->second, now, limits);
                if (!cause.has_value())
                {
                    earliest = std::min(earliest, own_deadline(current->second));
                    continue;
                }

                // The slot exists before the entry leaves, so a failed allocation loses no node.
                out.emplace_back();
                out.back() = detach(current, *cause);
            }
            publish_earliest_deadline(earliest);
        }

        void PendingTasks::close() noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            closed_ = true;
        }

        void PendingTasks::drain(std::vector<PendingTask>& out)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            out.reserve(out.size() + tasks_.size());
            while (!tasks_.empty())
                out.push_back(detach(tasks_.begin(), ReapCause::Deadline));
        }

        std::chrono::steady_clock::time_point PendingTasks::earliest_deadline() const noexcept
        {
            const auto deadline = std::chrono::steady_clock::time_point(
                std::chrono::steady_clock::duration(
                    earliest_deadline_.load(std::memory_order_acquire)));
            if (deadline == std::chrono::steady_clock::time_point::max())
                return deadline;
            // A task is overdue once the clock passes its deadline, so one tick after it.
            return deadline + std::chrono::steady_clock::duration(1);
        }

        std::size_t PendingTasks::size() const noexcept
        {
            return size_.load(std::memory_order_relaxed);
        }

        std::size_t PendingTasks::count_for_worker(PeerID worker) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto notes = workers_.find(worker.value);
            return notes == workers_.end() ? 0 : notes->second.tasks;
        }

        std::optional<ReapCause> PendingTasks::overdue_cause(
            const Entry& entry, std::chrono::steady_clock::time_point now,
            const OverdueLimits& limits) const noexcept
        {
            if (!entry.acknowledged)
            {
                if (now - entry.dispatched_at > limits.acknowledge_timeout)
                    return ReapCause::Unacknowledged;
            }
            else if (entry.heartbeat_misses >= K_LOST_RESULT_HEARTBEATS)
            {
                return ReapCause::LostResult;
            }

            const std::chrono::milliseconds deadline =
                entry.deadline.value_or(limits.task_deadline);
            if (deadline <= std::chrono::milliseconds::zero())
                return std::nullopt;

            // insert() and detach() keep a notes entry for every worker that has a task here.
            const WorkerNotes& notes = workers_.find(entry.worker.value)->second;
            const auto restarted_at = std::max(entry.dispatched_at, notes.last_chunk);
            if (now - restarted_at > deadline)
                return ReapCause::Deadline;

            return std::nullopt;
        }

        std::chrono::steady_clock::time_point
        PendingTasks::own_deadline(const Entry& entry) const noexcept
        {
            if (!entry.deadline.has_value() || *entry.deadline <= std::chrono::milliseconds::zero())
                return std::chrono::steady_clock::time_point::max();

            // insert() and detach() keep a notes entry for every worker that has a task here.
            const WorkerNotes& notes = workers_.find(entry.worker.value)->second;
            return std::max(entry.dispatched_at, notes.last_chunk) + *entry.deadline;
        }

        void PendingTasks::lower_earliest_deadline(
            std::chrono::steady_clock::time_point moment) noexcept
        {
            // Writers hold the mutex, so a load then a store cannot lose a lower value.
            const std::chrono::steady_clock::rep ticks = moment.time_since_epoch().count();
            if (ticks < earliest_deadline_.load(std::memory_order_relaxed))
                earliest_deadline_.store(ticks, std::memory_order_release);
        }

        void PendingTasks::publish_earliest_deadline(
            std::chrono::steady_clock::time_point moment) noexcept
        {
            earliest_deadline_.store(moment.time_since_epoch().count(), std::memory_order_release);
        }

        PendingTask PendingTasks::detach(TaskTable::iterator position, ReapCause cause) noexcept
        {
            Entry& entry = position->second;

            PendingTask task;
            task.task_id = position->first;
            task.node = entry.node;
            task.worker = entry.worker;
            task.outputs = std::move(entry.outputs);
            task.cause = cause;
            task.part = entry.part;

            const auto notes = workers_.find(entry.worker.value);
            if (--notes->second.tasks == 0)
                workers_.erase(notes);

            tasks_.erase(position);
            size_.store(tasks_.size(), std::memory_order_relaxed);
            // A bound a removed task left only wakes the monitor early; an empty table has none.
            if (tasks_.empty())
                publish_earliest_deadline(std::chrono::steady_clock::time_point::max());
            return task;
        }

    } // namespace Distributed
} // namespace SushiRuntime
