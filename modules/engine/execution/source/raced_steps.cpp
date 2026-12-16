/**************************************************************************/
/* raced_steps.cpp                                                        */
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
 * @file raced_steps.cpp
 * @brief Implements RacedSteps, which races a plan's candidate recordings on the plan's own steps.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#include <SushiRuntime/execution/raced_steps.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Returns @p elapsed_ns as microseconds, to two decimals. */
            double micros_of(std::uint64_t elapsed_ns) noexcept
            {
                return std::round(static_cast<double>(elapsed_ns) / 10.0) / 100.0;
            }
        } // namespace

        RacedSteps::RacedSteps(Recording first, std::vector<const char*> names, Recorder record, const Clock& clock)
            : recordings_(names.size()),
              names_(std::move(names)),
              record_(std::move(record)),
              clock_(clock),
              race_(names_.size()),
              steps_(first->steps())
        {
            SR_ASSERT(names_.size() > 1, "A race has two candidates or more.");
            recordings_.front() = std::move(first);
        }

        void RacedSteps::submit(sycl::queue& queue)
        {
            if (winner_ != nullptr)
            {
                winner_->submit(queue);
                return;
            }

            LaneRace::Turn turn;
            Internal::Graph::RecordedSteps* recording = nullptr;
            while (recording == nullptr)
            {
                if (race_.is_decided())
                {
                    settle(queue);
                    winner_->submit(queue);
                    return;
                }
                turn = race_.next();
                recording = recording_for(turn.candidate);
            }

            // A timed submission runs alone, so its time is its own and not the queue's backlog.
            std::uint64_t start_ns = 0;
            if (turn.is_timed)
            {
                queue.wait_and_throw();
                start_ns = clock_.now_ns();
            }
            recording->submit(queue);
            std::uint64_t elapsed_ns = 0;
            if (turn.is_timed)
            {
                queue.wait_and_throw();
                elapsed_ns = clock_.now_ns() - start_ns;
            }
            race_.advance(elapsed_ns);
            if (race_.is_decided())
                settle(queue);
        }

        bool RacedSteps::is_current()
        {
            if (winner_ != nullptr)
                return winner_->is_current();
            for (const Recording& recording : recordings_)
                if (recording != nullptr && !recording->is_current())
                    return false;
            return true;
        }

        Internal::Graph::RefreshableSteps* RacedSteps::refreshable() noexcept
        {
            if (winner_ != nullptr)
                return winner_->refreshable();
            return this;
        }

        bool RacedSteps::refresh()
        {
            std::vector<Internal::Graph::RefreshableSteps*> stale;
            for (const Recording& recording : recordings_)
            {
                if (recording == nullptr || recording->is_current())
                    continue;
                Internal::Graph::RefreshableSteps* refreshable = recording->refreshable();
                if (refreshable == nullptr)
                    return false;
                stale.push_back(refreshable);
            }
            for (Internal::Graph::RefreshableSteps* refreshable : stale)
                if (!refreshable->refresh())
                    return false;
            return true;
        }

        Internal::Graph::RecordedSteps* RacedSteps::recording_for(std::size_t candidate)
        {
            Recording& recording = recordings_[candidate];
            if (recording != nullptr)
                return recording.get();
            try
            {
                recording = record_(candidate);
                return recording.get();
            }
            catch (const sycl::exception& refused)
            {
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                             "Recording the {} candidate of a raced plan failed: {}; it leaves the race.",
                             names_[candidate], refused.what());
            }
            race_.withdraw(candidate);
            return nullptr;
        }

        void RacedSteps::settle(sycl::queue& queue)
        {
            // A loser's executable is freed only once no replay of it is in flight.
            queue.wait_and_throw();
            const std::size_t won = race_.winner();
            for (std::size_t candidate = 0; candidate < recordings_.size(); ++candidate)
            {
                const std::uint64_t best_ns = race_.best_ns(candidate);
                if (best_ns != LaneRace::K_UNTIMED)
                    SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                                 "The {} recording of a raced plan ran its fastest timed step in {} us.",
                                 names_[candidate], micros_of(best_ns));
                if (candidate != won)
                    recordings_[candidate].reset();
            }
            SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY, "The {} recording won the race of a plan; the others are freed.",
                         names_[won]);
            winner_ = recordings_[won].get();
        }

    } // namespace Execution
} // namespace SushiRuntime
