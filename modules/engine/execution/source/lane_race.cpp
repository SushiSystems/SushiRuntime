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

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/assert.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        LaneRace::LaneRace(std::size_t candidates)
            : best_ns_(candidates, K_UNTIMED), withdrawn_(candidates, false), running_(candidates)
        {
            SR_ASSERT(candidates > 0, "A race has at least one candidate.");
            if (candidates == 1)
                return;
            turns_.reserve(K_LEAD_TURNS + candidates - 1 + candidates * K_TIMED_ROUNDS);
            turns_.assign(K_LEAD_TURNS, Turn{0, false});
            for (std::size_t candidate = 1; candidate < candidates; ++candidate)
                turns_.push_back(Turn{candidate, false});
            for (std::size_t round = 0; round < K_TIMED_ROUNDS; ++round)
                for (std::size_t candidate = 0; candidate < candidates; ++candidate)
                    turns_.push_back(Turn{candidate, true});
        }

        LaneRace::Turn LaneRace::next() const noexcept
        {
            SR_ASSERT(!is_decided(), "A decided race has no next turn.");
            return turns_[next_];
        }

        void LaneRace::advance(std::uint64_t elapsed_ns) noexcept
        {
            SR_ASSERT(!is_decided(), "A decided race has no turn to move past.");
            const Turn& turn = turns_[next_];
            if (turn.is_timed && elapsed_ns < best_ns_[turn.candidate])
                best_ns_[turn.candidate] = elapsed_ns;
            ++next_;
            skip_withdrawn();
        }

        void LaneRace::withdraw(std::size_t candidate) noexcept
        {
            SR_ASSERT(running_ > 1 && !withdrawn_[candidate], "A race keeps at least one candidate.");
            withdrawn_[candidate] = true;
            --running_;
            skip_withdrawn();
        }

        std::size_t LaneRace::winner() const noexcept
        {
            SR_ASSERT(is_decided(), "Only a decided race has a winner.");
            std::size_t chosen = best_ns_.size();
            for (std::size_t candidate = 0; candidate < best_ns_.size(); ++candidate)
            {
                if (withdrawn_[candidate])
                    continue;
                // Strictly shorter only, so a tie keeps the earlier candidate.
                if (chosen == best_ns_.size() || best_ns_[candidate] < best_ns_[chosen])
                    chosen = candidate;
            }
            return chosen;
        }

        void LaneRace::skip_withdrawn() noexcept
        {
            if (running_ == 1)
            {
                next_ = turns_.size();
                return;
            }
            while (next_ < turns_.size() && withdrawn_[turns_[next_].candidate])
                ++next_;
        }

    } // namespace Execution
} // namespace SushiRuntime
