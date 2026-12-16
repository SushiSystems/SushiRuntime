/**************************************************************************/
/* raced_steps.hpp                                                        */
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
 * @file raced_steps.hpp
 * @brief Declares RacedSteps, which races a plan's candidate recordings on the plan's own steps.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/execution/lane_race.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds several recordings of one plan, records each when its first turn comes,
         *        and runs the plan's submissions on them in LaneRace's order until one wins;
         *        the others are then freed and every submission runs the winner.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        class SUSHIRUNTIME_API RacedSteps final : public Internal::Graph::RecordedSteps,
                                                  public Internal::Graph::RefreshableSteps
        {
            public:
                /** @brief Owns one candidate's recording. */
                using Recording = std::unique_ptr<Internal::Graph::RecordedSteps>;

                /** @brief Records the candidate it is given; throws what recording throws. */
                using Recorder = std::function<Recording(std::size_t)>;

                /**
                 * @brief Races one candidate per name of @p names, @p first, already recorded, being 0.
                 * @param names String literals; the race's log lines name the candidates by them.
                 * @param record Records another candidate; one it throws a sycl::exception for leaves.
                 * @param clock Outlives this object.
                 * @pre @p names holds two names or more; every candidate runs as many steps as @p first.
                 */
                RacedSteps(Recording first, std::vector<const char*> names, Recorder record, const Clock& clock);

                /** @brief Returns the steps one submission runs, the same for every candidate. */
                [[nodiscard]] std::size_t steps() const noexcept override
                {
                    return steps_;
                }

                /**
                 * @brief Submits the next step on the candidate whose turn it is, waiting for the
                 *        queue before and after a timed one, or on the winner once the race is decided.
                 * @throws What recording a candidate other than with a sycl::exception, waiting or
                 *         submitting throws.
                 */
                void submit(sycl::queue& queue) override;

                /** @brief Returns whether every recording kept still holds the plan's work. */
                [[nodiscard]] bool is_current() override;

                /** @brief Returns the winner's refresh once the race is decided, and the race's before. */
                [[nodiscard]] Internal::Graph::RefreshableSteps* refreshable() noexcept override;

                /**
                 * @brief Refreshes every recording that is not current, so a reuse keeps the race.
                 * @return False, with nothing changed, when one of them offers no refresh or its
                 *         refresh refuses; every candidate records the same nodes, so the first agrees.
                 * @throws What recording or updating throws; the race is unusable then.
                 */
                [[nodiscard]] bool refresh() override;

            private:
                /** @brief Returns @p candidate's recording, recording it first; null when that failed. */
                [[nodiscard]] Internal::Graph::RecordedSteps* recording_for(std::size_t candidate);

                /** @brief Waits for @p queue, keeps the winner, frees the others and logs the race. */
                void settle(sycl::queue& queue);

                std::vector<Recording> recordings_;                /**< Each candidate's recording, or null. */
                std::vector<const char*> names_;                   /**< Each candidate's name. */
                Recorder record_;                                  /**< Records a candidate on its first turn. */
                const Clock& clock_;                               /**< Times the timed submissions. */
                LaneRace race_;                                    /**< Orders the turns and keeps the times. */
                std::size_t steps_;                                /**< Steps one submission runs. */
                Internal::Graph::RecordedSteps* winner_ = nullptr; /**< The winner's recording, once decided. */
        };

    } // namespace Execution
} // namespace SushiRuntime
