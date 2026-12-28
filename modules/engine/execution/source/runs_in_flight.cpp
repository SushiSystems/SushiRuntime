/**************************************************************************/
/* runs_in_flight.cpp                                                     */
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
 * @file runs_in_flight.cpp
 * @brief Implements RunsInFlight.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#include <SushiRuntime/execution/runs_in_flight.hpp>

#include <algorithm>
#include <cstring>
#include <iterator>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        void RunsInFlight::add_driven(const PlanInFlight& plan)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            append(plan, std::this_thread::get_id());
        }

        void RunsInFlight::remove_driven() noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const std::thread::id caller = std::this_thread::get_id();
            const auto last =
                std::find_if(entries_.rbegin(), entries_.rend(),
                             [caller](const Entry& entry) { return entry.driver == caller; });
            if (last != entries_.rend())
                entries_.erase(std::next(last).base());
            count_.store(entries_.size(), std::memory_order_release);
        }

        void RunsInFlight::reserve(std::size_t plans)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            entries_.reserve(entries_.size() + plans);
        }

        void RunsInFlight::add_submitted(const PlanInFlight& plan) noexcept
        {
            SR_ASSERT(plan.ended.call != nullptr,
                      "A submitted run names the call that tells its end.");
            const std::lock_guard<std::mutex> lock(mutex_);
            append(plan, std::thread::id());
        }

        void RunsInFlight::remove_submitted() noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto submitted = [](const Entry& entry)
                { return entry.driver == std::thread::id(); };
            entries_.erase(std::remove_if(entries_.begin(), entries_.end(), submitted),
                           entries_.end());
            count_.store(entries_.size(), std::memory_order_release);
        }

        std::optional<WriterInFlight> RunsInFlight::first_conflict(const HostTouch& touch)
        {
            if (is_empty())
                return std::nullopt;

            const std::lock_guard<std::mutex> lock(mutex_);
            const std::thread::id caller = std::this_thread::get_id();
            for (Entry& entry : entries_)
            {
                if (entry.driver == caller)
                    continue;
                // A submitted run writes nothing more once its last node ended, waited for or not.
                if (entry.driver == std::thread::id() &&
                    entry.run.ended.call(entry.run.ended.owner))
                    continue;

                const Internal::Graph::Node* writer = writer_of(entry, touch.buffer);
                if (writer == nullptr && !entry.run.repeats)
                    continue;
                const StateAdvances& states = entry.run.states;
                const bool stepped = touch.state_view != nullptr && states.call != nullptr &&
                                     states.call(states.owner, touch.state_view);
                // One step of a State's rule writes its next field; a second writes the other.
                if (stepped ? !entry.run.repeats : writer == nullptr)
                    continue;

                if (!is_first(entry, touch))
                    return std::nullopt;
                WriterInFlight met;
                met.graph_label = entry.run.plan->label;
                met.graph_id = entry.run.plan->graph_id;
                if (!stepped && writer->metadata.name != nullptr)
                    met.node = writer->metadata.name;
                return met;
            }
            return std::nullopt;
        }

        const Internal::Graph::Node* RunsInFlight::writer_of(Entry& entry, GlobalHandle buffer)
        {
            if (!entry.indexed)
            {
                entry.written.clear();
                for (const sushi_ptr<Internal::Graph::Node>& node : entry.run.plan->all_nodes)
                {
                    // A planned copy writes an instance, never the buffer's value.
                    if (node->is_planned_step)
                        continue;
                    for (const BufferRegion& region : node->io_writes_)
                        entry.written.emplace_back(region.base, node.get());
                }
                const auto by_buffer = [](const auto& left, const auto& right)
                { return left.first < right.first; };
                std::stable_sort(entry.written.begin(), entry.written.end(), by_buffer);
                entry.indexed = true;
            }
            const auto before = [](const auto& write, GlobalHandle wanted)
                { return write.first < wanted; };
            auto found =
                std::lower_bound(entry.written.begin(), entry.written.end(), buffer, before);
            for (; found != entry.written.end() && found->first == buffer; ++found)
            {
                const Internal::Graph::Node& node = *found->second;
                if (!node.bindings_ || node.bindings_->enabled.load(std::memory_order_relaxed))
                    return &node;
            }
            return nullptr;
        }

        bool RunsInFlight::is_first(Entry& entry, const HostTouch& touch)
        {
            for (const HostTouch& seen : entry.reported)
                if (seen.line == touch.line && seen.buffer == touch.buffer &&
                    std::strcmp(seen.file, touch.file) == 0)
                    return false;
            entry.reported.push_back(touch);
            return true;
        }

        void RunsInFlight::append(const PlanInFlight& plan, std::thread::id driver)
        {
            Entry entry;
            entry.run = plan;
            entry.driver = driver;
            entries_.push_back(std::move(entry));
            count_.store(entries_.size(), std::memory_order_release);
        }
    } // namespace Internal::Execution
} // namespace SushiRuntime
