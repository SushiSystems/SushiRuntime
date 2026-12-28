/**************************************************************************/
/* lane_race.cpp                                                          */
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
 * @file lane_race.cpp
 * @brief Implements LaneRace, which orders a race of a plan's recordings and picks the fastest.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#include <SushiRuntime/execution/lane_race.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        LaneRace::LaneRace(std::size_t candidates, std::size_t leader, std::size_t lead)
            : leader_(leader),
              lead_left_(lead),
              times_(candidates),
              far_behind_(candidates, 0),
              is_out_(candidates, false),
              running_(candidates),
              is_decided_(candidates == 1)
        {
            SR_ASSERT(leader < candidates, "The leader of a race is one of its candidates.");
            for (std::size_t candidate = 0; candidate < candidates; ++candidate)
                if (candidate != leader)
                    unrun_.push_back(candidate);
        }

        LaneRace::Turn LaneRace::next(std::size_t before_drain, bool starts_run)
        {
            SR_ASSERT(!is_decided_ && before_drain > 0,
                      "Only a race not decided orders the submissions of a run.");
            if (lead_left_ > 0)
                return turn_ = Turn{leader_, std::min(lead_left_, before_drain), false};
            if (!unrun_.empty())
                return turn_ = Turn{unrun_.front(), 1, false};

            const std::size_t offered = std::min(before_drain, K_BURST);
            const bool sets_burst = burst_ == 0 && (starts_run || offered == K_BURST);
            const bool shortens_burst = burst_ != 0 && starts_run && offered < burst_;
            if (sets_burst || shortens_burst)
                start_rounds(offered);
            // What is left of a run after its last whole burst is no burst to compare.
            if (burst_ == 0 || offered < burst_)
                return turn_ = Turn{leader_, before_drain, false};
            return turn_ = Turn{round_[round_next_], burst_, true};
        }

        void LaneRace::advance(std::uint64_t elapsed_ns)
        {
            SR_ASSERT(!is_decided_, "A decided race has no turn to move past.");
            if (turn_.is_timed)
            {
                times_[turn_.candidate].push_back(elapsed_ns / turn_.submissions);
                if (++round_next_ == round_.size())
                    finish_round();
            }
            else if (lead_left_ > 0)
                lead_left_ -= turn_.submissions;
            else if (!unrun_.empty())
                unrun_.erase(unrun_.begin());
        }

        void LaneRace::withdraw(std::size_t candidate)
        {
            const auto waiting = std::find(unrun_.begin(), unrun_.end(), candidate);
            SR_ASSERT(waiting != unrun_.end(), "Only a candidate that ran no turn is withdrawn.");
            unrun_.erase(waiting);
            is_out_[candidate] = true;
            is_decided_ = --running_ == 1;
        }

        std::size_t LaneRace::winner() const
        {
            SR_ASSERT(is_decided_, "Only a decided race has a winner.");
            std::size_t chosen = times_.size();
            for (std::size_t candidate = 0; candidate < times_.size(); ++candidate)
            {
                if (is_out_[candidate])
                    continue;
                // Strictly lower only, so a tie keeps the earlier candidate.
                if (chosen == times_.size() || median_ns(candidate) < median_ns(chosen))
                    chosen = candidate;
            }
            return chosen;
        }

        std::uint64_t LaneRace::median_ns(std::size_t candidate) const
        {
            std::vector<std::uint64_t> times = times_[candidate];
            if (times.empty())
                return K_UNTIMED;
            const auto middle = times.begin() + static_cast<std::ptrdiff_t>((times.size() - 1) / 2);
            std::nth_element(times.begin(), middle, times.end());
            return *middle;
        }

        void LaneRace::draw_round()
        {
            round_.clear();
            round_next_ = 0;
            for (std::size_t candidate = 0; candidate < is_out_.size(); ++candidate)
                if (!is_out_[candidate])
                    round_.push_back(candidate);
            for (std::size_t last = round_.size(); last > 1; --last)
                std::swap(round_[last - 1], round_[random_() % last]);
        }

        void LaneRace::start_rounds(std::size_t submissions)
        {
            burst_ = submissions;
            rounds_done_ = 0;
            for (std::vector<std::uint64_t>& times : times_)
                times.clear();
            far_behind_.assign(far_behind_.size(), 0);
            draw_round();
        }

        void LaneRace::finish_round()
        {
            std::uint64_t fastest = K_UNTIMED;
            for (const std::size_t candidate : round_)
                fastest = std::min(fastest, times_[candidate].back());
            for (const std::size_t candidate : round_)
            {
                const double ratio_ns = K_DROP_RATIO * static_cast<double>(fastest);
                if (static_cast<double>(times_[candidate].back()) <= ratio_ns)
                    continue;
                if (++far_behind_[candidate] < K_DROP_ROUNDS)
                    continue;
                is_out_[candidate] = true;
                --running_;
            }
            ++rounds_done_;
            is_decided_ = running_ == 1 || rounds_done_ == K_ROUNDS;
            if (!is_decided_)
                draw_round();
        }

    } // namespace Execution
} // namespace SushiRuntime
