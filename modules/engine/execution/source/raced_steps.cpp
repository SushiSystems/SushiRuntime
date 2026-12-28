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
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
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
              is_refused_(names_.size(), false),
              record_(std::move(record)),
              clock_(clock),
              race_(names_.size(), 0, K_LEAD),
              steps_(first->steps())
        {
            SR_ASSERT(names_.size() > 1, "A race has two candidates or more.");
            recordings_.front() = std::move(first);
        }

        void RacedSteps::submit(sycl::queue& queue, std::size_t before_drain)
        {
            const bool starts_run = before_drain != next_before_drain_;
            next_before_drain_ = before_drain - 1;
            // A run that ended inside a timed turn leaves a time no other turn compares with.
            if (starts_run && turn_.is_timed)
                turn_ = OpenTurn{};
            if (starts_run && is_settled_ && !was_lengthened_ && race_.burst() != 0 &&
                race_.burst() < LaneRace::K_BURST && before_drain >= LaneRace::K_BURST)
            {
                was_lengthened_ = true;
                race_again("its runs became longer than the bursts it was raced with");
            }
            if (turn_.left == 0)
                open_turn(queue, before_drain, starts_run);
            turn_.recording->submit(queue, before_drain);
            if (--turn_.left == 0)
                close_turn(queue);
        }

        bool RacedSteps::is_current()
        {
            for (const Recording& recording : recordings_)
                if (recording != nullptr && !recording->is_current())
                    return false;
            return true;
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

        ReplayStatistics RacedSteps::statistics() const
        {
            ReplayStatistics raced = recordings_[winner_]->statistics();
            if (winning_ns_ != LaneRace::K_UNTIMED)
                raced.measured_step_us =
                    static_cast<double>(winning_ns_) / (1000.0 * static_cast<double>(steps_));
            return raced;
        }

        void RacedSteps::open_turn(sycl::queue& queue, std::size_t before_drain, bool starts_run)
        {
            if (!is_settled_)
            {
                if (open_race_turn(queue, before_drain, starts_run))
                    return;
                settle(queue);
            }
            open_winner_turn(queue, before_drain);
        }

        bool RacedSteps::open_race_turn(sycl::queue& queue, std::size_t before_drain,
                                        bool starts_run)
        {
            while (!race_.is_decided())
            {
                const LaneRace::Turn next = race_.next(before_drain, starts_run);
                Internal::Graph::RecordedSteps* recording = recording_for(next.candidate);
                if (recording == nullptr)
                    continue;
                if (next.is_timed)
                    open_timed(queue, *recording, next.submissions);
                else
                    turn_ = OpenTurn{recording, next.submissions, false, 0};
                return true;
            }
            return false;
        }

        void RacedSteps::open_winner_turn(sycl::queue& queue, std::size_t before_drain)
        {
            Internal::Graph::RecordedSteps& recording = *recordings_[winner_];
            // A race no burst was timed in leaves nothing to compare a sample with.
            if (winning_ns_ == LaneRace::K_UNTIMED)
                turn_ = OpenTurn{&recording, std::numeric_limits<std::size_t>::max(), false, 0};
            else if (!is_sample_due_)
                turn_ = OpenTurn{&recording, watch_.interval(), false, 0};
            else if (before_drain >= race_.burst())
                open_timed(queue, recording, race_.burst());
            else
                turn_ = OpenTurn{&recording, before_drain, false, 0};
        }

        void RacedSteps::open_timed(sycl::queue& queue, Internal::Graph::RecordedSteps& recording,
                                    std::size_t submissions)
        {
            // A timed turn runs alone, so its time is its own and not the queue's backlog.
            queue.wait_and_throw();
            turn_ = OpenTurn{&recording, submissions, true, clock_.now_ns()};
        }

        void RacedSteps::close_turn(sycl::queue& queue)
        {
            const bool was_timed = turn_.is_timed;
            std::uint64_t elapsed_ns = 0;
            if (was_timed)
            {
                queue.wait_and_throw();
                elapsed_ns = clock_.now_ns() - turn_.started_ns;
            }
            turn_ = OpenTurn{};
            if (!is_settled_)
            {
                race_.advance(elapsed_ns);
                if (race_.is_decided())
                    settle(queue);
                return;
            }
            is_sample_due_ = !was_timed;
            if (was_timed && watch_.has_drifted_at(elapsed_ns / race_.burst()))
                race_again("its winner's speed changed");
        }

        Internal::Graph::RecordedSteps* RacedSteps::recording_for(std::size_t candidate)
        {
            Recording& recording = recordings_[candidate];
            if (recording != nullptr)
                return recording.get();
            const Result<void> recorded = SYCL::translate_exceptions(
                [this, &recording, candidate]()
                {
                    recording = record_(candidate);
                });
            if (recorded)
                return recording.get();
            SR_LOG_DEBUG(
                K_EXECUTION_LOG_CATEGORY,
                "Recording the {} candidate of a raced plan failed: {}; it leaves the race.",
                names_[candidate], recorded.error().message);
            is_refused_[candidate] = true;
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
                const std::uint64_t median_ns = race_.median_ns(candidate);
                if (median_ns != LaneRace::K_UNTIMED)
                    SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                                 "The {} recording of a raced plan took {} us a submission, over "
                                 "bursts of {}.",
                                 names_[candidate], micros_of(median_ns), race_.burst());
                if (candidate != won)
                    recordings_[candidate].reset();
            }
            SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY, "The {} recording won the race of a plan; the others are freed.",
                         names_[won]);
            const bool is_same_winner = winning_ns_ != LaneRace::K_UNTIMED && won == winner_;
            winner_ = won;
            winning_ns_ = race_.median_ns(won);
            watch_.begin(winning_ns_, is_same_winner);
            is_settled_ = true;
            is_sample_due_ = false;
        }

        void RacedSteps::race_again(const char* reason)
        {
            SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                         "A plan is raced again, since {}; its {} recording leads.", reason,
                         names_[winner_]);
            race_ = LaneRace(names_.size(), winner_, 0);
            for (std::size_t candidate = 0; candidate < names_.size(); ++candidate)
                if (is_refused_[candidate])
                    race_.withdraw(candidate);
            is_settled_ = false;
            turn_ = OpenTurn{};
        }

    } // namespace Execution
} // namespace SushiRuntime
